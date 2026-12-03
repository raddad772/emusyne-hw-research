// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// GPU front-end behaviors of the NV2A, one section each: what PFIFO's DMA shadow registers hold, when GET_REPORT
// resolves its DMA object, render targets that overlap in memory read back as a texture; and IN from port E9h (no
// GPU). main.c runs mk_tests() (mk_pfifo_shadow, mk_report_dma, mk_overlap, with the GPU's interrupts masked) after
// sy_dma_get, and mk_e9() after sy_tests(). The GPU sections take PGRAPH errors themselves (pbkit would halt the
// machine): "errors N" at a section's end counts them, a "gpu error ..." line (harness/gpu.h) shows one, and
// "GPU STOPPED" means the GPU was not idle within 3 s (the rest of the section is skipped).
//
// Each section's lines are in probe-data.txt between "#### NAME" and "#### end NAME". Numbers are hex unless said;
// word lists (data_words) are "label n" then n words, 8 a line. Clocks are TSC ticks (733 MHz).
//
// mk_pfifo_shadow: what CACHE1's DMA_RSVD_SHADOW (PFIFO+12A8h) and DMA_DATA_SHADOW (+12ACh) hold. A register set is
//   "LABEL 10" then DMA_PUT, DMA_GET, DMA_STATE, DMA_DCOUNT, DMA_GET_JMP_SHADOW, RSVD_SHADOW, DATA_SHADOW, CACHE1 PUT,
//   CACHE1 GET and PGRAPH's status, read once the pusher is idle: "idle" first, then after each push, which is shown
//   first with its address and words: "scalar at ..." (one SET_COLOR_CLEAR_VALUE) and "after scalar", "burst at ..."
//   (SET_TRANSFORM_CONSTANT_LOAD 150, then 8 words of SET_TRANSFORM_CONSTANT) and "after burst", "same method at ..."
//   (a non-incrementing header, 4 words) and "after same". "held: ..." is a long draw, then a header and 512 words
//   D0000000+k that the pusher fetches while PGRAPH draws (the header's address, word 0's, PUT, looks and clocks);
//   "held changes N" then one line per change of DMA_GET, RSVD, DATA, CACHE1 GET or the status, 64 at most: "clocks
//   DMA_GET RSVD DATA C1_PUT<<16|C1_GET STATUS", clocks from the kick; "after held" at rest.
// mk_report_dma: whether GET_REPORT translates its DMA object (SET_CONTEXT_DMA_REPORT) when PGRAPH takes the method
//   or when the report is written. The section's own DMA object (handle 24, limit FFFh) has its frame at page A or
//   page B (A + 4096), and the CPU rewrites the frame in PRAMIN. A report is 4 words (PTIMER low and high, the count,
//   0); FFFFFFFF is unwritten. First line: "A addr B addr descriptor at PRAMIN offset: its 4 words". Each case starts
//   with the frame at A and one warm-up report written to A's slot 1; then 0 control: draw, report, idle by CACHE1's
//   GET and PGRAPH's status, rewrite to B; 1 control+wait: the same, idle by WAIT_FOR_IDLE; 2 pending: rewrite once
//   CACHE1 has handed the report to PGRAPH, the draw still running; 3 unfetched: rewrite while the report waits behind
//   8188 NOPs the pusher has not fetched; 4 idle: rewrite, then the report; 5 rebound: rewrite, SET_CONTEXT_DMA_REPORT
//   again, then the report. Per case "case N NAME: warm W pushed P looked Q[ (timed out)] rewrote R seen A a B b
//   idle I"
//   (clocks from the case's start; a and b when each page was first seen written, 0 never; W the warm-up was seen),
//   "  looked: status S get G put T cache C1_PUT<<16|C1_GET report at ADDR; after the rewrite A x B y status S2" (read
//   at Q; x and y whether a page held a report just after the rewrite), then "A 16" and "B 16": each page's first 16
//   words (slot 0 this case's report, slot 1 the warm-up's).
// mk_overlap: render targets that overlap in memory, read back as a texture. A case uses a 16 KB region the CPU fills
//   with 11000000h + word index. T1, a 32x32 A8R8G8B8 target (pitch 128) at its start, gets 4x4 blocks of 8x8; T2
//   overlaps it (case 0: A8R8G8B8 16x16, pitch 64, at row 8, byte 64, so its rows land on alternate halves of T1's
//   rows; case 1: R5G6B5 32x8, pitch 128, at row 12, byte 64). The region is then drawn 1:1, nearest, as a linear
//   A8R8G8B8 32x32 texture at (0,0) and as a linear R5G6B5 64x32 one at (0,40) (case 1 the other order), read by the
//   CPU, and drawn as A8R8G8B8 again at (100,0). "case N: T1 ...; T2 ...; past T1 changed n; texture differs from
//   memory d, after the CPU read e" (n words past T1's 4 KB that changed; d and e 32-bit texels unlike memory), then
//   "memory 1024" (T1's 4 KB as the CPU reads it), "texture A8R8G8B8 32x32 1024" and "texture R5G6B5 64x32 2048" (the
//   drawn pixels, row-major), and only when e > 0 "texture A8R8G8B8 again 1024".
// mk_e9: IN from port E9h (the PC debug-console port), reads only. "before:" and "after:": PIC masks 21h and A1h, PM1
//   status (PM+0) and GPE0 status (PM+20h), and in the console build the LPC bridge's command/status (0:1.0 offset 4;
//   bit 29 = master abort received). "reference pic mask 0021 byte: 4 values clocks 4 times" reads a decoded port for
//   scale. Then "port 00E9 byte|word: ..." and the same for "unused 00EB" (E9h's 16-port block, decoded by nothing)
//   and "unused 5000" (no BAR or bridge window): four values and the clocks (decimal) of each IN, interrupts off. The
//   PROBE_EMULATOR build writes "E9h EBh 5000h: skipped ..." instead of these three ports.

// ---------------------------------------------------------------- shared
#define MK_PFIFO(offset) VIDEOREG(0x2000u + (offset))
#define MK_NEAREST 0x01012000u
#define MK_SMOOTH 0x02022000u
#define MK_UNDRAWN 0x5a5a5a5au // the clear color: a pixel nothing drew
static int mk_waits;
static unsigned mk_errors_seen;
static int mk_bad(void) { return raster_timeouts != mk_waits || raster_timeouts >= 3; }
static inline uint32_t mk_t(void)
{
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    (void)hi;
    return lo;
}

// pbkit stops the machine on a PGRAPH error. The GPU sections here mask the GPU's interrupts and
// note an error themselves while they wait, and let the engine go on, through the shared trap in harness/gpu.h.
static void mk_errors(void) { const unsigned before = gpu_errors_seen; gpu_poll(); mk_errors_seen += gpu_errors_seen - before; }
static void mk_mask(void) { gpu_mask(); }
static void mk_unmask(void) { gpu_unmask(); }
// WAIT_FOR_IDLE and wait, errors taken; 3 s without idle: the GPU has stopped, the rest is skipped.
static void mk_idle(void)
{
    if (mk_bad()) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_WAIT_FOR_IDLE, 0);
    pb_end(p);
    const DWORD start = GetTickCount();
    while (pb_busy()) {
        mk_errors();
        if (GetTickCount() - start > 3000) {
            gpu_stopped_now();
            return;
        }
    }
    mk_errors();
}
// The same without a push: what the pusher fetched last stays the last.
static int mk_settle(void)
{
    if (mk_bad()) return 0;
    const DWORD start = GetTickCount();
    while (pb_busy()) {
        mk_errors();
        if (GetTickCount() - start > 3000) {
            gpu_stopped_now();
            return 0;
        }
    }
    return 1;
}
static void mk_put1(uint32_t method, uint32_t value)
{
    if (mk_bad()) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, method, value);
    pb_end(p);
}
static uint32_t mk_header(uint32_t method, uint32_t count, int same) // a method header, subchannel 0
{
    return (same ? 0x40000000u : 0u) | count << 18 | (uint32_t)SUBCH_3D << 13 | method;
}
static uint32_t mk_phys(const uint32_t *p) { return (uint32_t)p & 0x03ffffffu; }

// Vertices in raster_vertices (raster.h's arrays): position in pixels, a color, texture 0 (s, t, q).
static void mk_vertex(double x, double y, uint32_t argb, double s, double t, double q)
{
    if (raster_vertex_count >= VERTEX_MAX) return;
    vertex_t *v = &raster_vertices[raster_vertex_count++];
    v->pos[0] = (float)x; v->pos[1] = (float)y; v->pos[2] = 100.0f; v->pos[3] = 1.0f;
    v->color[0] = (float)(argb >> 16 & 255) / 255.0f;
    v->color[1] = (float)(argb >> 8 & 255) / 255.0f;
    v->color[2] = (float)(argb & 255) / 255.0f;
    v->color[3] = (float)(argb >> 24) / 255.0f;
    v->tex[0] = (float)s; v->tex[1] = (float)t; v->tex[2] = 0.0f; v->tex[3] = (float)q;
}
static void mk_rect(double x0, double y0, double x1, double y1, uint32_t argb, double s0, double t0, double s1, double t1, double q)
{
    mk_vertex(x0, y0, argb, s0, t0, q);
    mk_vertex(x1, y0, argb, s1, t0, q);
    mk_vertex(x1, y1, argb, s1, t1, q);
    mk_vertex(x0, y1, argb, s0, t1, q);
}
// The vertices pushed as one primitive (quads, or raster.h's triangles), not waited for.
static void mk_push(uint32_t primitive)
{
    if (!raster_vertex_count || mk_bad()) return;
    const int chunk = primitive == NV097_SET_BEGIN_END_OP_QUADS ? 252 : 255;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, primitive);
    for (int at = 0; at < raster_vertex_count; at += chunk) {
        const int n = raster_vertex_count - at < chunk ? raster_vertex_count - at : chunk;
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (uint32_t)(n - 1) << 24 | (uint32_t)at);
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
}
static void mk_draw_quads(void)
{
    mk_push(NV097_SET_BEGIN_END_OP_QUADS);
    mk_idle();
    if (!mk_bad()) pb_reset();
    raster_vertex_count = 0;
}
// A draw that keeps the GPU's back end busy for a while: 64 full-screen rectangles added to the target.
static void mk_long_draw(void)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_SFACTOR, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_DFACTOR, 1);
    pb_end(p);
    raster_begin();
    for (int k = 0; k < 64; k++) raster_quad(0, 0, SURFACE_W, SURFACE_H, 1000, 1000, 0, 1, 1, 0, 0, 0, 0, 0.125f);
    mk_push(NV097_SET_BEGIN_END_OP_TRIANGLES);
}
static void mk_clear(uint32_t argb)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0xffffff00, argb, 0xf3);
    pb_end(p);
}
// Texture 0 through stage program PROJECT2D to the final combiner (color and alpha).
static void mk_texture(uint32_t offset, uint32_t format, uint32_t address, uint32_t filter, uint32_t pitch, uint32_t rect)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_TEXTURE_OFFSET, offset, format);
    p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS, address);
    p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, 0x4003ffc0);
    p = pb_push1(p, NV097_SET_TEXTURE_CONTROL1, pitch << 16);
    p = pb_push1(p, NV097_SET_TEXTURE_FILTER, filter);
    p = pb_push1(p, NV097_SET_TEXTURE_IMAGE_RECT, rect);
    p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 1);
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x00000008, 0x00001800);
    pb_end(p);
}
static uint32_t mk_px(int x, int y) { return ((volatile uint32_t *)raster_color)[y * SURFACE_W + x]; }

static int mk_begin(const char *name)
{
    if (!section_begin(name)) return 0;
    if (!gpu_ready(name)) { section_end(name); return 0; }
    mk_waits = raster_timeouts;
    mk_errors_seen = 0;
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_vertex_count = 0;
    return 1;
}
// Back to what other sections expect, where gpu_base does not see to it: stage 0's address, filter, border color.
static void mk_end(const char *name)
{
    if (!mk_bad()) {
        mk_idle();
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, 0x0003ffc0);
        p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS, 0x00030303);
        p = pb_push1(p, NV097_SET_TEXTURE_FILTER, MK_SMOOTH);
        p = pb_push1(p, NV097_SET_TEXTURE_BORDER_COLOR, 0);
        p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 0);
        p = pb_push1(p, NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 0);
        pb_end(p);
        raster_setup(0);
        raster_texturing(TEXTURE_NONE, 0);
    }
    if (mk_bad()) { data("GPU STOPPED\r\n"); out("%s: the GPU stopped", name); }
    if (mk_errors_seen) data("errors %u\r\n", mk_errors_seen);
    section_end(name);
}

// ---------------------------------------------------------------- mk_pfifo_shadow: CACHE1's DMA shadows
// DMA_PUT DMA_GET DMA_STATE DMA_DCOUNT DMA_GET_JMP_SHADOW DMA_RSVD_SHADOW DMA_DATA_SHADOW, CACHE1 PUT and GET;
// then PGRAPH's status.
static const uint16_t mk_pf_list[9] = {0x1240, 0x1244, 0x1228, 0x12a0, 0x12a4, 0x12a8, 0x12ac, 0x1210, 0x1270};
static void mk_pf_look(uint32_t *w)
{
    for (int k = 0; k < 9; k++) w[k] = MK_PFIFO(mk_pf_list[k]);
    w[9] = VIDEOREG(NV_PGRAPH_STATUS);
}
static void mk_pf_line(const char *label)
{
    uint32_t w[10];
    mk_pf_look(w);
    data_words(label, w, 10);
}
static void mk_pfifo_shadow(void)
{
    if (!mk_begin("mk_pfifo_shadow")) return;
    data("words: DMA_PUT DMA_GET DMA_STATE DCOUNT JMP_SHADOW RSVD_SHADOW DATA_SHADOW C1_PUT / C1_GET PGRAPH_STATUS\r\n");
    mk_settle();
    mk_pf_line("idle");
    // One method, one parameter: SET_COLOR_CLEAR_VALUE.
    uint32_t *p = pb_begin(), *first = p;
    *p++ = mk_header(NV097_SET_COLOR_CLEAR_VALUE, 1, 0);
    *p++ = 0x5afe0001;
    pb_end(p);
    mk_settle();
    data("scalar at %08X: %08X %08X\r\n", (unsigned)mk_phys(first), (unsigned)first[0], (unsigned)first[1]);
    mk_pf_line("after scalar");
    uint32_t scalar[10];
    mk_pf_look(scalar);
    // A burst: SET_TRANSFORM_CONSTANT_LOAD 150, then 8 words of SET_TRANSFORM_CONSTANT (c150, c151).
    p = first = pb_begin();
    *p++ = mk_header(NV097_SET_TRANSFORM_CONSTANT_LOAD, 1, 0);
    *p++ = 150;
    *p++ = mk_header(NV097_SET_TRANSFORM_CONSTANT, 8, 0);
    for (uint32_t k = 1; k <= 8; k++) *p++ = 0xb0050000u + k;
    pb_end(p);
    mk_settle();
    data("burst at %08X: %08X %08X %08X then B0050001-B0050008\r\n", (unsigned)mk_phys(first), (unsigned)first[0], (unsigned)first[1],
         (unsigned)first[2]);
    mk_pf_line("after burst");
    // The same method four times (a non-incrementing header).
    p = first = pb_begin();
    *p++ = mk_header(NV097_SET_COLOR_CLEAR_VALUE, 4, 1);
    for (uint32_t k = 1; k <= 4; k++) *p++ = 0x7e550000u + k;
    pb_end(p);
    mk_settle();
    data("same method at %08X: %08X then 7E550001-7E550004\r\n", (unsigned)mk_phys(first), (unsigned)first[0]);
    mk_pf_line("after same");
    // Held: a long draw, then 512 words of SET_COLOR_CLEAR_VALUE (D0000000 + k), which the pusher fetches as far as
    // CACHE1 lets it while PGRAPH draws. Each change of DMA_GET, the shadows, CACHE1 GET or PGRAPH's status (64 at
    // most).
    pb_reset();
    mk_long_draw();
    p = first = pb_begin();
    *p++ = mk_header(NV097_SET_COLOR_CLEAR_VALUE, 512, 1);
    for (uint32_t k = 0; k < 512; k++) *p++ = 0xd0000000u + k;
    const uint32_t start = mk_t();
    pb_end(p);
    static uint32_t changes[64][6];
    unsigned logged = 0, looks = 0;
    uint32_t w[10], last[10];
    memset(last, 0xff, sizeof last);
    const DWORD tick = GetTickCount();
    for (;;) {
        mk_pf_look(w);
        const uint32_t now = mk_t() - start;
        looks++;
        if ((w[1] != last[1] || w[5] != last[5] || w[6] != last[6] || w[8] != last[8] || w[9] != last[9]) && logged < 64) {
            changes[logged][0] = now; changes[logged][1] = w[1]; changes[logged][2] = w[5]; changes[logged][3] = w[6];
            changes[logged][4] = w[7] << 16 | (w[8] & 0xffff); changes[logged][5] = w[9];
            logged++;
        }
        memcpy(last, w, sizeof last);
        if (w[1] == mk_phys(p) && !w[9]) break;
        if (GetTickCount() - tick > 2000) break;
    }
    const uint32_t ended = mk_t() - start;
    data("held: header at %08X = %08X, data D0000000+k at %08X + 4k, end %08X; %u looks over %X clocks\r\n", (unsigned)mk_phys(first),
         (unsigned)first[0], (unsigned)mk_phys(first + 1), (unsigned)mk_phys(p), looks, (unsigned)ended);
    data("held changes %u: clocks DMA_GET RSVD DATA C1_PUT:C1_GET STATUS\r\n", logged);
    for (unsigned k = 0; k < logged; k++)
        data("%X %08X %08X %08X %08X %08X\r\n", (unsigned)changes[k][0], (unsigned)changes[k][1], (unsigned)changes[k][2],
             (unsigned)changes[k][3], (unsigned)changes[k][4], (unsigned)changes[k][5]);
    mk_settle();
    mk_pf_line("after held");
    out("pfifo shadows after one: RSVD %08X DATA %08X", (unsigned)scalar[5], (unsigned)scalar[6]);
    mk_end("mk_pfifo_shadow");
}

// ---------------------------------------------------------------- mk_report_dma: GET_REPORT's destination
// This section's own DMA object (handle 24) for the reports, its frame at page A or page B (A + 4096). The CPU
// rewrites its frame through PRAMIN, as a title would rewrite a descriptor.
#define MK_REPORT_HANDLE 24
static struct s_CtxDma mk_report_object;
static uint32_t *mk_report_page, mk_report_p;
static int mk_report_made;
static unsigned mk_report_generation;
static volatile uint32_t *mk_slot(int page, int n) { return (volatile uint32_t *)mk_report_page + page * 1024 + n * 4; }
static void mk_report_aim(int page)
{
    const uint32_t frame = (mk_report_p + (uint32_t)page * 4096u) | 3u, at = NV_PRAMIN + (mk_report_object.Inst << 4);
    VIDEOREG(at + 0x0c) = frame;
    VIDEOREG(at + 0x08) = frame;
    (void)VIDEOREG(at + 0x08); // read back: the write has landed
}
static void mk_report_arm(void)
{
    for (int page = 0; page < 2; page++)
        for (int k = 0; k < 16; k++) mk_report_page[page * 1024 + k] = 0xffffffffu;
    __asm__ __volatile__("sfence");
}
static int mk_report_seen(int page, int n)
{
    for (int k = 0; k < 4; k++)
        if (mk_slot(page, n)[k] != 0xffffffffu) return 1;
    return 0;
}
// 0 control: draw, report, idle (CACHE1's GET at PUT, PGRAPH's status 0; nothing pushed), rewrite; 1 the same, idle by
// WAIT_FOR_IDLE and pbkit's wait;
// 2 pending: rewrite once CACHE1 has handed the report to PGRAPH, the draw still going; 3 unfetched: rewrite while the
// report waits behind 8188 NOPs the pusher has not fetched; 4 idle: rewrite, then the report; 5 rebound: rewrite,
// SET_CONTEXT_DMA_REPORT again, then the report.
static const char *const mk_report_names[6] = {"control", "control+wait", "pending", "unfetched", "idle", "rebound"};
static int mk_report_case(int c)
{
    // Each case starts with the frame at A, bound, one report written into A (slot 1) and looked at.
    mk_report_aim(0);
    mk_report_arm();
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CONTEXT_DMA_REPORT, MK_REPORT_HANDLE);
    p = pb_push1(p, NV097_CLEAR_REPORT_VALUE, 1);
    p = pb_push1(p, NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 1);
    p = pb_push1(p, NV097_GET_REPORT, 1u << 24 | 16);
    pb_end(p);
    mk_idle();
    DWORD tick = GetTickCount();
    while (!mk_report_seen(0, 1) && GetTickCount() - tick < 500) {}
    const int warm = mk_report_seen(0, 1);
    mk_report_arm();
    pb_reset();
    if (mk_bad()) return 0;
    // q: when the pusher's state is looked at (idle, pulled or at once); r: when the rewrite to B has landed.
    uint32_t report_at = 0, pushed, q, r, status, get, put, cache, waited = 1;
    const uint32_t start = mk_t();
    if (c <= 3) {
        mk_long_draw();
        if (c == 3) {
            for (int n = 0; n < 4; n++) {
                p = pb_begin();
                *p++ = mk_header(NV097_NO_OPERATION, 2047, 1);
                for (int k = 0; k < 2047; k++) *p++ = 0;
                pb_end(p);
            }
        }
        p = pb_begin();
        report_at = mk_phys(p);
        p = pb_push1(p, NV097_GET_REPORT, 1u << 24);
        pb_end(p);
        pushed = mk_t() - start;
        if (c == 0) { // idle by CACHE1's GET and PGRAPH's status: no push, no look at USER's GET
            tick = GetTickCount();
            while (MK_PFIFO(0x1244) != MK_PFIFO(0x1240) || VIDEOREG(NV_PGRAPH_STATUS))
                if (GetTickCount() - tick > 3000) { waited = 0; break; }
        }
        if (c == 1) mk_idle();
        if (c == 2) {
            tick = GetTickCount();
            while (MK_PFIFO(0x1244) != MK_PFIFO(0x1240) || MK_PFIFO(0x1270) != MK_PFIFO(0x1210))
                if (GetTickCount() - tick > 500) { waited = 0; break; }
        }
        q = mk_t() - start;
        status = VIDEOREG(NV_PGRAPH_STATUS); get = MK_PFIFO(0x1244); put = MK_PFIFO(0x1240);
        cache = MK_PFIFO(0x1210) << 16 | (MK_PFIFO(0x1270) & 0xffff);
        mk_report_aim(1);
        r = mk_t() - start;
    } else {
        q = mk_t() - start;
        status = VIDEOREG(NV_PGRAPH_STATUS); get = MK_PFIFO(0x1244); put = MK_PFIFO(0x1240);
        cache = MK_PFIFO(0x1210) << 16 | (MK_PFIFO(0x1270) & 0xffff);
        mk_report_aim(1);
        r = mk_t() - start;
        p = pb_begin();
        if (c == 5) p = pb_push1(p, NV097_SET_CONTEXT_DMA_REPORT, MK_REPORT_HANDLE);
        report_at = mk_phys(p);
        p = pb_push1(p, NV097_GET_REPORT, 1u << 24);
        pb_end(p);
        pushed = mk_t() - start;
    }
    // Not looked at before the rewrite (an emulator may complete a report when the CPU looks): A and B just after it.
    const int a_after = mk_report_seen(0, 0), b_after = mk_report_seen(1, 0);
    const uint32_t status_after = VIDEOREG(NV_PGRAPH_STATUS);
    // Then until both are written, 20 ms after the first, or 1 s.
    uint32_t seen[2] = {0, 0};
    DWORD first = 0;
    tick = GetTickCount();
    while ((!seen[0] || !seen[1]) && GetTickCount() - tick < 1000 && (!first || GetTickCount() - first < 20))
        for (int page = 0; page < 2; page++)
            if (!seen[page] && mk_report_seen(page, 0)) {
                seen[page] = mk_t() - start;
                if (!first) first = GetTickCount();
            }
    mk_idle();
    const uint32_t idle = mk_t() - start;
    data("case %d %s: warm %d pushed %X looked %X%s rewrote %X seen A %X B %X idle %X\r\n", c, mk_report_names[c], warm, (unsigned)pushed,
         (unsigned)q, waited ? "" : " (timed out)", (unsigned)r, (unsigned)seen[0], (unsigned)seen[1], (unsigned)idle);
    data("  looked: status %08X get %08X put %08X cache %08X report at %08X; after the rewrite A %d B %d status %08X\r\n",
         (unsigned)status, (unsigned)get, (unsigned)put, (unsigned)cache, (unsigned)report_at, a_after, b_after, (unsigned)status_after);
    static uint32_t words[16];
    for (int page = 0; page < 2; page++) {
        for (int k = 0; k < 16; k++) words[k] = mk_report_page[page * 1024 + k];
        data_words(page ? "B" : "A", words, 16);
    }
    mk_report_aim(0);
    mk_put1(NV097_SET_CONTEXT_DMA_REPORT, MK_REPORT_HANDLE);
    mk_idle();
    pb_reset();
    return (seen[0] ? 1 : 0) | (seen[1] ? 2 : 0);
}
static void mk_report_dma(void)
{
    if (!mk_begin("mk_report_dma")) return;
    if (!mk_report_made || mk_report_generation != gpu_generation) { // made again after a fresh GPU start
        pb_create_dma_ctx(MK_REPORT_HANDLE, DMA_CLASS_3D, mk_report_p, 4095, &mk_report_object);
        pb_bind_channel(&mk_report_object);
        mk_report_made = 1;
        mk_report_generation = gpu_generation;
    }
    data("A %08X B %08X descriptor at PRAMIN %05X: %08X %08X %08X %08X\r\n", (unsigned)mk_report_p, (unsigned)mk_report_p + 4096,
         (unsigned)(mk_report_object.Inst << 4), (unsigned)VIDEOREG(NV_PRAMIN + (mk_report_object.Inst << 4)),
         (unsigned)VIDEOREG(NV_PRAMIN + (mk_report_object.Inst << 4) + 4), (unsigned)VIDEOREG(NV_PRAMIN + (mk_report_object.Inst << 4) + 8),
         (unsigned)VIDEOREG(NV_PRAMIN + (mk_report_object.Inst << 4) + 12));
    static const char where[4] = {'-', 'A', 'B', '2'};
    char got[7] = "------";
    for (int c = 0; c < 6 && !mk_bad(); c++) {
        got[c] = where[mk_report_case(c)];
        poll_pads();
    }
    out("report dest (ctl ctl+wait pend unf idle rebind): %s", got);
    mk_end("mk_report_dma");
}

// ---------------------------------------------------------------- mk_overlap: overlapping targets read as a texture
// A 16 KB region a case: T1, a 32x32 A8R8G8B8 target (pitch 128) at its start; T2 over part of it; then the
// region read as a linear A8R8G8B8 texture (32x32, pitch 128) and as a linear R5G6B5 one (64x32, pitch 128),
// 1:1 into the 640x480 target, and by the CPU.
static uint32_t *mk_region, mk_region_p;
static void mk_target(uint32_t offset, uint32_t format, uint32_t pitch, int w, int h)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, (uint32_t)w << 16, (uint32_t)h << 16);
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, format);
    p = pb_push1(p, NV097_SET_SURFACE_PITCH, pitch | (format == 0x113 ? 1280u : 2560u) << 16);
    p = pb_push2(p, NV097_SET_SURFACE_COLOR_OFFSET, offset, raster_zeta_p);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, 0);
    pb_end(p);
}
// 565 values each store rule gives the same way (round, cut, (x+4)>>3): r5 2 5 9 13, g6 7 19, b5 11.
static const uint8_t mk_r5[4] = {17, 42, 75, 107}, mk_g6[2] = {29, 77};
static unsigned mk_overlap_case(int c)
{
    const uint32_t region = (uint32_t)c * 16384u, at = mk_region_p + region;
    uint32_t *const memory = mk_region + region / 4;
    for (uint32_t k = 0; k < 4096; k++) memory[k] = 0x11000000u | k; // the region's 16 KB, T1 the first 4 KB
    __asm__ __volatile__("sfence");
    raster_texturing(TEXTURE_NONE, 0);
    mk_target(at, 0x128, 128, 32, 32);
    raster_vertex_count = 0;
    for (int by = 0; by < 4; by++)
        for (int bx = 0; bx < 4; bx++)
            mk_rect(bx * 8, by * 8, bx * 8 + 8, by * 8 + 8, 0xff0000a5u | (uint32_t)(0x20 + bx * 0x30) << 16 | (uint32_t)(0x20 + by * 0x30) << 8, 0, 0, 0, 0, 1);
    mk_draw_quads();
    uint32_t t2;
    if (c == 0) { // T2: A8R8G8B8 16x16, pitch 64, at row 8, column 16 of T1: its rows land on alternate halves of T1's rows 8-16
        t2 = at + 8 * 128 + 64;
        mk_target(t2, 0x128, 64, 16, 16);
        for (int by = 0; by < 2; by++)
            for (int bx = 0; bx < 2; bx++)
                mk_rect(bx * 8, by * 8, bx * 8 + 8, by * 8 + 8, 0x80c00000u | (uint32_t)(0x40 + bx * 0x80) << 8 | (uint32_t)(0x40 + by * 0x80), 0, 0, 0, 0, 1);
    } else { // T2: R5G6B5 32x8, pitch 128, at row 12, byte 64 of T1: two of its pixels in each of T1's 16-31 of rows 12-19
        t2 = at + 12 * 128 + 64;
        mk_target(t2, 0x113, 128, 32, 8);
        for (int bx = 0; bx < 4; bx++) mk_rect(bx * 8, 0, bx * 8 + 8, 8, 0xff00005bu | (uint32_t)mk_r5[bx] << 16 | (uint32_t)mk_g6[bx & 1] << 8, 0, 0, 0, 0, 1);
    }
    mk_draw_quads();
    // Read back as textures into the cleared 640x480 target: A8R8G8B8 at (0,0), R5G6B5 at (0,40); case 1 the other order.
    raster_setup(0);
    mk_clear(MK_UNDRAWN);
    for (int pass = 0; pass < 2; pass++) {
        const int as565 = (pass ^ c) & 1;
        if (as565) {
            mk_texture(at, 0x29u | 0x11u << 8 | 1u << 16, 0x00030303, MK_NEAREST, 128, 64u << 16 | 32);
            mk_rect(0, 40, 64, 72, 0xffffffffu, 0, 0, 64, 32, 1);
        } else {
            mk_texture(at, 0x29u | 0x12u << 8 | 1u << 16, 0x00030303, MK_NEAREST, 128, 32u << 16 | 32);
            mk_rect(0, 0, 32, 32, 0xffffffffu, 0, 0, 32, 32, 1);
        }
        mk_draw_quads();
    }
    // The CPU's view, then the 32-bit texture again after it.
    static uint32_t words[2048];
    for (int k = 0; k < 1024; k++) words[k] = memory[k];
    unsigned beyond = 0; // words past T1 that changed (T2 or anything else writing past 4 KB)
    for (uint32_t k = 1024; k < 4096; k++) beyond += memory[k] != (0x11000000u | k);
    mk_texture(at, 0x29u | 0x12u << 8 | 1u << 16, 0x00030303, MK_NEAREST, 128, 32u << 16 | 32);
    mk_rect(100, 0, 132, 32, 0xffffffffu, 0, 0, 32, 32, 1);
    mk_draw_quads();
    unsigned differ = 0, again = 0;
    for (int k = 0; k < 1024; k++) {
        differ += mk_px(k % 32, k / 32) != words[k];
        again += mk_px(100 + k % 32, k / 32) != words[k];
    }
    data("case %d: T1 %08X A8R8G8B8 pitch 128 32x32; T2 %08X %s; past T1 changed %u; texture differs from memory %u, after the CPU read %u\r\n",
         c, (unsigned)at, (unsigned)t2, c ? "R5G6B5 pitch 128 32x8" : "A8R8G8B8 pitch 64 16x16", beyond, differ, again);
    data_words("memory", words, 1024);
    for (int k = 0; k < 1024; k++) words[k] = mk_px(k % 32, k / 32);
    data_words("texture A8R8G8B8 32x32", words, 1024);
    for (int k = 0; k < 2048; k++) words[k] = mk_px(k % 64, 40 + k / 64);
    data_words("texture R5G6B5 64x32", words, 2048);
    if (again) {
        for (int k = 0; k < 1024; k++) words[k] = mk_px(100 + k % 32, k / 32);
        data_words("texture A8R8G8B8 again", words, 1024);
    }
    return differ;
}
static void mk_overlap(void)
{
    if (!mk_begin("mk_overlap")) return;
    const unsigned pitch = mk_overlap_case(0), rgb565 = mk_bad() ? 0 : mk_overlap_case(1);
    out("overlap: texture off memory: pitch case %u, 565 case %u", pitch, rgb565);
    mk_end("mk_overlap");
}

// ---------------------------------------------------------------- DXT textures with their border from their texels
// Tables only: no section of this suite draws them (mk_memory() still reserves their 48 KB).
// 256 blocks, block k (memory order) c0 = (31, k & 63, 16 | k >> 6), c1 = (0, k & 63, 16 | k >> 6): green and blue name
// the block, red the color index: 255 170 85 0 for indices 0 2 3 1. "col": index = the texel's column in its block,
// "row": its row; DXT5: color index the column, alpha the row (codes 0 2 4 6 of a0 255, a1 0: 255 219 146 73).
static uint8_t *mk_dxt, *mk_dxt_copy[6];
static uint32_t mk_dxt_p;
static const struct { const char *name; int copy, color, log2; } mk_dxt_textures[6] = {
    {"col8", 0, 0x0c, 3}, {"row8", 1, 0x0c, 3}, {"dxt5 8", 2, 0x0f, 3}, {"dxt5 8 color", 3, 0x0f, 3}, {"dxt5 4", 4, 0x0f, 2}, {"dxt5 16", 5, 0x0f, 4},
};
// texture, border from the texels (0) or BORDER_COLOR (1), filter (0 nearest), address mode (1 wrap, 3 clamp,
// 4 border), q.
static const uint8_t mk_dxt_runs[][5] = {
    {0, 0, 0, 4, 1}, {0, 0, 0, 4, 2}, {0, 0, 1, 4, 1}, {0, 0, 1, 4, 2}, {0, 0, 0, 3, 1}, {0, 0, 0, 3, 2}, {0, 0, 1, 3, 1}, {0, 0, 1, 3, 2},
    {0, 0, 0, 1, 1}, {0, 0, 0, 1, 2}, {0, 0, 1, 1, 1}, {0, 0, 1, 1, 2},
    {1, 0, 0, 4, 1}, {1, 0, 0, 3, 1},
    {2, 0, 0, 4, 1}, {2, 0, 0, 4, 2}, {2, 0, 1, 4, 1}, {2, 0, 1, 4, 2}, {2, 0, 0, 3, 1}, {2, 0, 0, 3, 2}, {2, 0, 1, 3, 1}, {2, 0, 1, 3, 2},
    {2, 0, 0, 1, 1}, {2, 0, 0, 1, 2}, {2, 0, 1, 1, 1}, {2, 0, 1, 1, 2},
    {3, 1, 0, 4, 1}, {3, 1, 1, 4, 1}, {3, 1, 0, 3, 1}, {3, 1, 1, 3, 1},
    {4, 0, 0, 4, 1}, {4, 0, 0, 4, 2}, {4, 0, 1, 4, 1}, {4, 0, 1, 4, 2},
    {5, 0, 0, 4, 1},
};
#define MK_DXT_RUNS (sizeof mk_dxt_runs / sizeof mk_dxt_runs[0])
#define MK_DXT_CELLS 82 // 41 along a row (u = -5.75 + k/2 texels, v 2.5), 41 down a column (v = -5.75 + k/2, u 2.5)

// ---------------------------------------------------------------- mk_e9: IN from port E9h (no GPU)
static inline uint32_t mk_irq_off(void)
{
    uint32_t flags;
    __asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
    return flags;
}
static inline void mk_irq_on(uint32_t flags) { __asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc"); }
static inline uint8_t mk_in8(uint16_t port) { uint8_t v; __asm__ __volatile__("inb %%dx, %%al" : "=a"(v) : "d"(port)); return v; }
static inline uint16_t mk_in16(uint16_t port) { uint16_t v; __asm__ __volatile__("inw %%dx, %%ax" : "=a"(v) : "d"(port)); return v; }
static uint32_t mk_pci(int device, int offset)
{
    ULONG value = 0xffffffff;
    HalReadWritePCISpace(0, device, offset, &value, 4, FALSE);
    return value;
}
// Four reads of a port, byte or word: each value and its time in TSC clocks, interrupts off for each.
static void mk_port(const char *label, uint16_t port, int word, uint32_t *first)
{
    uint32_t value[4], took[4];
    for (int k = 0; k < 4; k++) {
        const uint32_t flags = mk_irq_off(), t0 = mk_t();
        value[k] = word ? mk_in16(port) : mk_in8(port);
        took[k] = mk_t() - t0;
        mk_irq_on(flags);
    }
    data("%s %04X %s: %0*X %0*X %0*X %0*X clocks %u %u %u %u\r\n", label, (unsigned)port, word ? "word" : "byte", word ? 4 : 2, (unsigned)value[0],
         word ? 4 : 2, (unsigned)value[1], word ? 4 : 2, (unsigned)value[2], word ? 4 : 2, (unsigned)value[3], (unsigned)took[0], (unsigned)took[1],
         (unsigned)took[2], (unsigned)took[3]);
    if (first) *first = value[0];
}
static void mk_e9_state(const char *label, uint16_t pm)
{
    data("%s: pic masks %02X %02X pm1 status %04X gpe0 status %04X", label, mk_in8(0x21), mk_in8(0xa1), mk_in16(pm), mk_in16(pm + 0x20));
#ifndef PROBE_EMULATOR // what an emulator may not model and stop at
    data(" lpc bridge command/status %08X", (unsigned)mk_pci(1, 4));
#endif
    data("\r\n");
}
static void mk_e9(void)
{
    if (!section_begin("mk_e9")) return;
    // The PM block's base as system.h's sy_pm() finds it (a console reads LPC 10h as 0; the base is at 84h).
    uint16_t pm = (uint16_t)(mk_pci(1, 0x84) & 0xff00);
    if (!pm) pm = (uint16_t)(mk_pci(1, 0x10) & 0xff00);
    if (!pm) pm = 0x8000;
    mk_e9_state("before", pm);
    mk_port("reference pic mask", 0x21, 0, 0);
#ifdef PROBE_EMULATOR
    data("E9h EBh 5000h: skipped, an emulator build (an emulator may stop at a port it does not model)\r\n");
    out("port E9h: skipped in the emulator build");
#else
    // E9h, then EBh (same 16 ports, decoded by nothing; modchips use EEh and EFh) and 5000h (no BAR or bridge window
    // there).
    static const uint16_t ports[3] = {0xe9, 0xeb, 0x5000};
    uint32_t byte[3], word[3];
    for (int k = 0; k < 3; k++) {
        mk_port(k ? "unused" : "port", ports[k], 0, &byte[k]);
        mk_port(k ? "unused" : "port", ports[k], 1, &word[k]);
    }
    out("IN E9h %02X/%04X, EBh %02X/%04X, 5000h %02X/%04X", (unsigned)byte[0], (unsigned)word[0], (unsigned)byte[1], (unsigned)word[1],
        (unsigned)byte[2], (unsigned)word[2]);
#endif
    mk_port("reference pic mask", 0x21, 0, 0);
    mk_e9_state("after", pm);
    section_end("mk_e9");
}

// ---------------------------------------------------------------- entry points
static int mk_memory(void)
{
    if (!mk_report_page) mk_report_page = raster_alloc(8192, &mk_report_p);
    if (!mk_region) mk_region = raster_alloc(2 * 16384, &mk_region_p);
    if (!mk_dxt) mk_dxt = raster_alloc(6 * 8192, &mk_dxt_p);
    return mk_report_page && mk_region && mk_dxt;
}
static void mk_tests(void)
{
    if (!mk_memory()) { out("mk: no memory"); return; }
    live("mk: review questions");
    group();
    out("-- mk: GPU front end --");
    mk_mask();
    mk_pfifo_shadow();
    mk_report_dma();
    mk_overlap();
    mk_unmask();
}


