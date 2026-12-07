// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Graphics contexts and resets: what replaces or clears the vertex constants a program inherits. A channel's graphics
// context image in instance memory holds 192 constant rows at offset 231Ch (16 bytes a row, words w, z, y, x as RDI
// has them); CHANNEL_CTX_STATUS 1 loads the context at CHANNEL_CTX_POINTER, 2 saves it.
//   inherit     PMC_ENABLE at the program's start, and rows c96-c191 through RDI (select 17h) before the program sets
//               a video mode or starts the GPU (PGRAPH off: 78.84 ms, then switched on).
//   ctx_load    rows c0-c191 filled with xf_reset's 5Arrk05h words, the FIFO held, then on the probe's own (pbkit's)
//               context: its image's rows read; the context saved (STATUS 2, as pbkit does when it switches away);
//               the image's rows read again; the image's rows set to A5rrk05h; the context loaded (STATUS 1, as
//               pbkit's context switch does); both RDI banks (17h, CCh) read: fill, image, zero or other. Then c96
//               written through RDI 17h alone and both banks read (are the banks one?). If the load took nothing,
//               once more with the image's word 0 bit 0 (the 3D channel bit) set.
//   pmc_clear   PMC_ENABLE as found, after FFFFFFFFh, 11111110h and FFFFFFFFh (which bits the chip keeps); then each
//               case: rows filled, the FIFO held, then
//                 PGRAPH off long   PGRAPH's bit off for 78.84 ms, PFIFO left on, then on
//                 PFIFO quick       PFIFO's bit off and on back to back
//                 PFIFO off long    PFIFO's bit off for 78.84 ms
//                 launch            as measured on a title's launch: 01110000h, 78.779 ms, FFFFFFFFh, 64 us,
//                                   FFFFFFFFh, then PGRAPH's bit off / on (the graphics library's reset)
//                 launch fast       the same with no waits
//               rows read right after, and again after the probe's fresh start: kept, zero or other.
// Nothing risky: the context save and load are the ones pbkit makes on every context switch, on pbkit's own context;
// PMC_ENABLE gets only the values a title launch writes; the GPU is set up again after each case (PFIFO's registers,
// which switching PFIFO off resets, written back as pb_init set them).
#define GC_IMAGE_ROWS 0x231cu
static uint32_t gc_rows[XF_ROWS * 4];
static uint32_t gc_image_word(unsigned row, unsigned k) { return 0xa5000005u | row << 12 | k << 8; }
static void gc_take_select(uint32_t select)
{
    for (unsigned r = 0; r < XF_ROWS; r++)
        for (unsigned k = 0; k < 4; k++) gc_rows[r * 4 + k] = rdi_read(select, r * 16 + (3 - k) * 4); // w, z, y, x (v16)
}
static void gc_take(void) { gc_take_select(0x17); }
// Rows of gc_rows: the fill, the image's words (if image), zero, or other.
static void gc_count(const char *label, int image)
{
    unsigned fill = 0, img = 0, zero = 0, other = 0;
    for (unsigned r = 0; r < XF_ROWS; r++) {
        int is_fill = 1, is_image = image, is_zero = 1;
        for (unsigned k = 0; k < 4; k++) {
            const uint32_t w = gc_rows[r * 4 + k];
            if (w != xf_fill_word(r, k)) is_fill = 0;
            if (w != gc_image_word(r, k)) is_image = 0;
            if (w) is_zero = 0;
        }
        fill += is_fill;
        img += is_image;
        zero += is_zero;
        other += !is_fill && !is_image && !is_zero;
    }
    data_words(label, gc_rows, XF_ROWS * 4);
    if (image) out("%s: %u fill, %u image, %u zero, %u other", label, fill, img, zero, other);
    else out("%s: %u fill, %u zero, %u other", label, fill, zero, other);
    out("  c96: %08X %08X %08X %08X", (unsigned)gc_rows[96 * 4], (unsigned)gc_rows[96 * 4 + 1],
        (unsigned)gc_rows[96 * 4 + 2], (unsigned)gc_rows[96 * 4 + 3]);
}

// inherit: the rows a program finds at its start, before it sets a video mode or starts the GPU.
static void inherit(void)
{
    if (!section_begin("inherit")) return;
    const uint32_t enable = VIDEOREG(NV_PMC_ENABLE);
    out("PMC_ENABLE at start: %08X", (unsigned)enable);
    if (!(enable & NV_PMC_ENABLE_PGRAPH_ENABLED)) {
        // PGRAPH off: wait as long as a launch leaves it off before the program's graphics library switches it
        // on (78.84 ms, measured on a title's launch), then switch it on and read anyway.
        KeStallExecutionProcessor(78840);
        VIDEOREG(NV_PMC_ENABLE) = enable | NV_PMC_ENABLE_PGRAPH_ENABLED;
        out("  PGRAPH was off: on after 78.84 ms, now %08X", (unsigned)VIDEOREG(NV_PMC_ENABLE));
    }
    gc_take();
    const uint32_t after = VIDEOREG(NV_PMC_ENABLE);
    data("inherit: PMC_ENABLE %08X at start, %08X after the rows were read%s\r\n", (unsigned)enable, (unsigned)after,
         (enable & NV_PMC_ENABLE_PGRAPH_ENABLED) ? "" : " (PGRAPH was off and was switched on)");
    unsigned zero = 0;
    for (unsigned r = 96; r < XF_ROWS; r++) {
        int is_zero = 1;
        for (unsigned k = 0; k < 4; k++) if (gc_rows[r * 4 + k]) is_zero = 0;
        zero += is_zero;
    }
    // Rows c0-c95 hold what the program that ran before left (its viewport and transforms): not recorded.
    data_words("at start, c96-c191", gc_rows + 96 * 4, (XF_ROWS - 96) * 4);
    out("at start: c96-c191 zero rows %u of 96", zero);
    section_end("inherit");
}

// Holds the FIFO, as the fresh start does before its reset.
static void gc_hold(void)
{
    VIDEOREG(NV_PFIFO_CACHES) = 0;
    VIDEOREG(NV_PFIFO_CACHE1_DMA_PUSH) = 0;
    VIDEOREG(NV_PFIFO_CACHE1_PULL0) = 0;
    VIDEOREG(NV_PFIFO_CACHE1_PUSH0) = 0;
    VIDEOREG(NV_PGRAPH_FIFO) = 0;
}

// ctx_load: a context save and load on pbkit's own context.
static void gc_image_count(const char *label, uint32_t base)
{
    for (unsigned r = 0; r < XF_ROWS; r++)
        for (unsigned k = 0; k < 4; k++) gc_rows[r * 4 + k] = VIDEOREG(base + GC_IMAGE_ROWS + r * 16 + (3 - k) * 4);
    gc_count(label, 1);
}
static int gc_ctx(uint32_t status) // 1: load the image at CHANNEL_CTX_POINTER, 2: save to it (pbkit's values)
{
    VIDEOREG(NV_PGRAPH_CHANNEL_CTX_STATUS) = status;
    return gpu_until(NV_PGRAPH_STATUS, 0xffffffffu, 0, 100);
}
static void gc_image_set(uint32_t base)
{
    for (unsigned r = 0; r < XF_ROWS; r++)
        for (unsigned k = 0; k < 4; k++) VIDEOREG(base + GC_IMAGE_ROWS + r * 16 + (3 - k) * 4) = gc_image_word(r, k);
}
static void gc_load_read(const char *label)
{
    char name[64];
    snprintf(name, sizeof name, "%s, RDI 17", label);
    gc_take_select(0x17);
    gc_count(name, 1);
    snprintf(name, sizeof name, "%s, RDI CC", label);
    gc_take_select(0xcc);
    gc_count(name, 1);
}
static void ctx_load(void)
{
    if (!tx_begin("ctx_load")) return;
    tx_setup();
    vp_setup();
    xf_fill();
    raster_idle();
    gc_hold();
    if (!gpu_until(NV_PGRAPH_STATUS, 0xffffffffu, 0, 100)) {
        out("ctx_load: PGRAPH not idle");
        tx_end("ctx_load");
        return;
    }
    const uint32_t inst = VIDEOREG(NV_PGRAPH_CHANNEL_CTX_POINTER) & NV_PGRAPH_CHANNEL_CTX_POINTER_INST;
    const uint32_t base = NV_PRAMIN + (inst << 4);
    const uint32_t word0 = VIDEOREG(base);
    data("ctx_load: CHANNEL_CTX_POINTER %04X, CTX_USER %08X, CTX_CONTROL %08X, image word 0 %08X\r\n", (unsigned)inst,
         (unsigned)VIDEOREG(NV_PGRAPH_CTX_USER), (unsigned)VIDEOREG(NV_PGRAPH_CTX_CONTROL), (unsigned)word0);
    out("context at %04X, image word 0 %08X", (unsigned)inst, (unsigned)word0);
    gc_image_count("image before the save", base);
    const int saved = gc_ctx(2);
    if (!saved) out("  the save did not go idle");
    gc_image_count("image after the save", base);
    data("ctx_load: image word 0 after the save %08X\r\n", (unsigned)VIDEOREG(base));
    gc_image_set(base);
    const int loaded = gc_ctx(1);
    if (!loaded) out("  the load did not go idle");
    gc_load_read("after the load");
#ifndef PROBE_EMULATOR // console only: an emulator may not model a constant written through RDI, and stop on it
    // Are the banks one? c96 through RDI 17h alone.
    static const uint32_t c96[4] = {0x3f800000u, 0x40000000u, 0x40400000u, 0x40800000u}; // x, y, z, w
    VIDEOREG(NV_PGRAPH_RDI_INDEX) = (0x17u << 16) | (96 * 16);
    for (unsigned k = 0; k < 4; k++) VIDEOREG(NV_PGRAPH_RDI_DATA) = c96[3 - k];
    uint32_t b17[4], bcc[4];
    for (unsigned k = 0; k < 4; k++) {
        b17[k] = rdi_read(0x17, 96 * 16 + (3 - k) * 4);
        bcc[k] = rdi_read(0xcc, 96 * 16 + (3 - k) * 4);
    }
    data("ctx_load: c96 written through RDI 17 (1 2 3 4): 17 %08X %08X %08X %08X, CC %08X %08X %08X %08X\r\n",
         (unsigned)b17[0], (unsigned)b17[1], (unsigned)b17[2], (unsigned)b17[3], (unsigned)bcc[0], (unsigned)bcc[1],
         (unsigned)bcc[2], (unsigned)bcc[3]);
    out("c96 via RDI 17: 17 %08X.. CC %08X..", (unsigned)b17[0], (unsigned)bcc[0]);
#endif
    // Nothing taken from the image: once more with the 3D channel bit in word 0.
    gc_take_select(0x17);
    unsigned taken = 0;
    for (unsigned r = 0; r < XF_ROWS; r++) taken += gc_rows[r * 4] == gc_image_word(r, 0);
    if (!taken && !(VIDEOREG(base) & 1)) {
        out("the load took no row: again with image word 0 bit 0");
        VIDEOREG(base) = VIDEOREG(base) | 1;
        gc_image_set(base);
        if (!gc_ctx(1)) out("  the load did not go idle");
        gc_load_read("after the load, word 0 bit 0 set");
        VIDEOREG(base) = word0;
    }
    raster_timeouts = 3;
    if (!gpu_fresh()) out("ctx_load: the fresh start failed");
    tx_setup();
    tx_end("ctx_load");
}

// pmc_clear: PMC_ENABLE's bits, and which use of them clears the rows.
static void gc_bit12(void) // Direct3D's reset: read-modify-write, PGRAPH off then on
{
    VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) & NV_PMC_ENABLE_PGRAPH_DISABLED;
    VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) | NV_PMC_ENABLE_PGRAPH_ENABLED;
}
#define GC_PFIFO 0x00000100u
// PFIFO's registers as pb_init set them (and the FIFO held): switching PFIFO off resets them, and the fresh start's
// pb_kill needs its channel to fetch again. Written back in pb_init's order: the tables and timing, the mode, the
// channel, then the access bits (still held).
static const uint32_t gc_pfifo_regs[] = {
    NV_PFIFO_RAMHT, NV_PFIFO_RAMFC, NV_PFIFO_DELAY_0, NV_PFIFO_DMA_TIMESLICE, NV_PFIFO_SIZE, NV_PFIFO_RUNOUT_PUT,
    NV_PFIFO_RUNOUT_GET, NV_PFIFO_CACHE1_PUT, NV_PFIFO_CACHE1_GET, NV_PFIFO_INTR_EN_0, NV_PFIFO_MODE, NV_PFIFO_DMA,
    NV_PFIFO_CACHE1_PUSH1, NV_PFIFO_CACHE1_DMA_PUT, NV_PFIFO_CACHE1_DMA_GET, NV_PFIFO_CACHE1_DMA_INSTANCE,
    NV_PFIFO_CACHE1_DMA_CTL, NV_PFIFO_CACHE1_DMA_STATE, NV_PFIFO_CACHE1_ENGINE, NV_PFIFO_CACHE1_DMA_FETCH,
    NV_PFIFO_CACHE1_DMA_PUSH, NV_PFIFO_CACHE1_PULL0, NV_PFIFO_CACHE1_PUSH0, NV_PFIFO_CACHES,
};
#define GC_PFIFO_REGS (sizeof gc_pfifo_regs / sizeof gc_pfifo_regs[0])
static uint32_t gc_pfifo_saved[GC_PFIFO_REGS];
static void gc_pfifo_save(void)
{
    for (unsigned k = 0; k < GC_PFIFO_REGS; k++) gc_pfifo_saved[k] = VIDEOREG(gc_pfifo_regs[k]);
}
static void gc_pfifo_restore(const char *label)
{
    uint32_t reset[GC_PFIFO_REGS] = {0};
#ifndef PROBE_EMULATOR // console only: an emulator may not model what the reset leaves in some of them
    for (unsigned k = 0; k < GC_PFIFO_REGS; k++) reset[k] = VIDEOREG(gc_pfifo_regs[k]);
#endif
    for (unsigned k = 0; k < GC_PFIFO_REGS; k++) VIDEOREG(gc_pfifo_regs[k]) = gc_pfifo_saved[k];
    char name[80];
    snprintf(name, sizeof name, "%s: PFIFO registers saved, then after the reset", label);
    data_words(name, gc_pfifo_saved, GC_PFIFO_REGS);
    data_words("", reset, GC_PFIFO_REGS);
}
enum { GC_PGRAPH_LONG, GC_PFIFO_QUICK, GC_PFIFO_LONG, GC_LAUNCH, GC_LAUNCH_FAST };
static void gc_case(const char *label, int kind)
{
    tx_setup();
    vp_setup();
    xf_fill();
    raster_idle();
    gc_hold();
    const uint32_t found = VIDEOREG(NV_PMC_ENABLE);
    gc_pfifo_save();
    uint32_t off = 0;
    switch (kind) {
        case GC_PGRAPH_LONG:
            VIDEOREG(NV_PMC_ENABLE) = found & NV_PMC_ENABLE_PGRAPH_DISABLED;
            off = VIDEOREG(NV_PMC_ENABLE);
            KeStallExecutionProcessor(78840);
            VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) | NV_PMC_ENABLE_PGRAPH_ENABLED;
            break;
        case GC_PFIFO_QUICK:
        case GC_PFIFO_LONG:
            VIDEOREG(NV_PMC_ENABLE) = found & ~GC_PFIFO;
            off = VIDEOREG(NV_PMC_ENABLE);
            if (kind == GC_PFIFO_LONG) KeStallExecutionProcessor(78840);
            VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) | GC_PFIFO;
            break;
        default: // the launch: the kernel's restore, then Direct3D's
            VIDEOREG(NV_PMC_ENABLE) = 0x01110000u;
            off = VIDEOREG(NV_PMC_ENABLE);
            if (kind == GC_LAUNCH) KeStallExecutionProcessor(78779);
            VIDEOREG(NV_PMC_ENABLE) = 0xffffffffu;
            if (kind == GC_LAUNCH) KeStallExecutionProcessor(64);
            VIDEOREG(NV_PMC_ENABLE) = 0xffffffffu;
            gc_bit12();
            break;
    }
    const uint32_t on = VIDEOREG(NV_PMC_ENABLE);
    if (kind != GC_PGRAPH_LONG) gc_pfifo_restore(label);
    data("%s: PMC_ENABLE found %08X, while off %08X, after %08X\r\n", label, (unsigned)found, (unsigned)off, (unsigned)on);
    char name[64];
    snprintf(name, sizeof name, "%s, right after", label);
    gc_take();
    gc_count(name, 0);
    raster_timeouts = 3;
    if (!gpu_fresh()) {
        out("%s: the fresh start failed", label);
        return;
    }
    snprintf(name, sizeof name, "%s, after the fresh start", label);
    gc_take();
    gc_count(name, 0);
}
static void pmc_clear(void)
{
    if (!tx_begin("pmc_clear")) return;
    // pmc_bits: which bits PMC_ENABLE keeps.
    raster_idle();
    gc_hold();
    uint32_t r[4];
    r[0] = VIDEOREG(NV_PMC_ENABLE);
    VIDEOREG(NV_PMC_ENABLE) = 0xffffffffu;
    r[1] = VIDEOREG(NV_PMC_ENABLE);
    VIDEOREG(NV_PMC_ENABLE) = 0x11111110u;
    r[2] = VIDEOREG(NV_PMC_ENABLE);
    VIDEOREG(NV_PMC_ENABLE) = 0xffffffffu;
    r[3] = VIDEOREG(NV_PMC_ENABLE);
    data("pmc_bits: as found %08X, after FFFFFFFFh %08X, after 11111110h %08X, after FFFFFFFFh %08X\r\n",
         (unsigned)r[0], (unsigned)r[1], (unsigned)r[2], (unsigned)r[3]);
    out("PMC_ENABLE: found %08X, all %08X", (unsigned)r[0], (unsigned)r[1]);
    out("  after 11111110h %08X, all again %08X", (unsigned)r[2], (unsigned)r[3]);
    raster_timeouts = 3;
    if (!gpu_fresh()) { out("pmc_clear: fresh start failed"); tx_end("pmc_clear"); return; }
    static const struct { const char *label; int kind; } cases[] = {
        {"PGRAPH off long", GC_PGRAPH_LONG}, {"PFIFO quick", GC_PFIFO_QUICK}, {"PFIFO off long", GC_PFIFO_LONG},
        {"launch", GC_LAUNCH}, {"launch fast", GC_LAUNCH_FAST},
    };
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        poll_pads();
        gc_case(cases[k].label, cases[k].kind);
    }
    tx_setup();
    tx_end("pmc_clear");
}
