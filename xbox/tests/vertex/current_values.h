// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Current vertex attribute values: what a diffuse given inside a primitive, or carried by fetched vertices, leaves as
// attribute 3's (v3's) current value for later draws whose arrays leave diffuse out. A title's shadow volumes depend on
// it: they take their diffuse from the current value and pass an alpha test only if it is opaque.
// Lines are in probe-data.txt between "#### NAME" and "#### end NAME". Each case starts on a color clear of 0F0F0F0F
// with v3 = W = (0.25, 0.5, 0.75, 1) set outside any primitive (stored FF4080BF); the setters give x = (1, 0, 0.5, 0)
// (00FF0080). Colors are as stored: A8R8G8B8 of v3 (x, y, z, w) = (R, G, B, A). Quads are 16x16 at y 40: a setter at x
// 40, the reader at x 80. "drawn" is pixels of 256 that are not the clear, "center" the quad's center pixel, "same" 1
// if all 256 equal the center. PIPE is "program" (a passthrough program, oD0 = v3) or "fixed" (fixed pipeline, lighting
// off).
//
// imm_diffuse: "PIPE CASE: imm drawn N center C same S; array drawn N center C same S; first drawn N center C" per case
// (id_names): an immediate quad at x 40 ("imm") or a first array quad at x 120 ("first"), then an array quad at x 80
// with v3's array off ("array"). Then "PIPE path, set by SETTER (drawn N center C), read by READER: drawn N center C
// same S" for three setters giving v3 = x (immediate quads, immediate triangles, inline vertices with v3) and six
// readers without diffuse (arrays, array quads, elements = an ARRAY_ELEMENT16 list, inline, immediate quads, immediate
// triangles), and "set by imm quads in PIPE, read by arrays in PIPE2: ..." across the pipelines. Screen lines: the
// array quad's center after W alone and after the title's case, and per pipeline how many readers read x, W or other.
// imm_shadow: the volumes' state (stencil written where a volume quad passes), then a gray quad (FF606060) where the
// stencil is 1: "PIPE CASE: volume drew N center C; stencil 1 at G of 256 (center after C)", G = volume fragments that
// passed. The screen line lists G for the six cases, program then fixed.
// imm_fetch: "PIPE W: drawn N center C same S" (W as an array quad shows it); paths as in imm_diffuse, set by arrays or
// an index list (3 4 5 0 1 2) with v3 = x: "PIPE path, set by SETTER with v3 (...), read by READER: ..."; "PIPE which
// vertex, KIND (drawn N center C): read drawn N center C same S = WHO", WHO the vertex (v0-v5, vertex k colored
// R = (k+1)/8, G 0, B 1, A 1) whose color the reader shows, W, or "?"; "PIPE title order, then BETWEEN (center C),
// then the volume as an imm fan: stencil 1 at G of 256", C the center of the draw at x 120 (0F0F0F0F for "nothing"), G
// as in imm_shadow.

// ---------------------------------------------------------------- imm_diffuse
// A title's shadow volumes: fixed pipeline, lighting off, arrays of positions alone, alpha test GEQUAL 1. Their diffuse
// is attribute 3's current value. Direct3D sets it to white outside any primitive once; the title then draws immediate
// quads whose vertices give diffuse (0, 0, 0, 0) through SET_VERTEX_DATA4F_M slot 3 inside BEGIN/END. Does a value
// given inside a primitive stay the current value for later draws whose arrays leave diffuse out (then the volumes'
// alpha 0 fails the test), or does the attribute go back to what it was before BEGIN, or something else?
// Each case: color cleared to 0F0F0F0F, v3 set to W outside any primitive, then the case's sequence, then a 16x16 quad
// at x 80 from arrays with v3's (and v9's) array off. Recorded: the immediate quad's (x 40) pixels drawn and its center,
// the array quad's pixels drawn, center and whether all its pixels match the center; "array with diffuse first" draws a
// quad at x 120 with v3 from its array (0.375 gray) before. Run with the passthrough program (oD0 = v3) and in the fixed
// pipeline with lighting off (the title's path). Colors as stored: A8R8G8B8 of v3 (x, y, z, w) = (R, G, B, A).
// "array only" reads W unless a draw's BEGIN puts the value back to some default; "arrays twice" (two quads, x 120 then
// 80, neither with diffuse) tells a BEGIN that resets (both the default) from an END that does (W, then the default).
static const float id_w[4] = {0.25f, 0.5f, 0.75f, 1.0f}, id_x[4] = {1.0f, 0.0f, 0.5f, 0.0f}, id_x4[4] = {0.0f, 1.0f, 0.0f, 0.5f},
                   id_w2[4] = {0.0f, 0.25f, 1.0f, 0.75f}, id_white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
#define ID_UB 0x00ff8000u // bytes 00 80 FF 00 to x y z w: (0, 128/255, 1, 0)
#define ID_CLEAR 0x0f0f0f0fu
#define ID_Z 1000.0f
enum { ID_NONE, ID_4F, ID_4F_LAST, ID_4UB, ID_LEGACY, ID_POS_ONLY, ID_THEN_OUTSIDE, ID_BEFORE_BEGIN, ID_ARRAY_FIRST, ID_ARRAYS_TWICE, ID_KINDS };
static const char *const id_names[ID_KINDS] = {
    "array only", "imm 4F_M (title)", "imm 4F_M last vertex x4", "imm 4UB", "imm diffuse 4F 1550h", "imm no diffuse",
    "imm, then W2 outside", "x before BEGIN, imm no diffuse", "array with diffuse first", "arrays twice"};
static uint32_t *id_v3(uint32_t *p, const float *c)
{
    return pb_push4(p, NV097_SET_VERTEX_DATA4F_M + 3 * 16, as_word(c[0]), as_word(c[1]), as_word(c[2]), as_word(c[3]));
}
static void id_immediate(int kind)
{
    static const float corner[4][2] = {{40, 40}, {56, 40}, {56, 56}, {40, 56}};
    uint32_t *p = pb_begin();
    if (kind == ID_BEFORE_BEGIN) p = id_v3(p, id_x);
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_QUADS);
    for (int v = 0; v < 4; v++) {
        if (kind == ID_4F || kind == ID_4F_LAST || kind == ID_THEN_OUTSIDE) p = id_v3(p, kind == ID_4F_LAST && v == 3 ? id_x4 : id_x);
        else if (kind == ID_4UB) p = pb_push1(p, NV097_SET_VERTEX_DATA4UB + 3 * 4, ID_UB);
        else if (kind == ID_LEGACY) p = pb_push4(p, 0x1550, as_word(id_x[0]), as_word(id_x[1]), as_word(id_x[2]), as_word(id_x[3]));
        p = pb_push4(p, NV097_SET_VERTEX_DATA4F_M, as_word(corner[v][0]), as_word(corner[v][1]), as_word(ID_Z), as_word(1.0f));
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    if (kind == ID_THEN_OUTSIDE) p = id_v3(p, id_w2);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static void id_array(int x0, int with_diffuse)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, with_diffuse ? (uint32_t)sizeof(vertex_t) << 8 | 4 << 4 | 2 : 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 9 * 4, 2);
    pb_end(p);
    raster_begin();
    raster_quad(x0, 40, x0 + 16, 56, ID_Z, ID_Z, 0, 1, 1, 0, 0, 0, 0, 0.375f);
    raster_draw();
}
static void id_measure(int x0, int *drawn, uint32_t *center, int *same)
{
    *center = color_at(x0 + 8, 48);
    *drawn = 0;
    *same = 1;
    for (int y = 40; y < 56; y++)
        for (int x = x0; x < x0 + 16; x++) {
            const uint32_t c = color_at(x, y);
            *drawn += c != ID_CLEAR;
            *same &= c == *center;
        }
}
// The fixed pipeline, positions as given: the composite matrix the identity (and model view, its inverse), no offset,
// lighting off, no texture matrices.
static void id_fixed(void)
{
    static const float unit[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static const uint32_t matrices[3] = {0x0680, 0x0480, 0x0580};
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_EXECUTION_MODE, 4);
    p = pb_push1(p, NV097_SET_LIGHTING_ENABLE, 0);
    p = pb_push1(p, NV097_SET_SPECULAR_ENABLE, 0);
    pb_push(p++, NV097_SET_TEXTURE_MATRIX_ENABLE, 4);
    for (int k = 0; k < 4; k++) *p++ = 0;
    p = pb_push4(p, NV097_SET_VIEWPORT_OFFSET, 0, 0, 0, 0);
    pb_end(p);
    for (int m = 0; m < 3; m++) {
        p = pb_begin();
        pb_push(p++, matrices[m], 16);
        for (int k = 0; k < 16; k++) *p++ = as_word(unit[k]);
        pb_end(p);
    }
}
// Paths (a separate current color for each kind of geometry?): one kind of draw gives v3 = x inside its primitive, then
// another kind draws with v3 left out. Readers, each with no diffuse: arrays as triangles, arrays as quads, an index
// list (ARRAY_ELEMENT16, triangles), inline vertices (INLINE_ARRAY, triangles), immediate quads, immediate triangles.
// Setters: immediate quads (the title's), immediate triangles, inline vertices carrying v3. One value per kind: only
// the setter's own kind reads x. END puts the value back: every reader reads W. One shared value that only immediate
// data sets (inline data as array data, no current value): every reader reads x after an immediate setter, and W after
// the inline one. Then the title's setter in one pipeline and arrays in the other, both ways. Inline formats carry the
// inline vertex's own size as their stride, so a console that takes the stride and one that adds up the sizes agree.
enum { IP_ARRAYS, IP_ARRAY_QUADS, IP_ELEMENTS, IP_INLINE, IP_IMM_QUADS, IP_IMM_TRIANGLES, IP_READERS };
static const char *const ip_readers[IP_READERS] = {"arrays", "array quads", "elements", "inline", "imm quads", "imm triangles"};
enum { IP_SET_QUADS, IP_SET_TRIANGLES, IP_SET_INLINE, IP_SETTERS };
static const char *const ip_setters[IP_SETTERS] = {"imm quads", "imm triangles", "inline with v3"};
static int ip_corners(int x0, int quads, float c[6][2]) // raster_quad's two triangles, or the quad's four corners
{
    const float x1 = (float)(x0 + 16), l = (float)x0;
    const float tri[6][2] = {{l, 40}, {x1, 40}, {l, 56}, {x1, 40}, {x1, 56}, {l, 56}};
    const float quad[4][2] = {{l, 40}, {x1, 40}, {x1, 56}, {l, 56}};
    const int n = quads ? 4 : 6;
    for (int v = 0; v < n; v++) { c[v][0] = quads ? quad[v][0] : tri[v][0]; c[v][1] = quads ? quad[v][1] : tri[v][1]; }
    return n;
}
static void ip_immediate(int x0, int quads, const float *diffuse)
{
    float c[6][2];
    const int n = ip_corners(x0, quads, c);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_BEGIN_END, quads ? NV097_SET_BEGIN_END_OP_QUADS : NV097_SET_BEGIN_END_OP_TRIANGLES);
    for (int v = 0; v < n; v++) {
        if (diffuse) p = id_v3(p, diffuse);
        p = pb_push4(p, NV097_SET_VERTEX_DATA4F_M, as_word(c[v][0]), as_word(c[v][1]), as_word(ID_Z), as_word(1.0f));
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static void ip_inline(int x0, const float *diffuse)
{
    float c[6][2];
    const int n = ip_corners(x0, 0, c);
    const uint32_t stride = diffuse ? 32 : 16;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 0 * 4, stride << 8 | 4 << 4 | 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, diffuse ? stride << 8 | 4 << 4 | 2 : 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 9 * 4, 2);
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
    pb_push(p++, 0x40000000 | NV097_INLINE_ARRAY, (uint32_t)n * (diffuse ? 8 : 4));
    for (int v = 0; v < n; v++) {
        *p++ = as_word(c[v][0]);
        *p++ = as_word(c[v][1]);
        *p++ = as_word(ID_Z);
        *p++ = as_word(1.0f);
        if (diffuse)
            for (int k = 0; k < 4; k++) *p++ = as_word(diffuse[k]);
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 0 * 4, (uint32_t)sizeof(vertex_t) << 8 | 4 << 4 | 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, 2);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static void ip_read(int reader)
{
    if (reader == IP_INLINE) { ip_inline(80, 0); return; }
    if (reader == IP_IMM_QUADS || reader == IP_IMM_TRIANGLES) { ip_immediate(80, reader == IP_IMM_QUADS, 0); return; }
    if (reader == IP_ARRAYS) { id_array(80, 0); return; }
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 9 * 4, 2);
    pb_end(p);
    raster_begin();
    if (reader == IP_ARRAY_QUADS) {
        float c[6][2];
        const int n = ip_corners(80, 1, c);
        for (int v = 0; v < n; v++) raster_vertex(c[v][0], c[v][1], ID_Z, 1, 0, 0, 0.375f);
        raster_draw_as(NV097_SET_BEGIN_END_OP_QUADS);
        return;
    }
    raster_quad(80, 40, 96, 56, ID_Z, ID_Z, 0, 1, 1, 0, 0, 0, 0, 0.375f); // IP_ELEMENTS: indices 0-5 of these
    __asm__ __volatile__("sfence");
    p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
    pb_push(p++, 0x40000000 | NV097_ARRAY_ELEMENT16, 3);
    *p++ = 0 | 1u << 16;
    *p++ = 2 | 3u << 16;
    *p++ = 4 | 5u << 16;
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    raster_idle();
    pb_reset();
}
// The section's start for one case: the surface, the pipeline, depth test off, color cleared, v3 = W outside.
static void id_start(int fixed)
{
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    if (fixed) id_fixed();
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 0);
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0xffffff00u, ID_CLEAR, 0xf3);
    p = id_v3(p, id_w);
    pb_end(p);
    raster_idle();
}
static void imm_diffuse(void)
{
    if (!section_begin("imm_diffuse")) return;
    if (!gpu_ready("imm_diffuse")) { section_end("imm_diffuse"); return; }
    gpu_mask();
    group();
    out("-- diffuse given inside a primitive --");
    uint32_t title[2] = {0, 0}, before[2] = {0, 0};
    int title_drawn[2] = {-1, -1};
    for (int fixed = 0; fixed < 2; fixed++)
        for (int kind = 0; kind < ID_KINDS && raster_timeouts < 3; kind++) {
            id_start(fixed);
            if (kind == ID_ARRAY_FIRST || kind == ID_ARRAYS_TWICE) id_array(120, kind == ID_ARRAY_FIRST);
            else if (kind != ID_NONE) id_immediate(kind);
            id_array(80, 0);
            int imm_drawn = 0, imm_same = 0, drawn, same, first_drawn = 0, first_same = 0;
            uint32_t imm_center = 0, center, first_center = 0;
            const int two = kind == ID_ARRAY_FIRST || kind == ID_ARRAYS_TWICE;
            if (kind != ID_NONE && !two) id_measure(40, &imm_drawn, &imm_center, &imm_same);
            if (two) id_measure(120, &first_drawn, &first_center, &first_same);
            id_measure(80, &drawn, &center, &same);
            data("%s %s: imm drawn %d center %08X same %d; array drawn %d center %08X same %d; first drawn %d center %08X\r\n",
                 fixed ? "fixed" : "program", id_names[kind], imm_drawn, (unsigned)imm_center, imm_same, drawn, (unsigned)center,
                 same, first_drawn, (unsigned)first_center);
            if (kind == ID_NONE) before[fixed] = center;
            if (kind == ID_4F) { title[fixed] = center; title_drawn[fixed] = drawn; }
            poll_pads();
        }
    // Paths: per pipeline, how many readers read the setter's x (as its own quad drew it), W, or neither.
    int got_x[2] = {0, 0}, got_w[2] = {0, 0}, got_other[2] = {0, 0};
    for (int fixed = 0; fixed < 2; fixed++)
        for (int setter = 0; setter < IP_SETTERS; setter++)
            for (int reader = 0; reader < IP_READERS && raster_timeouts < 3; reader++) {
                id_start(fixed);
                if (setter == IP_SET_INLINE) ip_inline(40, id_x);
                else ip_immediate(40, setter == IP_SET_QUADS, id_x);
                ip_read(reader);
                int set_drawn, set_same, drawn, same;
                uint32_t set_center, center;
                id_measure(40, &set_drawn, &set_center, &set_same);
                id_measure(80, &drawn, &center, &same);
                data("%s path, set by %s (drawn %d center %08X), read by %s: drawn %d center %08X same %d\r\n",
                     fixed ? "fixed" : "program", ip_setters[setter], set_drawn, (unsigned)set_center, ip_readers[reader], drawn,
                     (unsigned)center, same);
                if (center == set_center) got_x[fixed]++;
                else if (center == before[fixed]) got_w[fixed]++;
                else got_other[fixed]++;
                poll_pads();
            }
    for (int set_fixed = 0; set_fixed < 2 && raster_timeouts < 3; set_fixed++) { // the title's setter, arrays in the other pipeline
        id_start(set_fixed);
        ip_immediate(40, 1, id_x);
        uint32_t *q = pb_begin();
        q = pb_push1(q, NV097_SET_TRANSFORM_EXECUTION_MODE, set_fixed ? 2 | 1 << 2 : 4);
        pb_end(q);
        if (!set_fixed) id_fixed();
        id_array(80, 0);
        int set_drawn, set_same, drawn, same;
        uint32_t set_center, center;
        id_measure(40, &set_drawn, &set_center, &set_same);
        id_measure(80, &drawn, &center, &same);
        data("set by imm quads in %s, read by arrays in %s: set drawn %d center %08X; drawn %d center %08X same %d\r\n",
             set_fixed ? "fixed" : "program", set_fixed ? "program" : "fixed", set_drawn, (unsigned)set_center, drawn,
             (unsigned)center, same);
        poll_pads();
    }
    uint32_t *p = pb_begin();
    p = id_v3(p, id_white); // Direct3D's default
    pb_end(p);
    raster_setup(0);
    out("W %08X/%08X, after 4F_M %08X/%08X (prog/fixed)", (unsigned)before[0], (unsigned)before[1],
        (unsigned)title[0], (unsigned)title[1]);
    out("paths prog: x %d W %d other %d; fixed: x %d W %d other %d", got_x[0], got_w[0], got_other[0], got_x[1], got_w[1],
        got_other[1]);
    (void)title_drawn;
    gpu_unmask();
    section_end("imm_diffuse");
}


// ---------------------------------------------------------------- imm_shadow
// Or do only the shadow draws see another color? The title's volumes: color writes off, stencil test on, depth
// writes off, alpha test GEQUAL 1, arrays of positions alone, fixed pipeline. Here a 16x16 volume at x 80 writes stencil 1
// (ALWAYS, zpass REPLACE, depth test on, ALWAYS); then a quad with its own gray (v3 from its array) draws where the
// stencil EQUALs 1, so the stencil is read as color: 256 gray pixels = every volume fragment passed, 0 = none did.
// Cases, each after v3 = W (alpha 1) outside: W alone; the title's immediate quad with x (alpha 0), then the volume;
// the same with the alpha test off; the same with color writes on (an ordinary draw with the alpha test); v3 = alpha 0
// set outside (no immediate quad), then the volume; the same with color writes on. A current value that keeps the
// immediate quad's x, with the alpha test taken as for any draw, gives 256 0 256 0 0 0. If only the volumes ignore the
// alpha test or take another color, cases 2 and 5 draw while 4 and 6 do not.
enum { IS_W, IS_TITLE, IS_TITLE_NO_ALPHA_TEST, IS_TITLE_COLOR, IS_ALPHA0, IS_ALPHA0_COLOR, IS_KINDS };
static const char *const is_names[IS_KINDS] = {"W, volume", "imm x, volume", "imm x, volume, no alpha test",
                                               "imm x, color writes on", "alpha 0 outside, volume", "alpha 0 outside, color writes on"};
static const float is_alpha0[4] = {1.0f, 1.0f, 1.0f, 0.0f};
static void is_state(int volume, int color, int alpha_test)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, volume);
    p = pb_push1(p, NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, !volume);
    p = pb_push1(p, NV097_SET_COLOR_MASK, color ? 0x01010101u : 0);
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 1);
    p = pb_push1(p, NV097_SET_STENCIL_MASK, 0xff);
    p = pb_push4(p, NV097_SET_STENCIL_FUNC, volume ? 0x0207 : 0x0202, 1, 0xff, 0x1e00); // ALWAYS or EQUAL, ref 1; fail keep
    p = pb_push2(p, 0x0374, 0x1e00, volume ? 0x1e01 : 0x1e00);                        // zfail keep; zpass REPLACE or keep
    p = pb_push1(p, NV097_SET_ALPHA_TEST_ENABLE, alpha_test);
    p = pb_push1(p, NV097_SET_ALPHA_FUNC, NV097_SET_ALPHA_FUNC_V_GEQUAL);
    p = pb_push1(p, NV097_SET_ALPHA_REF, 1);
    pb_end(p);
}
static void imm_shadow(void)
{
    if (!section_begin("imm_shadow")) return;
    if (!gpu_ready("imm_shadow")) { section_end("imm_shadow"); return; }
    gpu_mask();
    group();
    int gray[2][IS_KINDS] = {{0}};
    for (int fixed = 0; fixed < 2; fixed++)
        for (int kind = 0; kind < IS_KINDS && raster_timeouts < 3; kind++) {
            id_start(fixed);
            const int title = kind >= IS_TITLE && kind <= IS_TITLE_COLOR, alpha0 = kind >= IS_ALPHA0;
            if (title) id_immediate(ID_4F);
            if (alpha0) {
                uint32_t *p = pb_begin();
                p = id_v3(p, is_alpha0);
                pb_end(p);
            }
            const int color = kind == IS_TITLE_COLOR || kind == IS_ALPHA0_COLOR;
            is_state(1, color, kind != IS_TITLE_NO_ALPHA_TEST);
            id_array(80, 0);
            int vol_drawn, vol_same, drawn = 0, same;
            uint32_t vol_center, center;
            id_measure(80, &vol_drawn, &vol_center, &vol_same);
            is_state(0, 1, 0);
            id_array(80, 1); // its own gray where the stencil is 1
            for (int y = 40; y < 56; y++)
                for (int x = 80; x < 96; x++) drawn += color_at(x, y) == 0xff606060u;
            center = color_at(88, 48);
            same = 0;
            data("%s %s: volume drew %d center %08X; stencil 1 at %d of 256 (center after %08X)\r\n", fixed ? "fixed" : "program",
                 is_names[kind], vol_drawn, (unsigned)vol_center, drawn, (unsigned)center);
            gray[fixed][kind] = drawn;
            (void)same;
            poll_pads();
        }
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 0);
    p = id_v3(p, id_white);
    pb_end(p);
    raster_setup(0);
    out("shadow: %d %d %d %d %d %d / %d %d %d %d %d %d", gray[0][0], gray[0][1], gray[0][2], gray[0][3], gray[0][4], gray[0][5],
        gray[1][0], gray[1][1], gray[1][2], gray[1][3], gray[1][4], gray[1][5]);
    gpu_unmask();
    section_end("imm_shadow");
}


// ---------------------------------------------------------------- imm_fetch
// On the console a diffuse given inside an immediate primitive stays the current value after it, and so does one
// carried by inline vertices (imm_diffuse's paths). Do vertices fetched from arrays and from an index list leave their
// diffuse as the current value too, and whose: the last vertex drawn or the last one fetched? The title's volumes are
// immediate triangle fans of positions alone, drawn after its quads (diffuse alpha 0 given inside) and after other
// draws; if those leave an opaque current color, the volumes pass their alpha test. Each case after id_start (v3 = W
// outside):
// 1. paths: arrays with v3 = x from their array, and an index list (ARRAY_ELEMENT16) with v3 = x, at x 40, then
//    imm_diffuse's six readers at x 80 without diffuse; both pipelines. Counted as in imm_diffuse: x, W or other.
// 2. which vertex: six vertices with six colors (vertex k: R = (k + 1) / 8, G 0, B 1, A 1), at x 40: arrays 0-5; an index
//    list 3 4 5 0 1 2; an index list 0-5 3-5 0-2 (a post-transform cache may serve the second three of each); inline 0-5;
//    immediate triangles 0-5. Read by arrays without diffuse at x 80: the vertex whose color the center shows, W, or "?".
// 3. the title's order: immediate quads with x (alpha 0); then nothing, arrays, an index list or inline vertices at x 120
//    with v3 0.375 gray, alpha 1; then imm_shadow's volume state with the volume as an immediate triangle fan of positions
//    alone at x 80; the stencil read back as gray (256 = every fragment passed the alpha test).
enum { IF_ARRAYS, IF_ELEMENTS, IF_ELEMENTS_TWICE, IF_INLINE, IF_IMMEDIATE, IF_KINDS };
static const char *const if_names[IF_KINDS] = {"arrays", "elements 345012", "elements 012345345012", "inline", "imm triangles"};
static void if_colors(float colors[6][4])
{
    for (int k = 0; k < 6; k++) { colors[k][0] = (float)(k + 1) / 8.0f; colors[k][1] = 0.0f; colors[k][2] = 1.0f; colors[k][3] = 1.0f; }
}
// One draw at x0 of the quad's two triangles (ip_corners), vertex k with colors[k] (or one color for all, or none).
static void if_draw(int x0, int kind, const float *one, float (*colors)[4])
{
    float c[6][2];
    ip_corners(x0, 0, c);
    const float *color[6];
    for (int v = 0; v < 6; v++) color[v] = colors ? colors[v] : one;
    if (kind == IF_IMMEDIATE) {
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
        for (int v = 0; v < 6; v++) {
            if (color[v]) p = id_v3(p, color[v]);
            p = pb_push4(p, NV097_SET_VERTEX_DATA4F_M, as_word(c[v][0]), as_word(c[v][1]), as_word(ID_Z), as_word(1.0f));
        }
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        pb_end(p);
        raster_idle();
        pb_reset();
        return;
    }
    if (kind == IF_INLINE) {
        const int with = color[0] != 0;
        const uint32_t stride = with ? 32 : 16;
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 0 * 4, stride << 8 | 4 << 4 | 2);
        p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, with ? stride << 8 | 4 << 4 | 2 : 2);
        p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 9 * 4, 2);
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
        pb_push(p++, 0x40000000 | NV097_INLINE_ARRAY, 6u * (with ? 8 : 4));
        for (int v = 0; v < 6; v++) {
            *p++ = as_word(c[v][0]);
            *p++ = as_word(c[v][1]);
            *p++ = as_word(ID_Z);
            *p++ = as_word(1.0f);
            if (with)
                for (int k = 0; k < 4; k++) *p++ = as_word(color[v][k]);
        }
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 0 * 4, (uint32_t)sizeof(vertex_t) << 8 | 4 << 4 | 2);
        p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, 2);
        pb_end(p);
        raster_idle();
        pb_reset();
        return;
    }
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, color[0] ? (uint32_t)sizeof(vertex_t) << 8 | 4 << 4 | 2 : 2);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 9 * 4, 2);
    pb_end(p);
    raster_begin();
    for (int v = 0; v < 6; v++) {
        raster_vertex(c[v][0], c[v][1], ID_Z, 1, 0, 0, 0.375f);
        if (color[v]) memcpy(raster_vertices[v].color, color[v], 16);
    }
    if (kind == IF_ARRAYS) {
        raster_draw();
    } else {
        static const uint16_t once[6] = {3, 4, 5, 0, 1, 2}, twice[12] = {0, 1, 2, 3, 4, 5, 3, 4, 5, 0, 1, 2};
        const uint16_t *index = kind == IF_ELEMENTS ? once : twice;
        const int n = kind == IF_ELEMENTS ? 6 : 12;
        __asm__ __volatile__("sfence");
        p = pb_begin();
        p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
        pb_push(p++, 0x40000000 | NV097_ARRAY_ELEMENT16, (uint32_t)n / 2);
        for (int k = 0; k < n; k += 2) *p++ = index[k] | (uint32_t)index[k + 1] << 16;
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        pb_end(p);
        raster_idle();
        pb_reset();
    }
    p = pb_begin();
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, 2);
    pb_end(p);
}
// The center at x0's quad as one of the six colors ("v0".."v5"), W, or "?".
static const char *if_which(uint32_t center, uint32_t w)
{
    static const char *const names[6] = {"v0", "v1", "v2", "v3", "v4", "v5"};
    if (center == w) return "W";
    if ((center & 0xff00ffffu) != 0xff0000ffu) return "?";
    const int k = (int)(((center >> 16 & 0xff) * 8 + 127) / 255) - 1;
    return k >= 0 && k < 6 ? names[k] : "?";
}
static void if_fan(int x0) // the volume: an immediate triangle fan of positions alone
{
    const float l = (float)x0, r = (float)(x0 + 16);
    const float corner[4][2] = {{l, 40}, {r, 40}, {r, 56}, {l, 56}};
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLE_FAN);
    for (int v = 0; v < 4; v++)
        p = pb_push4(p, NV097_SET_VERTEX_DATA4F_M, as_word(corner[v][0]), as_word(corner[v][1]), as_word(ID_Z), as_word(1.0f));
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static void imm_fetch(void)
{
    if (!section_begin("imm_fetch")) return;
    if (!gpu_ready("imm_fetch")) { section_end("imm_fetch"); return; }
    gpu_mask();
    group();
    out("-- diffuse left by fetched vertices --");
    uint32_t w[2] = {0, 0};
    for (int fixed = 0; fixed < 2; fixed++) { // W as an array quad shows it
        id_start(fixed);
        id_array(80, 0);
        int drawn, same;
        id_measure(80, &drawn, &w[fixed], &same);
        data("%s W: drawn %d center %08X same %d\r\n", fixed ? "fixed" : "program", drawn, (unsigned)w[fixed], same);
    }
    // 1. paths
    static const int setters[2] = {IF_ARRAYS, IF_ELEMENTS};
    int got_x[2] = {0, 0}, got_w[2] = {0, 0}, got_other[2] = {0, 0};
    for (int fixed = 0; fixed < 2; fixed++)
        for (int s = 0; s < 2; s++)
            for (int reader = 0; reader < IP_READERS && raster_timeouts < 3; reader++) {
                id_start(fixed);
                if_draw(40, setters[s], id_x, 0);
                ip_read(reader);
                int set_drawn, set_same, drawn, same;
                uint32_t set_center, center;
                id_measure(40, &set_drawn, &set_center, &set_same);
                id_measure(80, &drawn, &center, &same);
                data("%s path, set by %s with v3 (drawn %d center %08X), read by %s: drawn %d center %08X same %d\r\n",
                     fixed ? "fixed" : "program", if_names[setters[s]], set_drawn, (unsigned)set_center, ip_readers[reader], drawn,
                     (unsigned)center, same);
                if (center == set_center) got_x[fixed]++;
                else if (center == w[fixed]) got_w[fixed]++;
                else got_other[fixed]++;
                poll_pads();
            }
    out("fetch paths prog: x %d W %d other %d; fixed: x %d W %d other %d", got_x[0], got_w[0], got_other[0], got_x[1], got_w[1],
        got_other[1]);
    // 2. which vertex
    float colors[6][4];
    if_colors(colors);
    const char *which[2][IF_KINDS];
    for (int fixed = 0; fixed < 2; fixed++)
        for (int kind = 0; kind < IF_KINDS; kind++) {
            which[fixed][kind] = "-";
            if (raster_timeouts >= 3) continue;
            id_start(fixed);
            if_draw(40, kind, 0, colors);
            id_array(80, 0);
            int set_drawn, set_same, drawn, same;
            uint32_t set_center, center;
            id_measure(40, &set_drawn, &set_center, &set_same);
            id_measure(80, &drawn, &center, &same);
            which[fixed][kind] = if_which(center, w[fixed]);
            data("%s which vertex, %s (drawn %d center %08X): read drawn %d center %08X same %d = %s\r\n",
                 fixed ? "fixed" : "program", if_names[kind], set_drawn, (unsigned)set_center, drawn, (unsigned)center, same,
                 which[fixed][kind]);
            poll_pads();
        }
    for (int fixed = 0; fixed < 2; fixed++)
        out("which %s: arr %s el %s el2 %s inl %s imm %s", fixed ? "fixed" : "prog", which[fixed][0], which[fixed][1],
            which[fixed][2], which[fixed][3], which[fixed][4]);
    // 3. the title's order
    static const int between[4] = {-1, IF_ARRAYS, IF_ELEMENTS, IF_INLINE};
    static const char *const between_names[4] = {"nothing", "arrays", "elements", "inline"};
    static const float gray[4] = {0.375f, 0.375f, 0.375f, 1.0f};
    int stencil[2][4] = {{0}};
    for (int fixed = 0; fixed < 2; fixed++)
        for (int b = 0; b < 4 && raster_timeouts < 3; b++) {
            id_start(fixed);
            id_immediate(ID_4F);
            if (between[b] >= 0) if_draw(120, between[b], gray, 0);
            is_state(1, 0, 1);
            if_fan(80);
            is_state(0, 1, 0);
            id_array(80, 1); // its own gray where the stencil is 1
            int drawn = 0;
            for (int y = 40; y < 56; y++)
                for (int x = 80; x < 96; x++) drawn += color_at(x, y) == 0xff606060u;
            const uint32_t first = color_at(128, 48);
            data("%s title order, then %s (center %08X), then the volume as an imm fan: stencil 1 at %d of 256\r\n",
                 fixed ? "fixed" : "program", between_names[b], (unsigned)first, drawn);
            stencil[fixed][b] = drawn;
            poll_pads();
        }
    out("title order: %d %d %d %d / %d %d %d %d", stencil[0][0], stencil[0][1], stencil[0][2], stencil[0][3], stencil[1][0],
        stencil[1][1], stencil[1][2], stencil[1][3]);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 0);
    p = id_v3(p, id_white);
    pb_end(p);
    raster_setup(0);
    gpu_unmask();
    section_end("imm_fetch");
}

