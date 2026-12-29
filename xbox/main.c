// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Original Xbox hardware probe suite: one program (default.xbe) that runs every test section in turn and writes
// what it measured to two text files beside itself:
//   probe-data.txt    every section's raw lines between "#### NAME" and "#### end NAME" (screen lines a section
//                     prints are copied there too, as "| text")
//   probe-results.txt the screen lines, shown as pages at the end (A next page, B previous page)
//   probe-state.txt   "start NAME" / "done NAME": a section that stopped a run is skipped by the next run;
//                     "progress N/TOTAL NAME M:SS" at each section's start, "step WHAT" within some (harness/data.h)
// The data file is written again after every section, so a section that stops the machine costs only itself. While
// the probe runs, the screen shows "[N/TOTAL] NAME  M:SS": the section, of those this run does, and the time so far.
//
// The whole suite builds as one translation unit: this file includes the harness (harness/) and then every test
// file (tests/). A test file's sections are called below, in the order they run; README.md says how to pick
// sections at build time (PROBE_ONLY, PROBE_SKIP, PROBE_ALSO, PROBE_NO_*) or with a probe-select.txt beside the XBE.
#define PROBE_VERSION "1.0"
#define PROBE_TITLE "Xbox hardware probe " PROBE_VERSION

#include "harness/console.h"   // nxdk headers, pads, waits, screen lines, contiguous memory
#include "harness/apu.h"       // APU registers, voices, mix readback, bring-up, DSP start
#include "harness/data.h"      // data file, sections, state file, saves
#include "harness/raster.h"    // render surfaces, drawing, readback (includes gpu.h, base.h, vectors.h)
#include "harness/vprog.h"     // vertex program assembler, values read through pixels

#ifndef PROBE_NO_GRAPHICS
#include "tests/vertex/vertex_unit.h"
#include "tests/vertex/current_values.h"
#include "tests/raster/rasterizer.h"   // before depth_range.h: off_cal uses its polygon_offset and depth_ends
#include "tests/raster/depth_range.h"
#include "tests/pixel/pixel.h"
#include "tests/textures/textures.h"
#include "tests/vertex/transform_constants.h" // after textures.h: xf_context draws with its tx_* helpers
#include "tests/vertex/graphics_context.h"    // after transform_constants.h: xf_fill, xf_fill_word
#include "tests/textures/cube_2d.h"           // after textures.h: tx_* helpers
#include "tests/raster/clipping.h"            // after textures.h and depth_range.h: tx_* helpers, oe_range
#include "tests/raster/coverage.h"            // after textures.h: tx_* helpers
#include "tests/pixel/rounding.h"             // after textures.h: tx_* helpers
#endif
#ifndef PROBE_NO_SYSTEM
#include "tests/system/system.h"
#include "tests/system/gpu_frontend.h"
#include "tests/system/machine.h"         // after system.h: sy_* helpers
#include "tests/system/cpu_timing.h"      // after system.h: sy_* helpers
#endif
#ifndef PROBE_NO_SOUND
#include "tests/sound/sound.h"
#endif

static void save_all(void)
{
    if (!save_base[0]) return;
    static char results[MAX_LINES * (COLS + 3)];
    unsigned used = 0;
    for (int k = 0; k < line_count; k++) {
        const unsigned n = (unsigned)strlen(lines[k]);
        memcpy(results + used, lines[k], n);
        used += n;
        results[used++] = '\r';
        results[used++] = '\n';
    }
    save_text("probe-results.txt", results, used);
    if (data_text) save_text("probe-data.txt", data_text, data_used);
}

// The GPU and the shared surfaces (harness/raster.h); depths are read from memory when a test depth lands there.
static int graphics_start(void)
{
    live("starting the GPU");
    if (pb_init()) { out("pb_init failed"); return 0; }
    pb_show_debug_screen();
    raster_color = raster_alloc(SURFACE_W * SURFACE_H * 4, &raster_color_p);
    raster_zeta = raster_alloc(SURFACE_W * SURFACE_H * 4, &raster_zeta_p);
    uint32_t vertices_p;
    raster_vertices = raster_alloc(VERTEX_MAX * sizeof(vertex_t), &vertices_p);
    raster_texture = raster_alloc(64 * 64 * 4, &raster_texture_p);
    raster_texture_swizzled = raster_alloc(64 * 64 * 4, &raster_texture_swizzled_p);
    raster_texture_paletted = raster_alloc(128 * 128, &raster_texture_paletted_p);
    raster_palette = raster_alloc(1024, &raster_palette_p);
    if (!raster_color || !raster_zeta || !raster_vertices || !raster_texture || !raster_texture_swizzled ||
        !raster_texture_paletted || !raster_palette) {
        out("no memory for the surfaces");
        return 0;
    }
    raster_fill_textures();
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, 0xffffff);
    raster_begin();
    raster_flat(8, 8, 24, 24, 123456, 1.0f);
    raster_draw();
    raster_zeta_in_memory = zeta_at(10, 10) == 123456;
    gpu_leftovers();
    raster_idle();
    out("graphics started; depths read by %s", raster_zeta_in_memory ? "memory" : "search");
    return 1;
}

// The video mode. nxdk's XVideoSetMode(640, 480) picks 480p when the HDTV pack offers it, so on an HDTV pack the
// pack's 640x480 interlaced entry is set after it (NTSC 0801010Dh, PAL 60 Hz 08010119h, PAL 50 Hz 48030314h), the
// mode the reference was measured in. Other packs keep XVideoSetMode's mode. The state file gets "start video_480i"
// first, so a run the mode set stops leaves it out the next time.
void XVideoInit(DWORD dwMode, int width, int height, int bpp); // nxdk lib/hal/video.c, not in its header
static uint32_t video_480i_mode;
static const char *video_480i_note = "kept (not the HDTV pack)";
static void video_set(void)
{
    XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
    const DWORD encoder = XVideoGetEncoderSettings();
    if ((encoder & VIDEO_ADAPTER_MASK) != AV_PACK_HDTV) return;
    for (int k = 0; k < hung_count; k++)
        if (!strcmp(hung[k], "video_480i")) { video_480i_note = "skipped (stopped a run)"; return; }
    const DWORD region = encoder & VIDEO_STANDARD_MASK;
    video_480i_mode = region == 0x300 ? (encoder & VIDEO_60Hz ? 0x08010119u : 0x48030314u) : 0x0801010Du;
    state_add("start", "video_480i");
    XVideoInit(video_480i_mode, 640, 480, 32);
    state_add("done", "video_480i");
    video_480i_note = "set as the HDTV pack's";
}

#ifndef PROBE_NO_SOUND
// The APU brought up the way DirectSound does it, the probe's own GP program running, AC97 playing silence only if no
// mix is heard without it; then the sound sections (tests/sound/sound.h).
static void sound_tests(void)
{
    uint32_t pci_before = pci_command(0), pci_after = pci_command(1);
    out("PCI cmd %04X -> %04X  FECTL %08X SECTL %08X", (unsigned)(pci_before & 0xffff),
        (unsigned)(pci_after & 0xffff), (unsigned)rd(0x1100), (unsigned)rd(0x2000));
    dsp_snapshot();
    live("bring-up");
    apu_bring_up();
    wr(0x1000, 0xffffffffu); // clear pending interrupt status
    group();
    out("-- DSP memory access by reset state --");
    dsp_access(0, 0);
    dsp_access(0, 1);
    dsp_access(1, 1);
    dsp_reset(0, 0); // back to where DirectSound starts the GP from
    group();
    out("-- GP start --");
    live("GP start");
    out("GP program: the probe's own, booted the kernel's way");
    const int own_running = own_gp_start("own program");
    wr(0x2000, (rd(0x2000) & ~0x10u) | 0x08); // sample counter: mode 1, as the kernel (after the GP)
    uint32_t count_mode1 = xgscnt_delta();
    fifo_moves("counter on");
    // The sections read the voice processor's mix, not AC97's output. On a development kit (a debug kernel: the
    // version's QFE has bit 15 set) the sample counter ran 4845 per 100 ms on the APU's own clock but 247 once AC97
    // output started, so no frame was mixed. There the mix is looked for on the APU's own clock first, and AC97 starts
    // only if none is heard. A retail kernel starts AC97 first, as every sound reference measured on one was.
    show_dumps = 0;
    group();
    dsound_style = 1;
    const char *heard_by = 0;
    out("XGSCNT/100ms on the APU's own clock: %u (4800 = 48k)", (unsigned)count_mode1);
    if ((XboxKrnlVersion.Qfe & 0x8000) && baseline("K0") != 0)
        heard_by = own_running ? "the probe's GP program, AC97 off" : "a GP not seen running, AC97 off";
    if (!heard_by) {
        live("AC97 start");
        XAudioInit(16, 2, silence_callback, NULL);
        ac97_started = 1;
        const int nxdk_rings = ac97_rings_contiguous();
        if (nxdk_rings) {
            XAudioProvideSamples(silence, 4096, 0);
            XAudioProvideSamples(silence, 4096, 0);
        } else ac97_own_rings();
        XAudioPlay();
        Sleep(50);
        uint32_t count_ac97 = xgscnt_delta();
        fifo_moves("AC97 on");
        out("XGSCNT/100ms: mode1 %u, with AC97 %u (4800 = 48k)", (unsigned)count_mode1, (unsigned)count_ac97);
        out("AC97 rings: %s", nxdk_rings ? "nxdk's" : "the probe's (nxdk's cross a page)");
        // A slow counter with AC97 running: AC97 output paused, then the counter's mode set again.
        if (count_ac97 < 4000) {
            XAudioPause();
            Sleep(10);
            const uint32_t paused = xgscnt_delta();
            uint32_t again = paused;
            if (paused < 4000) {
                wr(0x2000, rd(0x2000) & ~0x18u);
                wr(0x2000, (rd(0x2000) & ~0x10u) | 0x08);
                again = xgscnt_delta();
            }
            out("XGSCNT/100ms: AC97 paused %u, counter mode set again %u", (unsigned)paused, (unsigned)again);
        }
    }
    out("FECTL %08X SECTL %08X FEfree %X", (unsigned)rd(0x1100), (unsigned)rd(0x2000), (unsigned)rd(0x20010));
    // Does the voice processor mix with the GP program running? Then with DirectSound's interrupt enables too (AFBh;
    // nothing is connected to the APU's interrupt, so the CPU never takes it).
    group();
    if (!heard_by && baseline("K") != 0) heard_by = own_running ? "the probe's GP program" : "a GP not seen running";
    if (!heard_by) {
        group();
        wr(0x1004, 0xafb);
        if (baseline("KI") != 0) heard_by = "the GP program + IEN AFB";
        out("ISTS with IEN AFB: %08X", (unsigned)rd(0x1000));
    }
    group();
    out("GP program running: %s", own_running ? "the probe's" : "none");
    out("mix heard with: %s", heard_by ? heard_by : "nothing");
    snd_voice_off(heard_by != 0);
    sound_sections();
    out("FE timeouts %d  FECTL %08X  voices used 2D %d 3D %d", fe_timeouts, (unsigned)rd(0x1100), next_2d - 64, next_3d);
}
#endif

int main(void)
{
    lines = MmAllocateContiguousMemory(MAX_LINES * (COLS + 1));
    if (lines) memset(lines, 0, MAX_LINES * (COLS + 1));
    // The data text and the state file before the video mode is set, so what is seen before it is kept, and a mode
    // set that stopped a run is left out of the next one.
    data_alloc();
    data_start();
    if (lines) {
        out(PROBE_TITLE "  (A/B turn pages)");
        out("kernel %u.%u.%u.%u", XboxKrnlVersion.Major, XboxKrnlVersion.Minor, XboxKrnlVersion.Build, XboxKrnlVersion.Qfe);
        if (save_base[0]) out("saving to %sprobe-results.txt and probe-data.txt", save_base);
        else out("CANNOT SAVE: run it from the hard disk");
    }
    data("kernel %u.%u.%u.%u\r\n", XboxKrnlVersion.Major, XboxKrnlVersion.Minor, XboxKrnlVersion.Build, XboxKrnlVersion.Qfe);
#ifndef PROBE_NO_SYSTEM
    data("video before the probe's mode set: saved frame %08X pcrtc start %08X\r\n", (unsigned)(uintptr_t)AvGetSavedDataAddress(),
         (unsigned)sy_g(0x600800));
    sy_video("before", 0);
    field_sample(0);
#endif
#ifndef PROBE_NO_SYSTEM
    sy_early();                  // first: RAM size and AGP as the program found them
#endif
#ifndef PROBE_NO_GRAPHICS
    inherit();                   // before the video mode is set or the GPU started
#endif
    video_set();
#ifndef PROBE_NO_SYSTEM
    field_sample(1);
#endif
    if (!lines) { debugPrint("no memory\n"); for (;;) Sleep(1000); }
    debugPrint(PROBE_TITLE ": measuring, about 5 minutes\n");
    debugPrint("Hold LT + RT + Back + Start to return to the dashboard.\n");
    if (!save_base[0]) debugPrint("CANNOT SAVE: run it from the hard disk, not a disc\n");
    usbh_core_init();
    usbh_xid_init();
    usb_ready = 1;

    voices = alloc_aligned(0x8000, 0x8000, &voices_p);
    sge = alloc_phys(0x4000, &sge_p);
    ssl = alloc_phys(0x4000, &ssl_p);
    hrtf_target = alloc_phys(0x4000, &hrtf_target_p);
    hrtf_current = alloc_phys(0x4000, &hrtf_current_p);
    notify = alloc_phys(0x4000, &notify_p);
    samples = alloc_aligned(0x1000, 0x1000, &samples_p);
    silence = alloc_aligned(0x1000, 0x1000, &silence_p);
    if (!voices || !sge || !ssl || !hrtf_target || !hrtf_current || !notify || !samples || !silence) {
        debugPrint("memory allocation failed\n");
        for (;;) Sleep(1000);
    }
    fill_sources();
    {
        const VIDEO_MODE mode = XVideoGetMode();
        out("video %dx%d, encoder %08X; 480i: %s", mode.width, mode.height, (unsigned)XVideoGetEncoderSettings(),
            video_480i_note);
        data("video mode: %dx%dx%d@%d encoder %08X; 480i %s %08X\r\n", mode.width, mode.height, mode.bpp, mode.refresh,
             (unsigned)XVideoGetEncoderSettings(), video_480i_note, (unsigned)video_480i_mode);
    }
#ifndef PROBE_NO_SYSTEM
    field_report(0);
    field_report(1);
    sy_video("after", 0);
#endif
    const int graphics = graphics_start();
#ifndef PROBE_NO_SYSTEM
    field_sample(2);
    field_report(2);
    pin_raster("after the graphics start");
#endif
#ifndef PROBE_NO_GRAPHICS
    if (graphics) {
        vertex_unit_tests();     // readback rdi mac ilu arl fetch
        depth_range_tests();     // wcases zmodes z24_end z24_title
        arl_s1();
        px_tests();              // px_*
    }
#endif
#ifndef PROBE_NO_SYSTEM
    if (graphics) {
        sy_gpu_busy();           // sy_dma_get
        mk_tests();              // mk_pfifo_shadow mk_report_dma mk_overlap
    }
    sy_tests();                  // sy_cpuid .. sy_mxcsr
    mk_e9();
    sy_port61();
    sy_tray();
    sy_hdd_info();
    cpu_timing_tests();          // tm_*
#endif
#ifndef PROBE_NO_GRAPHICS
    if (graphics) {
        tx_tests();              // tx_*
        imm_diffuse();           // after the texture sections, which read attribute values as they find them
        imm_shadow();
        imm_fetch();
        off_cal();
        off_ends();
        off_title2();
        r15_tests();             // r15_edges r15_depths r15_w r15_textures r15_quads
        // Last, so every section above keeps the state it was measured in.
        tx_late_tests();         // tx_csc tx_lodbias tx_edge tx_edge_sw tx_under pts_size tx_place
        xf_tests();              // xf_context xf_reset pg_regs
        ctx_load();
        pmc_clear();
        tx_cube2d();
        w_straddle();
        w_limit();
        fill_rule();
        depth_tie();
        cmb_round();
        bl_x8();
    }
#endif
    (void)graphics;
#ifndef PROBE_NO_SOUND
    sound_tests();
#else
    out("sound: left out of this build");
#endif
#ifndef PROBE_NO_SYSTEM
    sy_modes(video_set);         // last, and only when asked for by name: sets each video mode the AV pack lists
#endif
    if (!save_base[0]) out("not saved: run it from the hard disk");
    out("-- end --");
    snprintf(state_text, sizeof state_text, "complete\r\n");
    save_text("probe-state.txt", state_text, (unsigned)strlen(state_text));
    save_all();

    // Pages of up to 22 lines under the header; a block starts a new page rather than split.
    const int per_page = 21;
    static int page_first[256];
    int pages = 0, used = 0;
    for (int k = 0; k < line_count; k++) {
        int length = 1;
        if (group_start[k])
            while (k + length < line_count && !group_start[k + length]) length++;
        if (k == 0 || (group_start[k] && used + length > per_page && used) || used >= per_page) {
            if (pages < 255) page_first[pages++] = k;
            used = 0;
        }
        used++;
    }
    page_first[pages] = line_count;
    for (int page = 0, held_a = 1, held_b = 1;;) {
        debugClearScreen();
        debugPrint(PROBE_TITLE "  page %d/%d\n", page + 1, pages);
        for (int k = page_first[page]; k < page_first[page + 1]; k++) debugPrint("%s\n", lines[k]);
        debugPrint("  A: next page  B: previous page  LT+RT+Back+Start: dashboard\n");
        for (;;) {
            wait_ms(20);
            const int a = pad_a, b = pad_b;
            const int next = a && !held_a, back = b && !held_b;
            held_a = a;
            held_b = b;
            if (next) { page = (page + 1) % pages; break; }
            if (back) { page = (page + pages - 1) % pages; break; }
        }
    }
    return 0;
}
