// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The GPU's errors, taken by the probe, and a GPU that runs for every graphics section.
// nxdk's pbkit handler stops the machine at a PGRAPH error, and a GPU left busy after an error would make every later
// graphics section measure nothing. So:
// - between gpu_mask() and gpu_unmask() the GPU's interrupts are off; gpu_poll() notes an error while the probe waits
//   ("gpu error INTR source NSOURCE at METHOD data DATA", GPU_LOGGED a section at most) and lets the engine go on;
// - a 3 s wait without idle marks the GPU stopped (raster_timeouts = 3), and the rest of that section is skipped;
// - gpu_ready(name), at a graphics section's start, starts a stopped GPU again (gpu_fresh: PGRAPH reset, pbkit
//   stopped and started), so one stop costs only its own section.
// A graphics section is:
//     if (!section_begin(name)) return;
//     if (!gpu_ready(name)) { section_end(name); return; }
//     gpu_mask(); ... draw, raster_idle(), read back ... gpu_unmask();
//     section_end(name);
#define GPU_LOGGED 40 // errors written in full
static unsigned gpu_errors_seen, gpu_mask_depth, gpu_fresh_count, gpu_generation;
static int gpu_fresh_off; // 1: a fresh start stopped an earlier run, or failed in this one
static uint32_t gpu_intr_en_saved;

static void gpu_regs(const char *label) // the error and FIFO registers as they are
{
    data("%s: pgraph status %08X intr %08X nsource %08X addr %08X data %08X fifo %X; pfifo intr %08X caches %X "
         "cache1 put %03X get %03X status %02X pull %X push %X dma push %08X put %08X get %08X state %08X runout %02X\r\n",
         label, (unsigned)VIDEOREG(NV_PGRAPH_STATUS), (unsigned)VIDEOREG(NV_PGRAPH_INTR), (unsigned)VIDEOREG(NV_PGRAPH_NSOURCE),
         (unsigned)VIDEOREG(NV_PGRAPH_TRAPPED_ADDR), (unsigned)VIDEOREG(NV_PGRAPH_TRAPPED_DATA_LOW), (unsigned)VIDEOREG(NV_PGRAPH_FIFO),
         (unsigned)VIDEOREG(NV_PFIFO_INTR_0), (unsigned)VIDEOREG(NV_PFIFO_CACHES), (unsigned)VIDEOREG(NV_PFIFO_CACHE1_PUT),
         (unsigned)VIDEOREG(NV_PFIFO_CACHE1_GET), (unsigned)VIDEOREG8(NV_PFIFO_CACHE1_STATUS), (unsigned)VIDEOREG(NV_PFIFO_CACHE1_PULL0),
         (unsigned)VIDEOREG(NV_PFIFO_CACHE1_PUSH0), (unsigned)VIDEOREG(NV_PFIFO_CACHE1_DMA_PUSH), (unsigned)VIDEOREG(NV_PFIFO_CACHE1_DMA_PUT),
         (unsigned)VIDEOREG(NV_PFIFO_CACHE1_DMA_GET), (unsigned)VIDEOREG(NV_PFIFO_CACHE1_DMA_STATE), (unsigned)VIDEOREG8(NV_PFIFO_RUNOUT_STATUS));
}
// An error noted and taken: v17's line, then (on a console) the registers pbkit's own report reads.
static void gpu_poll(void)
{
    if (VIDEOREG(NV_PFIFO_INTR_0)) { // pbkit's handler skips the method and goes on
        data("fifo interrupt %08X\r\n", (unsigned)VIDEOREG(NV_PFIFO_INTR_0));
        VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_HARDWARE;
        timed_sleep(5);
        VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_DISABLED;
        gpu_errors_seen++;
    }
    const uint32_t pending = VIDEOREG(NV_PGRAPH_INTR);
    if (!pending) return;
    gpu_errors_seen++;
    if (section_errors_logged++ < GPU_LOGGED) {
        data("gpu error %08X source %08X at %08X data %08X\r\n", (unsigned)pending, (unsigned)VIDEOREG(NV_PGRAPH_NSOURCE),
             (unsigned)VIDEOREG(NV_PGRAPH_TRAPPED_ADDR), (unsigned)VIDEOREG(NV_PGRAPH_TRAPPED_DATA_LOW));
#ifndef PROBE_EMULATOR // what an emulator may not model and stop at
        data("gpu error detail: data high %08X class %08X status %08X 400800 %08X parameters %08X %08X\r\n",
             (unsigned)VIDEOREG(NV_PGRAPH_TRAPPED_DATA_HIGH), (unsigned)VIDEOREG(NV_PGRAPH_CTX_SWITCH1),
             (unsigned)VIDEOREG(NV_PGRAPH_STATUS), (unsigned)VIDEOREG(0x00400800), (unsigned)VIDEOREG(NV_PGRAPH_PARAMETER_A),
             (unsigned)VIDEOREG(NV_PGRAPH_PARAMETER_B));
#endif
    }
    VIDEOREG(NV_PGRAPH_FIFO) = 0;
    VIDEOREG(NV_PGRAPH_INTR) = pending;
    VIDEOREG(NV_PGRAPH_FIFO) = 1;
}
static void gpu_mask(void) // gpu_poll takes PGRAPH's errors instead of pbkit's handler; nests
{
    if (gpu_mask_depth++) return;
    gpu_intr_en_saved = VIDEOREG(NV_PGRAPH_INTR_EN);
    VIDEOREG(NV_PGRAPH_INTR_EN) = 0;
    VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_DISABLED;
    timed_sleep(2); // a handler already on its way enables them again
    VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_DISABLED;
}
static void gpu_unmask(void)
{
    if (!gpu_mask_depth || --gpu_mask_depth) return;
    gpu_poll();
    VIDEOREG(NV_PGRAPH_INTR_EN) = gpu_intr_en_saved;
    VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_HARDWARE;
}
static void gpu_stopped_now(void) // a wait for idle that did not end in 3 s
{
    if (gpu_mask_depth) gpu_poll();
    data("gpu stopped: status %08X\r\n", (unsigned)VIDEOREG(NV_PGRAPH_STATUS));
    gpu_regs("gpu stopped");
    raster_timeouts = 3;
}
// v19: what pix.h's px_close sets back after each of its sections and gpu_base leaves alone (window clips 1-7, color
// keys, the final combiner's constants, 09FCh, 1E74h, the report DMA object). In v17 every section from px_r5 on ran
// after a px_close; in v19 px_r5 comes first (v17's earlier px sections are measured), and a fresh GPU starts from
// pbkit's state: so the graphics start and every fresh start set them too. (Found by px_r5's window clip case,
// which counted 1000 instead of v17's 500 with windows 1-7 left as pbkit had them.)
static void gpu_leftovers(void)
{
    if (raster_timeouts >= 3) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, 0x09fc, 1);
    p = pb_push1(p, NV097_SET_CONTEXT_DMA_REPORT, 8);
    p = pb_push1(p, 0x1e74, 0);
    p = pb_push1(p, 0x1e20, 0);
    p = pb_push1(p, 0x1e24, 0);
    for (int k = 0; k < 4; k++) p = pb_push1(p, 0x0ae0 + (uint32_t)k * 4, 0);
    pb_end(p);
    p = pb_begin();
    for (int k = 1; k < 8; k++) { p = pb_push1(p, 0x02c0 + (uint32_t)k * 4, 0); p = pb_push1(p, 0x02e0 + (uint32_t)k * 4, 0); }
    pb_end(p);
}
// Polls until the register's bits under mask equal want, or the time is up; 1 if they did.
static int gpu_until(uint32_t offset, uint32_t mask, uint32_t want, DWORD ms)
{
    const DWORD start = GetTickCount();
    while ((VIDEOREG(offset) & mask) != want)
        if (GetTickCount() - start > ms) return 0;
    return 1;
}
// The FIFO held: the cache's puller and pusher, the DMA pusher and PGRAPH's FIFO access off.
static void gpu_fifo_hold(void)
{
    VIDEOREG(NV_PFIFO_CACHES) = 0;
    VIDEOREG(NV_PFIFO_CACHE1_DMA_PUSH) = 0; // the pusher fetches no more
    VIDEOREG(NV_PFIFO_CACHE1_PULL0) = 0;    // the puller sends no more
    VIDEOREG(NV_PFIFO_CACHE1_PUSH0) = 0;
    VIDEOREG(NV_PGRAPH_FIFO) = 0;
}
// PGRAPH reset through PMC_ENABLE, as pb_init does: its bit off, then on, and PGRAPH's pending interrupts cleared.
static void gpu_pgraph_reset(void)
{
    VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) & NV_PMC_ENABLE_PGRAPH_DISABLED;
    VIDEOREG(NV_PMC_ENABLE) = VIDEOREG(NV_PMC_ENABLE) | NV_PMC_ENABLE_PGRAPH_ENABLED;
    VIDEOREG(NV_PGRAPH_INTR) = 0xffffffffu;
}
// The GPU started again from nothing: FIFO puller and pusher held, CACHE1 and RUNOUT emptied, PGRAPH reset through
// PMC_ENABLE (as pb_init does), then pbkit stopped and started. Every wait is bounded: pb_kill's own waits would not
// end on a GPU still busy, so it is called only once PGRAPH reads idle. The state file gets "start gpu_fresh_N"
// first, so a run that a fresh start stops leaves it off the next time (the rest of the graphics are skipped then).
static int gpu_fresh(void)
{
    static int checked;
    if (!checked) {
        checked = 1;
        for (int k = 0; k < hung_count; k++)
            if (!strncmp(hung[k], "gpu_fresh", 9)) gpu_fresh_off = 1;
        if (gpu_fresh_off) out("gpu fresh start: off, it stopped an earlier run");
    }
    if (gpu_fresh_off) return 0;
    char name[24];
    snprintf(name, sizeof name, "gpu_fresh_%u", ++gpu_fresh_count);
    gpu_regs("fresh, before");
    state_add("start", name);
    gpu_fifo_hold();
    int pusher_idle = 0;
    for (int k = 0; k < 4 && !pusher_idle; k++) {
        VIDEOREG(NV_PFIFO_CACHE1_GET) = VIDEOREG(NV_PFIFO_CACHE1_PUT);
        VIDEOREG(NV_PFIFO_RUNOUT_GET) = VIDEOREG(NV_PFIFO_RUNOUT_PUT);
        pusher_idle = gpu_until(NV_PFIFO_CACHE1_DMA_PUSH, NV_PFIFO_CACHE1_DMA_PUSH_STATE_BUSY, 0, 20);
    }
    VIDEOREG(NV_PFIFO_CACHE1_GET) = VIDEOREG(NV_PFIFO_CACHE1_PUT);
    VIDEOREG(NV_PFIFO_RUNOUT_GET) = VIDEOREG(NV_PFIFO_RUNOUT_PUT);
    gpu_pgraph_reset();
    VIDEOREG(NV_PFIFO_INTR_0) = 0xffffffffu;
    const int idle = gpu_until(NV_PGRAPH_STATUS, 0xffffffffu, 0, 100);
    gpu_regs("fresh, reset");
    const int empty = (VIDEOREG8(NV_PFIFO_CACHE1_STATUS) & NV_PFIFO_CACHE1_STATUS_LOW_MARK_EMPTY) &&
                      (VIDEOREG8(NV_PFIFO_RUNOUT_STATUS) & NV_PFIFO_RUNOUT_STATUS_LOW_MARK_EMPTY);
    if (!idle || !pusher_idle || !empty || VIDEOREG(NV_PGRAPH_INTR)) {
        data("fresh start given up: pgraph idle %d pusher idle %d fifo empty %d\r\n", idle, pusher_idle, empty);
        state_add("done", name);
        gpu_fresh_off = 1;
        return 0;
    }
    // pb_init adds 4 to CRTC register 52h each time it runs (nxdk pbkit.c); the value the first one left is kept.
    VIDEOREG8(NV_PRMCIO_CRX__COLOR) = 0x52;
    const uint8_t cr52 = VIDEOREG8(NV_PRMCIO_CR__COLOR);
    pb_kill();
    const int failed = pb_init();
    VIDEOREG8(NV_PRMCIO_CRX__COLOR) = 0x52;
    VIDEOREG8(NV_PRMCIO_CR__COLOR) = cr52;
    if (failed) {
        data("fresh start: pb_init %d\r\n", failed);
        state_add("done", name);
        gpu_fresh_off = 1;
        return 0;
    }
    pb_show_debug_screen();
    if (gpu_mask_depth) { // pb_init enabled the interrupts again
        gpu_intr_en_saved = VIDEOREG(NV_PGRAPH_INTR_EN);
        VIDEOREG(NV_PGRAPH_INTR_EN) = 0;
        VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_DISABLED;
        timed_sleep(2);
        VIDEOREG(NV_PMC_INTR_EN_0) = NV_PMC_INTR_EN_0_INTA_DISABLED;
    }
    raster_timeouts = 0;
    gpu_generation++; // objects the probe made in pbkit's instance memory are gone
    gpu_leftovers();
    state_add("done", name);
    data("fresh start %u done\r\n", gpu_fresh_count);
    return 1;
}
// At a graphics section's start (after section_begin): 1 if the GPU runs, starting it again if it had stopped.
static int gpu_ready(const char *name)
{
#ifdef PROBE_TEST_FRESH // a test of the recovery: every graphics section gets a fresh GPU
    if (raster_timeouts < 3) raster_timeouts = 3;
#endif
    if (raster_timeouts < 3) return 1;
    if (gpu_fresh()) return 1;
    data("GPU STOPPED earlier, not started again\r\n");
    out("%s: skipped, the GPU stopped", name);
    return 0;
}

