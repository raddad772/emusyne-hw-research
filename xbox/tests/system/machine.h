// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Questions the system sections left open: how much RAM the console has, the GPU's AGP command before the probe
// starts the GPU, what port 61h's bits do over time, the tray state beside a read of the DVD drive, what a disk read's
// IO_STATUS_BLOCK.Information follows, and the video encoder's registers in each video mode. Uses system.h's helpers.
// None of these sections has been run on a console yet; reference/ has nothing for them.
//
// Nothing here writes to EEPROM, flash, a disk, the fan or the SMC, and PCI configuration is only read. The writes:
// one page allocated above 64 MB and freed again (sy_early), port 43h's read-back command for PIT channel 2's status
// (sy_port61, console build only) and the video modes sy_modes sets (each mode the AV pack lists, then the probe's own
// again, as main.c's video_set does).
//
// sy_early: main.c runs it first, before inherit, the video mode set and the GPU start, so these are the values the
//   program was started with. "agp B:D.F 4" then configuration words 40h-4Ch of 1:0.0 (the GPU; 4Ch its AGP command),
//   0:30.0 (the AGP bridge) and, in the console build, 0:0.0 (the host bridge). "ram 0:0.0 84h V" (console build
//   only), "ram 0:30.0 20h M 24h P" (the bridge's memory and prefetchable windows), "ram pfb 100200h C0 100204h C1
//   10020Ch S" (the GPU's memory configuration and size registers), "ram pages total T available A" (MmQueryStatistics,
//   decimal, 4 KB pages), "ram hardware flags F gpu G mcp M" (XboxHardwareInfo), "ram above 64 MB P" (the physical
//   address of a page the kernel gave from 04000000h-07FFFFFFh, or "none"). Then the encoder as the program found it:
//   "encoder launch ..." as sy_modes writes it.
// sy_port61: "pit2 status S" (PIT channel 2's status byte by the read-back command, count not latched); "b2b reads
//   512 ticks T changes N" then " t,VV" at each change of port 61h (t in TSC ticks from the start, 64 at most), the
//   reads back to back with interrupts off; then for spacings of 1 to 240 us, "every D us: changes C bit4 B4 bit5 B5
//   or O and A values ..." (64 reads D us apart, interrupts off: C changes of the byte, B4 and B5 changes of bits 4
//   and 5, the bytes ORed and ANDed, then the 64 bytes). A PC's refresh toggle (bit 4) changes every 15 us. The
//   PROBE_EMULATOR build leaves port 61h out, as sy_pm does.
// sy_tray: "smc" then SMC reads as sy_smbus writes them: 03h (tray) three times, 04h (AV pack), 0Fh, 1Bh; "cdrom open
//   S read R bytes B ticks T" (2048 bytes at offset 0 of \Device\CdRom0 through the kernel, 15 s at most; R pending:
//   the request had not ended and its buffer is left alone); "smc after" 03h twice more. Screen line: SMC 03h and
//   whether the drive read a disc (STATUS_SUCCESS), said it had none (C0000013h) or something else.
// sy_hdd_info: 512- to 4096-byte reads of \Device\Harddisk0\partition0 at sectors around 2000h (4 MB, where sy_hdd
//   reads; nothing is written), in an order that is not sector order: "SECTOR SIZE pre P status S bytes B extra E",
//   P the value IO_STATUS_BLOCK.Information held before the call, B its value after, E = B - SIZE (decimal). sy_hdd's
//   512-byte reads at sectors 2000h-2005h, in order, gave +0 to +5; its larger reads, all at sectors with sector & 7 =
//   6, gave +6. This sets apart sector & 7, a count of reads, and a value carried over from before the call.
// sy_modes (last, after the sound sections; only in a run that asks for it by name, see harness/data.h: setting the
//   console's other modes locked a console in an earlier build): "modes N" then "WxH@R" for each mode XVideoListModes gives at 32 bits
//   for this AV pack and refresh. Then for each, "encoder set ..." after XVideoSetMode and 100 ms, and the GPU's
//   video registers as sy_vblank's lines (system.h's sy_video_registers); "skipped WxH: no memory" when a frame
//   would not fit, "skipped mode WxH@R: it stopped a run" for a mode that stopped an earlier run (the others run
//   again). Last "encoder probe ..." once the probe's own mode is set again.
// "encoder TAG mode WxHxBPP@R settings E at AA errors N" (XVideoGetMode, XVideoGetEncoderSettings, the encoder's
//   SMBus address: 8Ah Conexant, D4h Focus, E0h Xcalibur) then its 256 registers, 32 a line (EE a failed read), as
//   sy_smbus writes them; "encoder TAG ... absent" when none answers.

// ---------------------------------------------------------------- the encoder's registers in the current mode
static uint8_t mach_encoder_address(void)
{
    static const uint8_t encoders[] = {0x8a, 0xd4, 0xe0};
    for (int e = 0; e < 3; e++) {
        ULONG value;
        if (NT_SUCCESS(HalReadSMBusValue(encoders[e], 0, FALSE, &value))) return encoders[e];
    }
    return 0;
}
static void mach_encoder_dump(const char *tag)
{
    const VIDEO_MODE mode = XVideoGetMode();
    const uint8_t address = mach_encoder_address();
    data("encoder %s mode %dx%dx%d@%d settings %08X", tag, mode.width, mode.height, mode.bpp, mode.refresh,
         (unsigned)XVideoGetEncoderSettings());
    if (!address) { data(" absent\r\n"); return; }
    static uint8_t bytes[256];
    unsigned errors = 0;
    for (int k = 0; k < 256; k++) {
        ULONG value = 0xff;
        if (errors > 16) value = 0xee;
        else if (!NT_SUCCESS(HalReadSMBusValue(address, (UCHAR)k, FALSE, &value))) { errors++; value = 0xee; }
        bytes[k] = (uint8_t)value;
    }
    data(" at %02X errors %u\r\n", address, errors);
    for (int k = 0; k < 256; k++) data("%02X%s", bytes[k], k % 32 == 31 ? "\r\n" : " ");
}

// ---------------------------------------------------------------- sy_early: RAM size and AGP at start-up
static void sy_early(void)
{
    if (!section_begin("sy_early")) return;
    static const uint8_t functions[][3] = {
        {1, 0, 0}, {0, 30, 0},
#ifndef PROBE_EMULATOR
        {0, 0, 0},
#endif
    };
    for (unsigned f = 0; f < sizeof functions / 3; f++) {
        uint32_t w[4];
        for (int k = 0; k < 4; k++) w[k] = sy_pci(functions[f][0], functions[f][1], functions[f][2], 0x40 + k * 4);
        char label[24];
        snprintf(label, sizeof label, "agp %d:%d.%d", functions[f][0], functions[f][1], functions[f][2]);
        data_words(label, w, 4);
    }
    const uint32_t agp_command = sy_pci(1, 0, 0, 0x4c);
#ifndef PROBE_EMULATOR
    const uint32_t top = sy_pci(0, 0, 0, 0x84);
    data("ram 0:0.0 84h %08X\r\n", (unsigned)top);
#endif
    data("ram 0:30.0 20h %08X 24h %08X\r\n", (unsigned)sy_pci(0, 30, 0, 0x20), (unsigned)sy_pci(0, 30, 0, 0x24));
    const uint32_t size = sy_g(0x10020c);
    data("ram pfb 100200h %08X 100204h %08X 10020Ch %08X\r\n", (unsigned)sy_g(0x100200), (unsigned)sy_g(0x100204), (unsigned)size);
    MM_STATISTICS stats;
    memset(&stats, 0, sizeof stats);
    stats.Length = sizeof stats;
    const NTSTATUS queried = MmQueryStatistics(&stats);
    if (NT_SUCCESS(queried))
        data("ram pages total %u available %u\r\n", (unsigned)stats.TotalPhysicalPages, (unsigned)stats.AvailablePages);
    else data("ram pages not read %08X\r\n", (unsigned)queried);
    data("ram hardware flags %08X gpu %02X mcp %02X\r\n", (unsigned)XboxHardwareInfo.Flags, XboxHardwareInfo.GpuRevision,
         XboxHardwareInfo.McpRevision);
    // One page from above 64 MB, if the kernel has any there; freed at once.
    void *const above = MmAllocateContiguousMemoryEx(0x1000, 0x04000000, 0x07ffffff, 0, PAGE_READWRITE);
    if (above) {
        data("ram above 64 MB %08X\r\n", (unsigned)MmGetPhysicalAddress(above));
        MmFreeContiguousMemory(above);
    } else data("ram above 64 MB none\r\n");
    mach_encoder_dump("launch");
    out("sy_early: AGP command %08X, pfb size %08X", (unsigned)agp_command, (unsigned)size);
    out("sy_early: %u pages, a page above 64 MB: %s", NT_SUCCESS(queried) ? (unsigned)stats.TotalPhysicalPages : 0u,
        above ? "yes" : "no");
    section_end("sy_early");
}

// ---------------------------------------------------------------- sy_port61: port 61h over time
static void sy_port61(void)
{
    if (!section_begin("sy_port61")) return;
#ifdef PROBE_EMULATOR
    data("left out of the emulator build\r\n");
#else
    uint32_t flags = sy_irq_off();
    sy_out8(0x43, 0xe8); // read-back: status of channel 2, count not latched
    const uint8_t status = sy_in8(0x42);
    sy_irq_on(flags);
    data("pit2 status %02X\r\n", status);
    static uint32_t when[64];
    static uint8_t what[64];
    unsigned n = 0;
    uint8_t last = 0, seen_or = 0, seen_and = 0xff;
    flags = sy_irq_off();
    const uint32_t start = sy_t();
    for (int k = 0; k < 512; k++) {
        const uint8_t v = sy_in8(0x61);
        const uint32_t t = sy_t() - start;
        if ((!k || v != last) && n < 64) { when[n] = t; what[n++] = v; }
        last = v;
        seen_or |= v;
        seen_and &= v;
    }
    const uint32_t took = sy_t() - start;
    sy_irq_on(flags);
    data("b2b reads 512 ticks %X changes %u", (unsigned)took, n ? n - 1 : 0);
    for (unsigned k = 0; k < n; k++) data(" %X,%02X", (unsigned)when[k], what[k]);
    data("\r\n");
    static const uint16_t spacings[] = {1, 2, 5, 10, 15, 20, 30, 60, 120, 240};
    for (unsigned s = 0; s < sizeof spacings / 2; s++) {
        uint8_t v[64];
        flags = sy_irq_off();
        for (int k = 0; k < 64; k++) {
            v[k] = sy_in8(0x61);
            sy_spin(SY_US(spacings[s]));
        }
        sy_irq_on(flags);
        unsigned changes = 0, bit4 = 0, bit5 = 0;
        uint8_t o = v[0], a = v[0];
        for (int k = 1; k < 64; k++) {
            changes += v[k] != v[k - 1];
            bit4 += (v[k] ^ v[k - 1]) >> 4 & 1;
            bit5 += (v[k] ^ v[k - 1]) >> 5 & 1;
            o |= v[k];
            a &= v[k];
        }
        seen_or |= o;
        seen_and &= a;
        data("every %u us: changes %u bit4 %u bit5 %u or %02X and %02X values ", spacings[s], changes, bit4, bit5, o, a);
        for (int k = 0; k < 64; k++) data("%02X", v[k]);
        data("\r\n");
    }
    out("sy_port61: bits seen set %02X, always set %02X", seen_or, seen_and);
#endif
    section_end("sy_port61");
}

// ---------------------------------------------------------------- sy_tray: the SMC's tray state and the DVD drive
static void sy_tray(void)
{
    if (!section_begin("sy_tray")) return;
    static const uint8_t smc[] = {0x03, 0x03, 0x03, 0x04, 0x0f, 0x1b};
    ULONG tray = 0xff;
    HalReadSMBusValue(0x20, 0x03, FALSE, &tray);
    data("smc ");
    for (unsigned k = 0; k < sizeof smc; k++) sy_smb_read(0x20, smc[k], 0);
    data("\r\n");
    ANSI_STRING path;
    OBJECT_ATTRIBUTES object;
    static IO_STATUS_BLOCK io; // not on the stack: a request that has not ended may still write it
    HANDLE drive = NULL, event = NULL;
    uint32_t buffer_p;
    uint8_t *const buffer = alloc_aligned(0x1000, 0x1000, &buffer_p);
    RtlInitAnsiString(&path, "\\Device\\CdRom0");
    InitializeObjectAttributes(&object, &path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    const NTSTATUS opened = NtOpenFile(&drive, GENERIC_READ | SYNCHRONIZE, &object, &io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_NO_INTERMEDIATE_BUFFERING);
    NTSTATUS status = opened;
    int pending = 0;
    uint32_t took = 0;
    memset(&io, 0, sizeof io);
    if (buffer && NT_SUCCESS(opened) && NT_SUCCESS(NtCreateEvent(&event, NULL, SynchronizationEvent, FALSE))) {
        LARGE_INTEGER offset;
        offset.QuadPart = 0;
        const uint32_t start = sy_t();
        status = NtReadFile(drive, event, NULL, NULL, &io, buffer, 2048, &offset);
        if (status == STATUS_PENDING) {
            LARGE_INTEGER limit;
            limit.QuadPart = -10000LL * 15000; // 15 s
            status = NtWaitForSingleObject(event, FALSE, &limit);
            if (status == STATUS_SUCCESS) status = io.Status;
            else pending = 1;
        }
        took = sy_t() - start;
    }
    if (pending) data("cdrom open %08X read pending bytes - ticks %X\r\n", (unsigned)opened, (unsigned)took);
    else data("cdrom open %08X read %08X bytes %X ticks %X\r\n", (unsigned)opened, (unsigned)status, (unsigned)io.Information, (unsigned)took);
    if (!pending) {
        if (event) NtClose(event);
        if (drive) NtClose(drive);
    }
    data("smc after ");
    sy_smb_read(0x20, 0x03, 0);
    sy_smb_read(0x20, 0x03, 0);
    data("\r\n");
    const char *media = pending ? "no answer" : !NT_SUCCESS(opened) ? "not opened" : status == STATUS_SUCCESS ? "a disc read" :
                        (uint32_t)status == 0xc0000013u ? "no media" : "other";
    out("sy_tray: SMC 03h %02X, drive: %s (%08X)", (unsigned)(tray & 0xff), media, (unsigned)status);
    section_end("sy_tray");
}

// ---------------------------------------------------------------- sy_hdd_info: what IO_STATUS_BLOCK.Information follows
static void sy_hdd_info(void)
{
    if (!section_begin("sy_hdd_info")) return;
    ANSI_STRING path;
    OBJECT_ATTRIBUTES object;
    static IO_STATUS_BLOCK io; // not on the stack: a request that has not ended may still write it
    HANDLE disc = NULL, event = NULL;
    uint32_t buffer_p;
    uint8_t *const buffer = alloc_aligned(0x1000, 0x1000, &buffer_p);
    RtlInitAnsiString(&path, "\\Device\\Harddisk0\\partition0");
    InitializeObjectAttributes(&object, &path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    NTSTATUS status = NtOpenFile(&disc, GENERIC_READ | SYNCHRONIZE, &object, &io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_NO_INTERMEDIATE_BUFFERING);
    if (!buffer || !NT_SUCCESS(status) || !NT_SUCCESS(NtCreateEvent(&event, NULL, SynchronizationEvent, FALSE))) {
        data("not opened %08X\r\n", (unsigned)status);
        if (disc) NtClose(disc);
        section_end("sy_hdd_info");
        return;
    }
    // sector, bytes, Information before the call
    static const uint32_t reads[][3] = {
        {0x2003, 512, 0}, {0x2007, 512, 0}, {0x2000, 512, 0}, {0x2003, 512, 0}, {0x2005, 512, 0}, {0x2001, 512, 0},
        {0x2006, 512, 0}, {0x2002, 512, 0}, {0x2004, 512, 0}, {0x200b, 512, 0}, {0x2008, 512, 0}, {0x2003, 512, 0x1000},
        {0x2000, 512, 0x55}, {0x2000, 1024, 0}, {0x2005, 1024, 0}, {0x2000, 4096, 0}, {0x2003, 4096, 0}, {0x2006, 4096, 0},
        {0x2001, 2048, 0}, {0x2007, 512, 0}};
    int lowest = 0x7fffffff, highest = -0x7fffffff;
    for (unsigned k = 0; k < sizeof reads / sizeof reads[0]; k++) {
        LARGE_INTEGER offset;
        offset.QuadPart = (LONGLONG)reads[k][0] * 512;
        memset(&io, 0, sizeof io);
        io.Information = reads[k][2];
        status = NtReadFile(disc, event, NULL, NULL, &io, buffer, reads[k][1], &offset);
        if (status == STATUS_PENDING) {
            LARGE_INTEGER limit;
            limit.QuadPart = -10000LL * 1000; // a second
            status = NtWaitForSingleObject(event, FALSE, &limit);
            if (status == STATUS_SUCCESS) status = io.Status;
        }
        const int extra = (int)io.Information - (int)reads[k][1];
        data("%X %u pre %X status %08X bytes %X extra %d\r\n", (unsigned)reads[k][0], (unsigned)reads[k][1],
             (unsigned)reads[k][2], (unsigned)status, (unsigned)io.Information, extra);
        if (status != STATUS_SUCCESS) break; // a request that has not ended: leave its buffer and handle alone
        if (extra < lowest) lowest = extra;
        if (extra > highest) highest = extra;
    }
    if (status == STATUS_SUCCESS) {
        NtClose(event);
        NtClose(disc);
        out("sy_hdd_info: Information - bytes from %d to %d", lowest, highest);
    } else out("sy_hdd_info: a read ended %08X", (unsigned)status);
    section_end("sy_hdd_info");
}

// ---------------------------------------------------------------- sy_modes: the encoder in each video mode
// restore sets the probe's own mode again (main.c's video_set). Not in a run unless asked for by name (section_selected).
static void sy_modes(void (*restore)(void))
{
    section_resume("sy_modes", "mode "); // a mode that stopped a run is left out, the others run
    if (!section_begin("sy_modes")) return;
    static VIDEO_MODE modes[24];
    unsigned n = 0;
    VIDEO_MODE mode;
    void *at = NULL;
    while (n < 24 && XVideoListModes(&mode, 32, REFRESH_DEFAULT, &at)) modes[n++] = mode;
    data("modes %u", n);
    for (unsigned k = 0; k < n; k++) data(" %dx%d@%d", modes[k].width, modes[k].height, modes[k].refresh);
    data("\r\n");
    unsigned dumped = 0;
    for (unsigned k = 0; k < n; k++) {
        // The new frame is allocated before the old one is freed: leave 1 MB over.
        MM_STATISTICS stats;
        memset(&stats, 0, sizeof stats);
        stats.Length = sizeof stats;
        const uint32_t frame = (uint32_t)modes[k].width * (uint32_t)modes[k].height * 4;
        if (!NT_SUCCESS(MmQueryStatistics(&stats)) || stats.AvailablePages * 4096u < frame + 0x100000u) {
            data("skipped %dx%d: no memory\r\n", modes[k].width, modes[k].height);
            continue;
        }
        char step[40];
        snprintf(step, sizeof step, "mode %dx%d@%d", modes[k].width, modes[k].height, modes[k].refresh);
        if (step_stopped("sy_modes", step)) {
            data("skipped %s: it stopped a run\r\n", step);
            continue;
        }
        state_add("step", step);
        if (!XVideoSetMode(modes[k].width, modes[k].height, 32, modes[k].refresh)) {
            data("%s not set\r\n", step);
            continue;
        }
        timed_sleep(100);
        mach_encoder_dump("set");
        sy_video_registers();
        dumped++;
    }
    restore();
    timed_sleep(100);
    debugClearScreen();
    mach_encoder_dump("probe");
    out("sy_modes: %u modes listed, %u read", n, dumped);
    section_end("sy_modes");
}
