// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The console side every section shares: the nxdk headers, the pads (LT + RT + Back + Start returns to the dashboard
// from any wait), waits (Sleep polls the pads; timed_sleep does not, for timed windows), the screen lines and
// contiguous memory. A section calls out() for a screen line (copied into probe-data.txt as "| text" while a section
// is open), group() to keep the next lines together on one page, live() for progress shown while the probe runs,
// wait_ms()/Sleep() and timed_sleep() to wait, and alloc_aligned()/alloc_phys() for physically contiguous uncached
// memory with its physical address.
#include <hal/audio.h>
#include <hal/debug.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <usbh_lib.h>
#include <windows.h>
#include <xid_driver.h>
#include <xboxkrnl/xboxkrnl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

#define MAXRAM 0x03FFAFFF

// ---------------------------------------------------------------- in-game reset
// Holding both triggers with Back and Start on any pad returns to the dashboard, the APU quieted
// first so the dashboard starts from a still chip: AC97 output paused (if started), the sample counter off, the
// DSPs held in reset and the front end halted.
static volatile int igr_requested;
static volatile int pad_a, pad_b; // A and B held: page forward and back
static int usb_ready;
static int ac97_started; // main.c starts AC97 only when the mix needs it; nxdk's XAudioPause before XAudioInit
                         // writes through a null pointer
static void pad_report(UTR_T *utr)
{
    if (utr->status < 0 || utr->xfer_len < sizeof(xid_gamepad_in)) return;
    const xid_gamepad_in *pad = (const xid_gamepad_in *)utr->buff;
    if ((pad->dButtons & 0x30) == 0x30 && pad->l > 0x40 && pad->r > 0x40) igr_requested = 1;
    pad_a = pad->a > 0x40;
    pad_b = pad->b > 0x40;
}
static void return_to_dashboard(void)
{
    if (ac97_started) XAudioPause();
    volatile uint32_t *const regs = (volatile uint32_t *)0xFE800000u;
    regs[0x2000 / 4] &= ~0x18u;               // sample counter off
    regs[0x3fffc / 4] = 0;                    // GP in reset
    regs[0x5fffc / 4] = 0;                    // EP in reset
    regs[0x1100 / 4] = (regs[0x1100 / 4] & ~0xe0u) | 0x80; // front end halted
    XLaunchXBE(NULL); // the dashboard (a launch data page asking for it), as titles return to it
    HalReturnToFirmware(HalQuickRebootRoutine);
}
static void poll_pads(void)
{
    static int polling;
    if (!usb_ready || polling) return;
    polling = 1;
    usbh_pooling_hubs();
    for (xid_dev_t *pad = usbh_xid_get_device_list(); pad; pad = pad->next)
        if ((usbh_xid_get_type(pad) >> 8) == XID_TYPE_GAMECONTROLLER) { // type << 8 | subtype
            usbh_xid_read(pad, 0, pad_report);
        }
    polling = 0;
    if (igr_requested) return_to_dashboard();
}
static void wait_ms(int ms) // Sleep, polling the pads
{
    for (; ms > 0; ms -= 10) { poll_pads(); Sleep(ms < 10 ? ms : 10); }
}
// Every wait from here on polls the pads, so LT + RT + Back + Start returns to the dashboard
// within about 10 ms at any point of the measuring, not only between test groups.
#define Sleep(ms) wait_ms(ms)
// Except a timed window (a count read twice, or an action at a set time after a start), which
// sleeps with the kernel's Sleep and polls nothing: a poll can run nxdk's enumeration of a pad just
// plugged in or found, whose connect_device waits 3 x 100 ms, and that once fell inside XGSCNT's
// 100 ms window (21694 counted, 452 ms).
#define timed_sleep(ms) (Sleep)(ms)

// ---------------------------------------------------------------- output pages
#define COLS 64
#define MAX_LINES 1600
static char (*lines)[COLS + 1]; // physically contiguous, so an emulator's RAM dump holds them in a row
static unsigned char group_start[MAX_LINES];
static int line_count, next_is_group = 1;
static void screen_line_to_data(const char *text); // harness/data.h: copies it while a section is open
static void group(void) { next_is_group = 1; } // the next line starts a block kept on one page
// A section header waits for its first block's first line and goes onto the page with it.
static char pending_header[COLS + 1];
static void out(const char *format, ...)
{
    if (line_count >= MAX_LINES) return;
    if (pending_header[0]) {
        group_start[line_count] = 1;
        snprintf(lines[line_count++], COLS + 1, "%s", pending_header);
        screen_line_to_data(lines[line_count - 1]);
        pending_header[0] = 0;
        next_is_group = 0;
        if (line_count >= MAX_LINES) return;
    }
    va_list args;
    va_start(args, format);
    group_start[line_count] = (unsigned char)next_is_group;
    next_is_group = 0;
    vsnprintf(lines[line_count++], COLS + 1, format, args);
    va_end(args);
    screen_line_to_data(lines[line_count - 1]);
}
static void live(const char *format, ...) // progress on screen while the tests run
{
    char text[128];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    debugPrint("%s\n", text);
    poll_pads();
}

// ---------------------------------------------------------------- memory and front end
// Contiguous uncached memory. Tables get DirectSound's alignments (32 KB for the voices, 16 KB
// for the rest), pages 4 KB.
static void *alloc_aligned(uint32_t size, uint32_t align, uint32_t *phys)
{
    void *p = MmAllocateContiguousMemoryEx(size, 0, MAXRAM, align, PAGE_READWRITE | PAGE_NOCACHE);
    if (p) {
        memset(p, 0, size);
        *phys = (uint32_t)MmGetPhysicalAddress(p);
    }
    return p;
}
static void *alloc_phys(uint32_t size, uint32_t *phys) { return alloc_aligned(size, 0x4000, phys); }

