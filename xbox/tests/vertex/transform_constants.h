// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Transform constants and the fixed pipeline: what a switch to fixed function, a fixed-function draw or a
// fixed-function state method does to the 192 constant rows c0-c191 that vertex programs read. A program that reads a
// row its own uploads left alone (a floor for N.L, say) sees whatever fixed-function work wrote there in between.
// Uses tests/textures/textures.h's drawing (tx_*), so it is included after it; xf_tests() runs after every other
// graphics section.
//
// xf_context's lines are in probe-data.txt between "#### xf_context" and "#### end xf_context". Every row is first
// filled with its own words (5Arrk05h: row rr in hex, word k), one thing is done, and all 192 rows are read back
// through RDI (select 17h). Each case is "LABEL n" then n words, 8 a line (data_words): five words for each row that
// changed (the row number, then its words x y z w), so n is 5 x the rows changed; "LABEL 0" = nothing changed. The cases:
//   fill                              the fill alone, read straight back
//   switch                            execution mode fixed (4), then program (6), no draw
//   ff unlit, ff lit                  one fixed-function quad, lighting off / on (tx_fixed_setup's light 0)
//   ff lit, then program mode         the same rows after the switch back to program mode
//   method NAME (MMMM) mode 4|6       one fixed-function state method group alone (MMMM its first method), in fixed
//                                     or program mode; word k of group G is the float 1 + (G * 64 + k) / 8192
//                                     (3F80xxxxh), so a changed row names its method and word
//   program view: ...                 a fill and a lit fixed-function quad, read through RDI, again after vp_setup
//                                     (which writes rows 188 and 189 itself), then "program view: rows a program
//                                     reads changed" the same layout, every row read by a vertex program (c[a0.x])
// The screen lines list the changed rows of each case ("  N rows: cA cB ..."), and for the program's view the rows
// 92-100 that changed with their words.
//
// Every method and value is one Direct3D sets (state words, matrices, colors), and the only draws are one small quad
// each.
//
// What a PGRAPH reset keeps. Xbox Direct3D resets PGRAPH when it sets the device up again (PMC_ENABLE's PGRAPH bit off,
// then on, then PFIFO and PGRAPH set up), and a title's own constant cache may then assume every constant is 0 and send
// only those that are not; whether the old constants are still there decides what its vertex programs read.
//   xf_reset  the constant rows, every row c0-c191 filled with its own words (5Arrk05h, as xf_context) and read through
//             RDI, selects 17h and CCh: "LABEL, RDI SS 768" then the 768 words, row by row (x y z w). LABEL is
//               control         the fill alone, read back
//               reset only      the FIFO held, PMC_ENABLE's PGRAPH bit off and on, as Direct3D does; read before
//                               anything else is sent
//               reset and init  the probe's fresh start (the same reset, then pbkit set up again; harness/gpu.h)
//             The screen lines count the rows that kept the fill, read 0, or read something else, and show c96. Then
//             the vertex program memory: a program at slot 100 (c[v11.x] through the encoder, one cell a row) run
//             before ("program at slot 100, before 192") and after a reset and init that sends the constants and the
//             encoder again but not the program ("program, after reset+init, not resent 192"): the 192 x values read.
//             Between them are the fresh starts' own lines ("fresh, before:", "fresh, reset:", "fresh start N done").
//   pg_regs   PGRAPH's registers, 400000h-401FFCh (RDI_DATA, 400754h, left out and written as 0: reading it moves RDI's
//             index), read with the probe's state set ("registers with the probe's state 2048", every word), after a
//             reset only, and with the state set again then after a reset and init ("registers after a reset only
//             (address, before, after) n" and "... a reset and init ...": a triple for each register that changed).
//             The screen lines ("registers, reset only: ...", "registers, reset and init: ...") count the registers
//             kept, now 0, or changed otherwise, and list the first changed.
// pg_regs only reads, but on a development kit a run stopped inside it, so it writes its steps to probe-state.txt
// (harness/data.h): "step pg_vp_setup", "step pg_raster_idle", "step pg_reset", the same "... again" after the fresh
// start, and "step pg_read SET OFFSET" before each block of 64 reads (SET: state, reset_only, state_again,
// reset_init). A finished block's words are saved to probe-data.txt at once, as "pg_read SET OFFSET 64" lines that
// the section's own lines replace at its end. A run after one it stopped leaves out each step that stopped one
// ("skipped after a stop: vp_setup"), and a block that stopped one in any set is left out of all four, as a register
// that stops one read very likely stops every read ("skipped after a stop: SET 400C00-400CFC" in the set it stopped
// in, "skipped (stopped in SET): 400C00-400CFC" in the others): its words read 0 in the list and it is left out of the
// comparisons. An emulator build (PROBE_EMULATOR) reads none of them, as an emulator may stop at
// a register it does not model: its pg_regs says "console only".

// ---------------------------------------------------------------- xf_context
#define XF_ROWS 192
static uint32_t xf_fill_word(unsigned row, unsigned k) { return 0x5a000005u | row << 12 | k << 8; }
static void xf_fill(void)
{
    static uint32_t words[XF_ROWS * 4];
    for (unsigned r = 0; r < XF_ROWS; r++)
        for (unsigned k = 0; k < 4; k++) words[r * 4 + k] = xf_fill_word(r, k);
    upload_constants(0, words, XF_ROWS);
    raster_idle();
}
// The rows that differ from the fill, through RDI: data "label" = (row, w0, w1, w2, w3) per changed row.
static unsigned xf_diff(const char *label)
{
    raster_idle();
    static uint32_t changed[XF_ROWS * 5];
    unsigned n = 0, rows = 0;
    for (uint32_t r = 0; r < XF_ROWS; r++) {
        uint32_t w[4];
        int differs = 0;
        for (uint32_t k = 0; k < 4; k++) {
            w[k] = rdi_read(0x17, r * 16 + (3 - k) * 4); // a row's words come w, z, y, x (as the rdi section measures)
            if (w[k] != xf_fill_word(r, k)) differs = 1;
        }
        if (!differs) continue;
        changed[n++] = r;
        for (int k = 0; k < 4; k++) changed[n++] = w[k];
        rows++;
    }
    data_words(label, changed, n);
    char list[64];
    int at = 0;
    for (unsigned i = 0; i < n && at < 50; i += 5) at += snprintf(list + at, sizeof list - at, " c%u", (unsigned)changed[i]);
    list[at < 64 ? at : 63] = 0;
    out("%s", label);
    out("  %u rows:%s", rows, list);
    return rows;
}
static void xf_mode(uint32_t mode)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_EXECUTION_MODE, mode);
    pb_end(p);
    raster_idle();
}
static void xf_ff_quad(void)
{
    tx_clear();
    tx_normal(tx_cell(0, 0, 0, 0, 1), 0, 0, 1);
    tx_draw();
}
// The fixed-function state methods Direct3D sends, in groups: (method, words).
static const struct { uint16_t method, words; const char *name; } xf_groups[] = {
    {0x0440, 16, "projection"},     {0x0480, 16, "model view 0"},   {0x04c0, 16, "model view 1"},
    {0x0500, 16, "model view 2"},   {0x0540, 16, "model view 3"},   {0x0580, 16, "inverse model view 0"},
    {0x05c0, 16, "inverse model view 1"}, {0x0600, 16, "inverse model view 2"}, {0x0640, 16, "inverse model view 3"},
    {0x0680, 16, "composite"},      {0x06c0, 16, "texture matrix 0"}, {0x0700, 16, "texture matrix 1"},
    {0x0740, 16, "texture matrix 2"}, {0x0780, 16, "texture matrix 3"}, {0x0840, 16, "texgen planes 0"},
    {0x0880, 16, "texgen planes 1"}, {0x08c0, 16, "texgen planes 2"}, {0x0900, 16, "texgen planes 3"},
    {0x09c0, 3, "fog params"},      {0x09d0, 4, "fog plane"},       {0x09e0, 6, "specular params"},
    {0x0a10, 3, "scene ambient"},   {0x0a20, 4, "viewport offset"}, {0x0a30, 8, "point params"},
    {0x0a50, 4, "eye position"},    {0x0af0, 4, "viewport scale"},  {0x03a8, 3, "material emission"},
    {0x03b4, 1, "material alpha"},  {0x17ac, 1, "back material alpha"}, {0x17e0, 3, "eye direction"},
    {0x1e28, 6, "back specular params"},
    {0x0c00, 9, "back light 0"}, {0x0c40, 9, "back light 1"}, {0x0c80, 9, "back light 2"}, {0x0cc0, 9, "back light 3"},
    {0x0d00, 9, "back light 4"}, {0x0d40, 9, "back light 5"}, {0x0d80, 9, "back light 6"}, {0x0dc0, 9, "back light 7"},
    {0x1000, 29, "light 0"}, {0x1080, 29, "light 1"}, {0x1100, 29, "light 2"}, {0x1180, 29, "light 3"},
    {0x1200, 29, "light 4"}, {0x1280, 29, "light 5"}, {0x1300, 29, "light 6"}, {0x1380, 29, "light 7"},
};
static void xf_context(void)
{
    if (!tx_begin("xf_context")) return;
    // The fill, and its read back through RDI and through a program (the encoder's rows 188-189 aside).
    tx_fixed_setup();
    tx_show(5);
    xf_mode(2 | 1 << 2);
    xf_fill();
    xf_diff("fill");
    // A switch to fixed function and back, no draw.
    xf_fill();
    xf_mode(4);
    xf_mode(2 | 1 << 2);
    xf_diff("switch");
    // One fixed-function quad, lighting off, then on.
    xf_mode(4);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_LIGHTING_ENABLE, 0);
    pb_end(p);
    xf_fill();
    xf_ff_quad();
    xf_diff("ff unlit");
    p = pb_begin();
    p = pb_push1(p, NV097_SET_LIGHTING_ENABLE, 1);
    pb_end(p);
    xf_fill();
    xf_ff_quad();
    xf_diff("ff lit");
    xf_mode(2 | 1 << 2);
    xf_diff("ff lit, then program mode");
    poll_pads();
    // Each state method group alone, in fixed and in program mode.
    for (unsigned g = 0; g < sizeof xf_groups / sizeof xf_groups[0]; g++)
        for (int fixed = 1; fixed >= 0; fixed--) {
            xf_mode(fixed ? 4 : 2 | 1 << 2);
            xf_fill();
            p = pb_begin();
            pb_push(p++, xf_groups[g].method, xf_groups[g].words);
            for (unsigned k = 0; k < xf_groups[g].words; k++) {
                const float f = 1.0f + (float)(g * 64 + k) / 8192.0f;
                memcpy(p++, &f, 4);
            }
            pb_end(p);
            char label[64];
            snprintf(label, sizeof label, "method %s (%04X) mode %d", xf_groups[g].name, xf_groups[g].method, fixed ? 4 : 6);
            xf_diff(label);
        }
    poll_pads();
    // The program's view: fill, a lit fixed-function quad, then every row read by a vertex program.
    tx_fixed_setup();
    tx_show(5);
    xf_mode(2 | 1 << 2);
    xf_fill();
    xf_mode(4);
    xf_ff_quad();
    xf_diff("program view: ff lit (RDI)");
    vp_setup(); // the encoder's rows (188, 189) and the program mode
    xf_diff("program view: RDI just before the program reads");
    cells_begin();
    for (unsigned component = 0; component < 4; component++)
        for (unsigned r = 0; r < XF_ROWS; r++) cell_add(zero4, zero4, zero4, (float)r + 0.25f);
    cells_clear();
    static vprog_t q;
    for (unsigned component = 0; component < 4; component++) {
        q.n = 0;
        vs_arl(&q, src(MUX_V, 11, SWZ_X));
        vs_mov_indexed(&q, 0, 0);
        vs_encode(&q, component);
        upload_program(q.words, q.n);
        cells_draw(component * XF_ROWS, XF_ROWS);
    }
    static uint32_t changed[XF_ROWS * 5];
    unsigned n = 0, rows = 0;
    for (unsigned r = 0; r < XF_ROWS; r++) {
        uint32_t w[4];
        int differs = 0;
        for (unsigned k = 0; k < 4; k++) {
            w[k] = cell_value(k * XF_ROWS + r);
            if (w[k] != xf_fill_word(r, k)) differs = 1;
        }
        if (!differs) continue;
        changed[n++] = r;
        for (int k = 0; k < 4; k++) changed[n++] = w[k];
        rows++;
    }
    data_words("program view: rows a program reads changed", changed, n);
    out("program view: %u rows changed (188, 189: the encoder's own)", rows);
    for (unsigned i = 0; i < n; i += 5)
        if (changed[i] >= 92 && changed[i] <= 100)
            out("  c%u: %08X %08X %08X %08X", (unsigned)changed[i], (unsigned)changed[i + 1], (unsigned)changed[i + 2],
                (unsigned)changed[i + 3], (unsigned)changed[i + 4]);
    tx_end("xf_context");
}
// ---------------------------------------------------------------- xf_reset
// The constant rows through RDI select `select`: data "LABEL, RDI SS" and the 768 words; the screen line counts the
// rows that kept the fill, read 0, or read anything else.
static uint32_t xf_rows[XF_ROWS * 4];
static void xf_read_rows(const char *label, uint32_t select)
{
    unsigned kept = 0, zero = 0, other = 0;
    for (unsigned r = 0; r < XF_ROWS; r++) {
        int is_fill = 1, is_zero = 1;
        for (unsigned k = 0; k < 4; k++) {
            const uint32_t w = rdi_read(select, r * 16 + (3 - k) * 4); // a row's words come w, z, y, x
            xf_rows[r * 4 + k] = w;
            if (w != xf_fill_word(r, k)) is_fill = 0;
            if (w) is_zero = 0;
        }
        kept += is_fill;
        zero += is_zero && !is_fill;
        other += !is_fill && !is_zero;
    }
    char name[64];
    snprintf(name, sizeof name, "%s, RDI %02X", label, (unsigned)select);
    data_words(name, xf_rows, XF_ROWS * 4);
    out("%s: %u kept, %u zero, %u other", name, kept, zero, other);
    out("  c96: %08X %08X %08X %08X", (unsigned)xf_rows[96 * 4], (unsigned)xf_rows[96 * 4 + 1],
        (unsigned)xf_rows[96 * 4 + 2], (unsigned)xf_rows[96 * 4 + 3]);
}
// The reset alone, as Direct3D makes it: the FIFO held, PGRAPH reset, up to 100 ms for it to read idle. Nothing is set
// up again.
static void xf_reset_only(void)
{
    gpu_fifo_hold();
    gpu_pgraph_reset();
    gpu_until(NV_PGRAPH_STATUS, 0xffffffffu, 0, 100);
}
static int xf_fresh(void) // a fresh start on demand (harness/gpu.h); if it fails, the GPU counts as stopped
{
    raster_timeouts = 3;
    return gpu_fresh();
}
// The program at slot 100: c[v11.x].x through the encoder.
#define XF_SLOT 100
static void xf_program_upload(void)
{
    static vprog_t q;
    q.n = 0;
    vs_arl(&q, src(MUX_V, 11, SWZ_X));
    vs_mov_indexed(&q, 0, 0);
    vs_encode(&q, 0);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_LOAD, XF_SLOT);
    for (unsigned k = 0; k < q.n; k++) {
        p = pb_push4(p, NV097_SET_TRANSFORM_PROGRAM, q.words[k * 4], q.words[k * 4 + 1], q.words[k * 4 + 2], q.words[k * 4 + 3]);
        if (k % 16 == 15) { pb_end(p); p = pb_begin(); }
    }
    pb_end(p);
}
// The program at slot 100 run on 192 cells (c0-c191's x): data "LABEL 192" and the values; the screen line counts
// the cells that read the fill.
static unsigned xf_program_run(const char *label)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_START, XF_SLOT);
    pb_end(p);
    cells_begin();
    for (unsigned r = 0; r < XF_ROWS; r++) cell_add(zero4, zero4, zero4, (float)r + 0.25f);
    vp_arrays();
    cells_clear();
    raster_clear(1, 0, 0);
    cells_draw(0, XF_ROWS);
    unsigned right = 0;
    for (unsigned r = 0; r < XF_ROWS; r++) {
        xf_rows[r] = cell_value(r);
        right += xf_rows[r] == xf_fill_word(r, 0);
    }
    data_words(label, xf_rows, XF_ROWS);
    out("%s: %u/192 right", label, right);
    p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_START, 0);
    pb_end(p);
    return right;
}
static void xf_reset(void)
{
    if (!tx_begin("xf_reset")) return;
    vp_setup();
    // Control.
    xf_fill();
    xf_read_rows("control", 0x17);
    xf_read_rows("control", 0xcc);
    poll_pads();
    // Reset only.
    xf_fill();
    xf_reset_only();
    xf_read_rows("reset only", 0x17);
    xf_read_rows("reset only", 0xcc);
    if (!xf_fresh()) { out("xf_reset: fresh start failed"); tx_end("xf_reset"); return; }
    poll_pads();
    // Reset and init.
    tx_setup();
    vp_setup();
    xf_fill();
    if (!xf_fresh()) { out("xf_reset: fresh start failed"); tx_end("xf_reset"); return; }
    xf_read_rows("reset and init", 0x17);
    xf_read_rows("reset and init", 0xcc);
    poll_pads();
    // The program memory: run before, then after a reset and init without sending it again.
    tx_setup();
    vp_setup();
    xf_fill();
    upload_encoder();
    xf_program_upload();
    raster_idle();
    xf_program_run("program at slot 100, before");
    if (!xf_fresh()) { out("xf_reset: fresh start failed"); tx_end("xf_reset"); return; }
    tx_setup();
    vp_setup(); // sets the arrays and sends the encoder; its own program goes to slots 0-2
    xf_fill();
    upload_encoder();
    raster_idle();
    xf_program_run("program, after reset+init, not resent");
    if (raster_timeouts >= 3) out("  the GPU stopped running it");
    tx_end("xf_reset");
}

// ---------------------------------------------------------------- pg_regs
// An emulator build reads no register here (PG_READS 0): an emulator may stop at a register it does not model.
#ifndef PROBE_EMULATOR
#define PG_READS 1
#else
#define PG_READS 0
#endif
#if PG_READS
#define PG_WORDS 0x800 // 400000h-401FFCh
#define PG_BLOCK 64    // the reads of one step
enum { PG_STATE, PG_RESET, PG_STATE_AGAIN, PG_INIT, PG_SETS };
static const char *const pg_set_names[PG_SETS] = {"state", "reset_only", "state_again", "reset_init"};
static uint32_t pg_words[PG_SETS][PG_WORDS];
static unsigned char pg_block_read[PG_SETS][PG_WORDS / PG_BLOCK];
static signed char pg_block_stopped_in[PG_SETS][PG_WORDS / PG_BLOCK]; // the set whose read of it stopped a run, or -1
static unsigned pg_skipped;
static uint32_t pg_read(uint32_t offset)
{
    return offset == NV_PGRAPH_RDI_DATA ? 0 : VIDEOREG(offset);
}
// One of the section's steps: 0 if it stopped an earlier run (a data line says it is left out), else 1, the step
// written to the state file first, so that a stop inside it names it.
static int pg_step(const char *what, const char *label)
{
    if (step_stopped("pg_regs", what)) {
        data("skipped after a stop: %s\r\n", label);
        pg_skipped++;
        return 0;
    }
    state_add("step", what);
    return 1;
}
// The set whose read of the block at first stopped an earlier run, or -1.
static int pg_stopped_in(uint32_t first)
{
    for (int set = 0; set < PG_SETS; set++) {
        char what[40];
        snprintf(what, sizeof what, "pg_read %s %06X", pg_set_names[set], (unsigned)first);
        if (step_stopped("pg_regs", what)) return set;
    }
    return -1;
}
// Every register into pg_words[set], a block of 64 at a time: each block its own step, its words saved at once (lines
// the "skipped" lines replace when the set is done). A block that stopped a run in any set is left out.
static void pg_snapshot(int set)
{
    const unsigned mark = data_mark();
    for (unsigned b = 0; b < PG_WORDS / PG_BLOCK; b++) {
        uint32_t *const words = pg_words[set] + b * PG_BLOCK;
        const uint32_t first = 0x400000u + b * PG_BLOCK * 4;
        char what[40];
        snprintf(what, sizeof what, "pg_read %s %06X", pg_set_names[set], (unsigned)first);
        memset(words, 0, PG_BLOCK * 4);
        pg_block_read[set][b] = 0;
        pg_block_stopped_in[set][b] = (signed char)pg_stopped_in(first);
        if (pg_block_stopped_in[set][b] >= 0) continue;
        state_add("step", what);
        for (unsigned k = 0; k < PG_BLOCK; k++) words[k] = pg_read(first + k * 4);
        pg_block_read[set][b] = 1;
        data_words(what, words, PG_BLOCK);
        save_all();
        poll_pads();
    }
    data_rewind(mark);
    for (unsigned b = 0; b < PG_WORDS / PG_BLOCK; b++)
        if (!pg_block_read[set][b]) {
            const uint32_t first = 0x400000u + b * PG_BLOCK * 4, last = first + PG_BLOCK * 4 - 4;
            const int stopped_in = pg_block_stopped_in[set][b];
            if (stopped_in == set)
                data("skipped after a stop: %s %06X-%06X\r\n", pg_set_names[set], (unsigned)first, (unsigned)last);
            else
                data("skipped (stopped in %s): %06X-%06X\r\n", pg_set_names[stopped_in], (unsigned)first, (unsigned)last);
            pg_skipped++;
        }
}
// The registers read in both sets that differ: data "LABEL n" then (address, before, after) for each; the screen
// lines, under the shorter name, count them and list the first.
static void pg_compare(const char *label, const char *name, int before_set, int after_set)
{
    const uint32_t *const before = pg_words[before_set], *const after = pg_words[after_set];
    static uint32_t changed[PG_WORDS * 3];
    unsigned kept = 0, zeroed = 0, other = 0, n = 0;
    for (unsigned k = 0; k < PG_WORDS; k++) {
        if (!pg_block_read[before_set][k / PG_BLOCK] || !pg_block_read[after_set][k / PG_BLOCK]) continue;
        if (after[k] == before[k]) { kept++; continue; }
        if (!after[k]) zeroed++;
        else other++;
        changed[n++] = 0x400000u + k * 4;
        changed[n++] = before[k];
        changed[n++] = after[k];
    }
    data_words(label, changed, n);
    out("%s: %u kept, %u now 0, %u other", name, kept, zeroed, other);
    char list[64];
    int at = 0;
    for (unsigned i = 0; i < n && at < 54; i += 3) at += snprintf(list + at, sizeof list - at, " %X", (unsigned)(changed[i] & 0xffff));
    list[at < 64 ? at : 63] = 0;
    out("  changed:%s", list);
}
#endif
static void pg_regs(void)
{
    section_resume("pg_regs", "pg_");
#if !PG_READS
    if (!section_begin("pg_regs")) return;
    out("pg_regs: console only");
    section_end("pg_regs");
#else
    if (!tx_begin("pg_regs")) return;
    pg_skipped = 0;
    if (pg_step("pg_vp_setup", "vp_setup")) vp_setup();
    if (pg_step("pg_raster_idle", "raster_idle")) raster_idle();
    pg_snapshot(PG_STATE);
    data_words("registers with the probe's state", pg_words[PG_STATE], PG_WORDS);
    if (pg_step("pg_reset", "reset")) {
        xf_reset_only();
        pg_snapshot(PG_RESET);
        pg_compare("registers after a reset only (address, before, after)", "registers, reset only", PG_STATE, PG_RESET);
    }
    if (!xf_fresh()) { out("pg_regs: fresh start failed"); tx_end("pg_regs"); return; }
    tx_setup();
    if (pg_step("pg_vp_setup again", "vp_setup again")) vp_setup();
    if (pg_step("pg_raster_idle again", "raster_idle again")) raster_idle();
    pg_snapshot(PG_STATE_AGAIN);
    if (!xf_fresh()) { out("pg_regs: fresh start failed"); tx_end("pg_regs"); return; }
    pg_snapshot(PG_INIT);
    pg_compare("registers after a reset and init (address, before, after)", "registers, reset and init", PG_STATE_AGAIN,
               PG_INIT);
    if (pg_skipped) out("pg_regs: %u steps or blocks skipped after a stop", pg_skipped);
    tx_setup();
    tx_end("pg_regs");
#endif
}

static void xf_tests(void) // after tx_tests, which allocates the drawing's memory
{
    if (!tx_v || !tx_pool || !cell_vertices) return;
    gpu_mask();
    xf_context();
    xf_reset();
    pg_regs();
    gpu_unmask();
}
