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
static void xf_tests(void) // after tx_tests, which allocates the drawing's memory
{
    if (!tx_v || !tx_pool || !cell_vertices) return;
    gpu_mask();
    xf_context();
    gpu_unmask();
}
