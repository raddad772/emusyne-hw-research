// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Depth ranges: corners at and behind the eye, the depth modes (w-buffer, float depth) and SET_ZMIN_MAX_CONTROL (1D78h)
// at the range's ends, Z24's end under a title's depth past 16777215, and a polygon offset that carries a depth past
// the clip range's ends. main.c runs wcases, zmodes, z24_end, z24_title (depth_range_tests), later off_cal, off_ends,
// off_title2.
// Lines are in probe-data.txt between "#### NAME" and "#### end NAME". Z24 depths are in a Z24S8 buffer: a raw word is
// depth << 8 | stencil.
//
// wcases (tests_w names its section through a variable): per case (w_cases) under control 1 and 101h (w's sign
// ignored), "NAME ignore I: N pixels x X0-X1 y Y0-Y1", the pixels drawn and their bounds, then 10 lines (y 60 to 420 by
// 40) of 15 points (x 40 to 600 by 40), each "RRGGBB/ZZZZZZ": the color, whose red, green and blue are each corner's
// weight, and the depth there (000000/FFFFFF: the clears).
// zmodes: data_words tables ("z24 LABEL n" or "z16 LABEL n", then 8 words a line), each word the raw depth in memory
// (Z16: 16 bits). Per CONTROL0 depth mode ("fixed z", "fixed w", "float z", "float w", w scaled x1000):
// "MODE flats 24", 16x16 quads at 24 chosen z (w for the w modes, z 100) from 0 to 1e20, read at their centers;
// "MODE triangles n", random triangles of harness/vectors.h's "w 1-9" sets (w scaled), read at their points. Then per
// control (1, 0, 10h, 11h, 100h, 101h, 111h), over the buffer's range and under clip 1000-2000:
// "ends control CCC[ clip 1000-2000] 80", 8 flats at the bottom less p and 8 at the top plus p (p 0, .25, .5, .75, 1,
// 2, 16, 5000), then 32 points each of a ramp across the bottom and one across the top (+-32 units); FFFFFFFF where
// nothing drew.
// z24_end, z24_title: a title's movie quad through its own program (see ze_cases) at chosen exact window depths near
// 16777215. One line a draw: "ctl C CASE TEST: drawn N depth D same S": C control 1 or 11h; CASE the depth the program
// makes ("title" the title's constants; "direct": z given through the passthrough program); TEST the clear (FFFFFF00 or
// 80000000) and depth function; N pixels drawn of 256; D the Z24S8 word at the quad's center; S 1 if all 256 hold it
// (-1: read by a search with depth-tested pixels, the center only). z24_end's "title" product is 16777215.576,
// z24_title's (the title's own constant) 16777213.938. The screen line gives the title case under control 1: LESS and
// LEQUAL drawn, and the depth ALWAYS stores.
// off_cal: rasterizer.h's polygon_offset and depth_ends, screen lines only ("| text").
// "F offset Z24 (factor,units/4: flat x y xy): F,U: a b c d ..": per factor F and units U (x4), what the offset added
// to a flat quad, a ramp across, one down (100 a pixel) and one both ways (60 across, 30 down), against the 0,0 case.
// "F Z24 0 -: P:D ..", "F Z24 top +: P:D ..": flat quads at 0 - p and top + p (p 0 to 16), D the depth stored (less
// top), "-" where nothing drew; the same for Z16.
// off_ends: a title blurs its shadow mask with a flat quad at depth 0 under a polygon offset of factor -1.25, units -5,
// which carries it under the clip range's start (see oe_surfaces). One line a draw: "SURFACE ctl C MODE CASE: drawn N
// cols MASK[ depth d0 .. d15]": SURFACE "Z24" and "Z16" over their own ranges, "Z16 clip Z24" (the title's), "Z24 clip
// 1000"; C control 1 or 11h; MODE "test off" (depth test and writes off, as the title) or "always+write" (over a middle
// clear, 800000h or 8000h, with the depth stored in each of the 16 columns at row 8); CASE from oe_cases; N pixels
// drawn of 256; MASK bit x set where column x drew at row 8. Screen lines: the title's blur and fills on its surface,
// per control.
// off_title2: the title's blur on the title's own kind of target: a 128x128 color target (A8R8G8B8, B8 or G8B8) cleared
// by the CPU (the GPU's clear is refused on a B8 target), the Z16 zeta format at offset 0 pitch 2560 ("zeta0", as the
// title) or the probe's zeta buffer, color mask all or blue alone ("mask b", the title's), clip 0..16777215, test and
// writes off, the offset on for fill, line and point. "SURFACE ctl C CASE: before B drawn N outside O": nonzero pixels
// in the 16x16 square before the draw (B, 0 when the clear took) and after it (N), O nonzero pixels of row 38 outside
// it. Screen lines: per surface and control, the six cases' drawn counts (-1: not cleared).

// Corners at and behind the eye: each case's coverage, and at points inside it the color, whose red,
// green and blue are each corner's weight.
static const struct { const char *name; float p[3][4]; int risk; } w_cases[] = {
    {"w 1 1 1", {{100, 100, 1e6f, 1}, {300, 120, 1e6f, 1}, {200, 300, 1e6f, 1}}, 0},
    {"w 1 2 4", {{100, 100, 1e6f, 1}, {300, 120, 2e6f, 2}, {200, 300, 3e6f, 4}}, 0},
    {"w 1 1 -1", {{100, 200, 1e6f, 1}, {300, 220, 1e6f, 1}, {200, 500, 1e6f, -1}}, 0},
    {"w 1 1 -1 above", {{100, 200, 1e6f, 1}, {300, 220, 1e6f, 1}, {200, -500, 1e6f, -1}}, 0},
    {"w 1 -1 -1", {{200, 200, 1e6f, 1}, {300, 400, 1e6f, -1}, {100, 400, 1e6f, -1}}, 0},
    {"w -1 -1 -1", {{100, 100, 1e6f, -1}, {300, 120, 1e6f, -1}, {200, 300, 1e6f, -1}}, 0},
    {"w 0 0 0", {{100, 100, 1e6f, 0}, {300, 120, 1e6f, 0}, {200, 300, 1e6f, 0}}, 0},
    {"w 0 0 1", {{100, 100, 1e6f, 0}, {300, 120, 1e6f, 0}, {200, 300, 1e6f, 1}}, 0},
    {"w 0 1 1", {{100, 100, 1e6f, 0}, {300, 120, 1e6f, 1}, {200, 300, 1e6f, 1}}, 0},
    {"w 0 0 -1", {{100, 200, 1e6f, 0}, {300, 220, 1e6f, 0}, {200, 500, 1e6f, -1}}, 0},
    {"w 0 0 -1 above", {{100, 200, 1e6f, 0}, {300, 220, 1e6f, 0}, {200, -500, 1e6f, -1}}, 0},
    {"w -0 0 1", {{100, 100, 1e6f, -0.0f}, {300, 120, 1e6f, 0}, {200, 300, 1e6f, 1}}, 0},
    {"w 1e-20 1 1", {{100, 100, 1e6f, 1e-20f}, {300, 120, 1e6f, 1}, {200, 300, 1e6f, 1}}, 0},
    {"w 1e20 1 1", {{100, 100, 1e6f, 1e20f}, {300, 120, 1e6f, 1}, {200, 300, 1e6f, 1}}, 0},
    {"x 1e6, w .001", {{-1e6f, 200, 1e6f, 0.001f}, {600, 100, 1e6f, 1}, {600, 400, 1e6f, 1}}, 0},
    {"x -1e6, w -.001", {{-1e6f, 200, 1e6f, -0.001f}, {600, 100, 1e6f, 1}, {600, 400, 1e6f, 1}}, 0},
    {"z past the ends", {{100, 100, -1e6f, 1}, {300, 120, 1e6f, 1}, {200, 300, 3e7f, 1}}, 0},
};
static void tests_w(int risk)
{
    const char *name = risk ? "wcases_risk" : "wcases";
    if (!section_begin(name)) return;
    if (!gpu_ready(name)) { section_end(name); return; } // a GPU that runs, its errors taken here
    gpu_mask();
    for (unsigned c = 0; c < sizeof w_cases / sizeof w_cases[0]; c++) {
        if (w_cases[c].risk != risk) continue;
        for (int ignore = 0; ignore < 2; ignore++) { // SET_ZMIN_MAX_CONTROL 1, and 101h (w's sign ignored)
            raster_setup(0);
            raster_texturing(TEXTURE_NONE, 0);
            uint32_t *p = pb_begin();
            p = pb_push1(p, 0x1d78, ignore ? 0x101 : 1);
            pb_end(p);
            raster_clear(1, 1, 0xffffff);
            raster_begin();
            for (int k = 0; k < 3; k++) {
                const float *v = w_cases[c].p[k];
                raster_vertex(v[0], v[1], v[2], v[3], 0, 0, 0);
                vertex_t *at = &raster_vertices[raster_vertex_count - 1];
                at->pos[0] = v[0]; at->pos[1] = v[1]; at->pos[2] = v[2]; at->pos[3] = v[3];
                at->color[0] = at->color[1] = at->color[2] = 0; at->color[k] = 1.0f;
            }
            raster_draw();
            unsigned covered_count = 0;
            int x0 = 640, x1 = -1, y0 = 480, y1 = -1;
            for (int y = 0; y < SURFACE_H; y++)
                for (int x = 0; x < SURFACE_W; x++)
                    if (raster_color[y * SURFACE_W + x] & 0xffffff) {
                        covered_count++;
                        if (x < x0) x0 = x;
                        if (x > x1) x1 = x;
                        if (y < y0) y0 = y;
                        if (y > y1) y1 = y;
                    }
            data("%s ignore %d: %u pixels x %d-%d y %d-%d\r\n", w_cases[c].name, ignore, covered_count, x0, x1, y0, y1);
            for (int y = 60; y < 440; y += 40) {
                for (int x = 40; x < 640; x += 40)
                    data("%06X/%06X ", (unsigned)(raster_color[y * SURFACE_W + x] & 0xffffff), (unsigned)(raster_zeta_in_memory ? zeta_at(x, y) : 0));
                data("\r\n");
            }
        }
    }
    gpu_unmask();
    section_end(name);
}

// ---------------------------------------------------------------- depth modes
static void zm_points(const char *label, int z16, const uint32_t *words, unsigned n)
{
    char text[48];
    snprintf(text, sizeof text, "%s %s", z16 ? "z16" : "z24", label);
    data_words(text, words, n);
}
static uint32_t zm_raw(int z16, int x, int y)
{
    return z16 ? ((volatile uint16_t *)raster_zeta)[y * SURFACE_W + x] : ((volatile uint32_t *)raster_zeta)[y * SURFACE_W + x];
}
static void tests_zmodes(void)
{
    if (!section_begin("zmodes")) return;
    group();
    out("-- Depth modes: w-buffers, float depths, ends --");
    static const struct { const char *name; uint32_t control; float wscale; } modes[] = {
        {"fixed z", 0x00100001, 1}, {"fixed w", 0x00110001, 1}, {"fixed w x1000", 0x00110001, 1000},
        {"float z", 0x00101001, 1}, {"float w", 0x00111001, 1}, {"float w x1000", 0x00111001, 1000},
    };
    // Flat pieces at chosen z and w.
    static const float values[24] = {0, 1e-30f, 1e-10f, 1e-5f, 0.001f, 0.25f, 0.5f, 0.75f, 1, 1.5f, 1.999f, 2, 3, 100.5f, 511.9f, 512, 1000.9f,
                                     65534.5f, 65535, 65536, 1e6f, 16777215, 1e9f, 1e20f};
    for (int z16 = 0; z16 < 2; z16++)
        for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++) {
            raster_setup(z16);
            raster_texturing(TEXTURE_NONE, 0);
            uint32_t *p = pb_begin();
            p = pb_push1(p, NV097_SET_CONTROL0, modes[m].control);
            *(float *)(p + 1) = 0.0f;
            *(float *)(p + 2) = modes[m].control & 0x1000 ? 1e37f : z16 ? 65535.0f : 16777215.0f;
            pb_push(p, NV097_SET_CLIP_MIN, 2);
            p += 3;
            pb_end(p);
            raster_clear(1, 1, 0xabcd);
            raster_begin();
            for (int k = 0; k < 24; k++) {
                const int x = 8 + k % 12 * 24, y = 8 + k / 12 * 24;
                raster_quad(x, y, x + 16, y + 16, (modes[m].control & 0x10000) ? 100 : values[k], (modes[m].control & 0x10000) ? 100 : values[k], 0,
                            (modes[m].control & 0x10000) ? values[k] : 1, (modes[m].control & 0x10000) ? values[k] : 1, 0, 0, 0, 0, 1.0f);
            }
            // Random triangles of harness/vectors.h's sets, their w scaled.
            const set_t *s = &sets[z16 ? 3 : 1];
            static triangle_t triangles[32];
            rng_state = s->seed;
            for (int k = 0; k < s->count; k++) {
                make_triangle(s, k, &triangles[k]);
                for (int c = 0; c < 3; c++) raster_vertex(triangles[k].v[c].x, triangles[k].v[c].y, triangles[k].v[c].z, triangles[k].v[c].w * modes[m].wscale, 0, 0, 1.0f);
            }
            raster_draw();
            static uint32_t got[32 * 8];
            for (int k = 0; k < 24; k++) got[k] = zm_raw(z16, 8 + k % 12 * 24 + 8, 8 + k / 12 * 24 + 8);
            char label[40];
            snprintf(label, sizeof label, "%s flats", modes[m].name);
            zm_points(label, z16, got, 24);
            unsigned n = 0;
            for (int k = 0; k < s->count; k++)
                for (int i = 0; i < triangles[k].points; i++) got[n++] = zm_raw(z16, triangles[k].px[i], triangles[k].py[i]);
            snprintf(label, sizeof label, "%s triangles", modes[m].name);
            zm_points(label, z16, got, n);
        }
    // The ends of the range under each SET_ZMIN_MAX_CONTROL, flats and a ramp across each end, and a
    // clip range inside the buffer's.
    static const uint32_t controls[7] = {0x1, 0x0, 0x10, 0x11, 0x100, 0x101, 0x111};
    for (int z16 = 0; z16 < 2; z16++)
        for (int c = 0; c < 7; c++)
            for (int inside = 0; inside < 2; inside++) {
                const float top = inside ? 2000.0f : z16 ? 65535.0f : 16777215.0f, bottom = inside ? 1000.0f : 0.0f;
                raster_setup(z16);
                raster_texturing(TEXTURE_NONE, 0);
                uint32_t *p = pb_begin();
                p = pb_push1(p, 0x1d78, controls[c]);
                *(float *)(p + 1) = bottom;
                *(float *)(p + 2) = top;
                pb_push(p, NV097_SET_CLIP_MIN, 2);
                p += 3;
                pb_end(p);
                raster_clear(1, 1, 5);
                raster_begin();
                static const float past[8] = {0, 0.25f, 0.5f, 0.75f, 1, 2, 16, 5000};
                for (int k = 0; k < 8; k++) {
                    raster_flat(8 + k * 20, 8, 24 + k * 20, 24, bottom - past[k], 1.0f);
                    raster_flat(8 + k * 20, 40, 24 + k * 20, 56, top + past[k], 1.0f);
                }
                raster_quad(8, 80, 72, 88, bottom - 32, bottom + 32, 0, 1, 1, 0, 0, 0, 0, 1.0f);
                raster_quad(108, 80, 172, 88, top - 32, top + 32, 0, 1, 1, 0, 0, 0, 0, 1.0f);
                raster_draw();
                uint32_t got[16 + 64];
                for (int k = 0; k < 8; k++) {
                    got[k] = covered(16 + k * 20, 16) ? zm_raw(z16, 16 + k * 20, 16) : 0xffffffffu;
                    got[8 + k] = covered(16 + k * 20, 48) ? zm_raw(z16, 16 + k * 20, 48) : 0xffffffffu;
                }
                for (int k = 0; k < 32; k++) {
                    got[16 + k] = covered(8 + k * 2, 84) ? zm_raw(z16, 8 + k * 2, 84) : 0xffffffffu;
                    got[48 + k] = covered(108 + k * 2, 84) ? zm_raw(z16, 108 + k * 2, 84) : 0xffffffffu;
                }
                char label[40];
                snprintf(label, sizeof label, "ends control %03X%s", (unsigned)controls[c], inside ? " clip 1000-2000" : "");
                zm_points(label, z16, got, 80);
            }
    section_end("zmodes");
}

// ---------------------------------------------------------------- z24_end
// A title clears Z24S8 to FFFFFF00 and draws its movie quad with LESS, depth writes on, clip 0..16777215, through a
// program whose window z is (-v0.z * c98.z) * c58.z, then * RCC(w) + c59.z: c98.z = -5e-05 (float 4.99999987e-05
// negated), c58.z = 335544320000, so the exact product is 16777215.576 (16777216 rounded to nearest, 16777215 toward
// zero). Here the same instructions (DPH x/y/z/w with c96-c99, MUL by c58.xyzz, RCC of oPos.w, MOV oD0 = c191, MAD by
// r1.x + c59.xyzz) draw a 16x16 quad at chosen exact products, and the same quad with z given directly (the probe's
// passthrough program). Each is drawn on a fresh clear: FFFFFF00 with LESS, LEQUAL, EQUAL, GREATER, and 80000000 (a
// lower depth, so a quad that is drawn shows its depth) with LESS, GREATER, ALWAYS; under SET_ZMIN_MAX_CONTROL 1
// (cull near/far, the probe's default) and 11h (clamp). Per draw: pixels drawn of 256, the depth left at the quad's
// center, and whether all 256 depths are that one (in memory; where depths are not in memory, by search, the center
// only).
static const struct { const char *name; float c98z, c58z; } ze_cases[] = {
    {"title", -5e-05f, 335544320000.0f}, {"16777214", -1, 16777214}, {"16777215", -1, 16777215},
    {"16777215.5", -18631, 900.5f}, {"16777215.75", -8191, 2048.25f}, {"16777216", -1, 16777216},
    {"16777216.5", -3, 5592405.5f}, {"16777217", -24929, 673}, {"16777218", -1, 16777218}, {"33554432", -2, 16777216},
    {"direct 16777215", 0, 16777215}, {"direct 16777216", 0, 16777216},
};
static const struct { uint32_t clear, func; const char *name; } ze_tests[] = {
    {0xffffff00u, 0x201, "ffffff less"}, {0xffffff00u, 0x203, "ffffff lequal"}, {0xffffff00u, 0x202, "ffffff equal"},
    {0xffffff00u, 0x204, "ffffff greater"}, {0x80000000u, 0x201, "800000 less"}, {0x80000000u, 0x204, "800000 greater"},
    {0x80000000u, 0x207, "800000 always"},
};
static void ze_program(void)
{
    static vprog_t p;
    p.n = 0;
    const src_t v0 = src(MUX_V, 0, SWZ_XYZW), opos = src(MUX_R, 12, 0x1a); // oPos read back as r12, .xyzz
    vs_emit(&p, MAC_DPH, 0, v0, src(MUX_C, 96, SWZ_XYZW), NONE, 0, 0, 0, 0, 1, 0, 8, 0, 0);  // dph oPos.x, v0, c96
    vs_emit(&p, MAC_DPH, 0, v0, src(MUX_C, 97, SWZ_XYZW), NONE, 0, 0, 0, 0, 1, 0, 4, 0, 0);  // dph oPos.y, v0, c97
    vs_emit(&p, MAC_DPH, 0, v0, src(MUX_C, 98, SWZ_XYZW), NONE, 0, 0, 0, 0, 1, 0, 2, 0, 0);  // dph oPos.z, v0, c98
    vs_emit(&p, MAC_DPH, 0, v0, src(MUX_C, 99, SWZ_XYZW), NONE, 0, 0, 0, 0, 1, 0, 1, 0, 0);  // dph oPos.w, v0, c99
    vs_emit(&p, MAC_MUL, 0, opos, src(MUX_C, 58, 0x1a), NONE, 0, 0, 0, 0, 1, 0, 14, 0, 0);   // mul oPos.xyz, oPos.xyzz, c58.xyzz
    vs_ilu(&p, ILU_RCC, src(MUX_R, 12, SWZ_W), 1, 8);                                         // rcc r1.x, oPos.w
    vs_emit(&p, MAC_MOV, 0, src(MUX_C, 191, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 3, 15, 0, 0); // mov oD0, c191
    vs_emit(&p, MAC_MAD, 0, opos, src(MUX_R, 1, SWZ_X), src(MUX_C, 59, 0x1a), 0, 0, 0, 0, 1, 0, 14, 0, 1); // mad oPos.xyz ...
    upload_program(p.words, p.n);
}
static void ze_passthrough(void)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
    for (unsigned k = 0; k < sizeof passthrough_program / 16; k++)
        p = pb_push4(p, NV097_SET_TRANSFORM_PROGRAM, passthrough_program[k * 4], passthrough_program[k * 4 + 1],
                     passthrough_program[k * 4 + 2], passthrough_program[k * 4 + 3]);
    pb_end(p);
}
static void ze_constants(float c98z, float c58z)
{
    const float rows[4 * 4] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, c98z, 0, 0, 0, 0, 1}; // c96-c99
    const float r58[2 * 4] = {1, 1, c58z, 0, 0, 0, 0, 0};                          // c58, c59
    const float white[4] = {1, 1, 1, 1};                                           // c191
    upload_constants(96, (const uint32_t *)rows, 4);
    upload_constants(58, (const uint32_t *)r58, 2);
    upload_constants(191, (const uint32_t *)white, 1);
}
#define ZE_X 40
#define ZE_Y 40
static void z24_end(void)
{
    if (!section_begin("z24_end")) return;
    if (!gpu_ready("z24_end")) { section_end("z24_end"); return; }
    gpu_mask();
    group();
    out("-- Z24's end: a title's depth past 16777215 --");
    const int n_cases = (int)(sizeof ze_cases / sizeof ze_cases[0]), n_tests = (int)(sizeof ze_tests / sizeof ze_tests[0]);
    static const uint32_t controls[2] = {0x1, 0x11};
    int title_less = -1, title_lequal = -1;
    uint32_t title_depth = 0;
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < n_cases; k++)
            for (int t = 0; t < n_tests && raster_timeouts < 3; t++) {
                const int direct = ze_cases[k].c98z == 0;
                raster_setup(0);
                raster_texturing(TEXTURE_NONE, 0);
                uint32_t *p = pb_begin();
                p = pb_push1(p, 0x1d78, controls[c]);
                p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
                p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, ze_tests[t].clear, 0, 0xf3);
                p = pb_push1(p, NV097_SET_DEPTH_FUNC, ze_tests[t].func);
                p = pb_push1(p, NV097_SET_DEPTH_MASK, 1);
                pb_end(p);
                if (!direct) { ze_constants(ze_cases[k].c98z, ze_cases[k].c58z); ze_program(); }
                raster_begin();
                const double z = direct ? ze_cases[k].c58z : -1.0;
                raster_quad(ZE_X, ZE_Y, ZE_X + 16, ZE_Y + 16, z, z, 0, 1, 1, 0, 0, 0, 0, 1.0f);
                raster_draw();
                int drawn = 0;
                for (int y = ZE_Y; y < ZE_Y + 16; y++)
                    for (int x = ZE_X; x < ZE_X + 16; x++) drawn += (color_at(x, y) & 0xffffff) != 0;
                uint32_t depth;
                int same = 1;
                if (raster_zeta_in_memory) {
                    depth = ((volatile uint32_t *)raster_zeta)[(ZE_Y + 8) * SURFACE_W + ZE_X + 8];
                    for (int y = ZE_Y; y < ZE_Y + 16; y++)
                        for (int x = ZE_X; x < ZE_X + 16; x++) same &= ((volatile uint32_t *)raster_zeta)[y * SURFACE_W + x] == depth;
                } else {
                    if (!direct) ze_passthrough();
                    point_count = 0;
                    add_point(ZE_X + 8, ZE_Y + 8);
                    measure_by_search();
                    depth = point_depth[0] << 8;
                    same = -1;
                }
                data("ctl %X %s %s: drawn %d depth %08X same %d\r\n", (unsigned)controls[c], ze_cases[k].name, ze_tests[t].name, drawn,
                     (unsigned)depth, same);
                if (c == 0 && k == 0 && t == 0) title_less = drawn;
                if (c == 0 && k == 0 && t == 1) title_lequal = drawn;
                if (c == 0 && k == 0 && t == 6) title_depth = depth >> 8;
                poll_pads();
            }
    raster_setup(0); // the passthrough program and SET_ZMIN_MAX_CONTROL 1 again
    out("title path: LESS drew %d, LEQUAL %d of 256; depth %06X", title_less, title_lequal, (unsigned)title_depth);
    gpu_unmask();
    section_end("z24_end");
}


// ---------------------------------------------------------------- z24_title
// z24_end draws the title's path with c58.z = 2^24 x 20000 (335544320000), product 16777215.576. The title's own
// constant is one float below that: 16777215 x 20000 as a float, 335544287232 (529C3FFFh), so its product is
// 16777213.938 (16777213 toward zero, 16777214 to nearest), under the FFFFFF clear. The same draws with that constant,
// and the plain products 16777213 and 16777214 beside it, under SET_ZMIN_MAX_CONTROL 1 and 11h; the same tests and
// records as z24_end.
static const struct { const char *name; float c98z, c58z; } zt_cases[] = {
    {"title", -5e-05f, 335544287232.0f}, {"16777213", -1, 16777213}, {"16777214", -1, 16777214},
};
static void z24_title(void)
{
    if (!section_begin("z24_title")) return;
    if (!gpu_ready("z24_title")) { section_end("z24_title"); return; }
    gpu_mask();
    group();
    out("-- Z24's end, the title's own constant --");
    const int n_cases = (int)(sizeof zt_cases / sizeof zt_cases[0]), n_tests = (int)(sizeof ze_tests / sizeof ze_tests[0]);
    static const uint32_t controls[2] = {0x1, 0x11};
    int title_less = -1, title_lequal = -1;
    uint32_t title_depth = 0;
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < n_cases; k++)
            for (int t = 0; t < n_tests && raster_timeouts < 3; t++) {
                raster_setup(0);
                raster_texturing(TEXTURE_NONE, 0);
                uint32_t *p = pb_begin();
                p = pb_push1(p, 0x1d78, controls[c]);
                p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
                p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, ze_tests[t].clear, 0, 0xf3);
                p = pb_push1(p, NV097_SET_DEPTH_FUNC, ze_tests[t].func);
                p = pb_push1(p, NV097_SET_DEPTH_MASK, 1);
                pb_end(p);
                ze_constants(zt_cases[k].c98z, zt_cases[k].c58z);
                ze_program();
                raster_begin();
                raster_quad(ZE_X, ZE_Y, ZE_X + 16, ZE_Y + 16, -1.0, -1.0, 0, 1, 1, 0, 0, 0, 0, 1.0f);
                raster_draw();
                int drawn = 0;
                for (int y = ZE_Y; y < ZE_Y + 16; y++)
                    for (int x = ZE_X; x < ZE_X + 16; x++) drawn += (color_at(x, y) & 0xffffff) != 0;
                uint32_t depth;
                int same = 1;
                if (raster_zeta_in_memory) {
                    depth = ((volatile uint32_t *)raster_zeta)[(ZE_Y + 8) * SURFACE_W + ZE_X + 8];
                    for (int y = ZE_Y; y < ZE_Y + 16; y++)
                        for (int x = ZE_X; x < ZE_X + 16; x++) same &= ((volatile uint32_t *)raster_zeta)[y * SURFACE_W + x] == depth;
                } else {
                    ze_passthrough();
                    point_count = 0;
                    add_point(ZE_X + 8, ZE_Y + 8);
                    measure_by_search();
                    depth = point_depth[0] << 8;
                    same = -1;
                }
                data("ctl %X %s %s: drawn %d depth %08X same %d\r\n", (unsigned)controls[c], zt_cases[k].name, ze_tests[t].name, drawn,
                     (unsigned)depth, same);
                if (c == 0 && k == 0 && t == 0) title_less = drawn;
                if (c == 0 && k == 0 && t == 1) title_lequal = drawn;
                if (c == 0 && k == 0 && t == 6) title_depth = depth >> 8;
                poll_pads();
            }
    raster_setup(0); // the passthrough program and SET_ZMIN_MAX_CONTROL 1 again
    out("title: LESS drew %d, LEQUAL %d of 256; depth %06X", title_less, title_lequal, (unsigned)title_depth);
    gpu_unmask();
    section_end("z24_title");
}


// ---------------------------------------------------------------- off_cal
static void off_cal(void)
{
    if (!section_begin("off_cal")) return;
    if (!gpu_ready("off_cal")) { section_end("off_cal"); return; }
    gpu_mask();
    group();
    out("-- F: polygon offset inside the range; flat quads past its ends --");
    polygon_offset(0);
    polygon_offset(1);
    group();
    depth_ends(0);
    depth_ends(1);
    raster_setup(0);
    gpu_unmask();
    section_end("off_cal");
}

// ---------------------------------------------------------------- off_ends
// A title blurs its shadow mask with a flat quad at depth 0 into a B8 target over a Z16 zeta format with clip
// 0..16777215, depth test and writes off, and the polygon offset its shadow draws use still on: factor -1.25, units -5,
// fill, line and point. The offset carries the quad's depth to -5 units, under the clip range's start; a renderer that
// culls it there never draws the blur and the title loses its shadows, which it has on the console. Its other quads
// under the same offset sit at 16777215, the clip range's end, and draw.
// Each case: a 16x16 quad, flat or a ramp across (depth z0 at its left edge, z1 at its right), the offset on (fill; the
// title's cases fill, line and point) with a factor and units, on a fresh clear. Two depth modes: the test off with
// writes off (as the title), pixels drawn alone; the test ALWAYS with writes on over a middle clear, pixels drawn and the
// depth each of the 16 columns stored at row 8 (what clamping or wrapping left). Four surfaces: Z24 and Z16 at their own
// ranges, Z16 under clip 0..16777215 (the title's), and Z24 under clip 1000..16776215 (a range inside the buffer's, so a
// clamp to the clip range shows apart from one to the buffer's).
typedef struct { const char *name; int z16; double lo, hi; } oe_surface_t;
static const oe_surface_t oe_surfaces[] = {
    {"Z24", 0, 0, 16777215}, {"Z16", 1, 0, 65535}, {"Z16 clip Z24", 1, 0, 16777215}, {"Z24 clip 1000", 0, 1000, 16776215},
};
// end: depths from the clip range's start (0) or its end (1); dz: the flat depth's distance from that end (a ramp: of its
// end at that end of the range); ramp: the depth across the quad's 16 pixels (100 a pixel); game: the title's enables.
typedef struct { const char *name; int end; double dz, ramp; float factor, units; int game; } oe_case_t;
static const oe_case_t oe_cases[] = {
    {"lo", 0, 0, 0, 0, 0, 0},
    {"lo game -1.25 -5", 0, 0, 0, -1.25f, -5, 1}, // the title's blur
    {"lo -1", 0, 0, 0, 0, -1, 0},
    {"lo -0.25", 0, 0, 0, 0, -0.25f, 0},
    {"lo+4 -5", 0, 4, 0, 0, -5, 0},
    {"lo+8 -5", 0, 8, 0, 0, -5, 0},
    {"lo-1", 0, -1, 0, 0, 0, 0},
    {"lo-1 +5", 0, -1, 0, 0, 5, 0},
    {"lo-16 +32", 0, -16, 0, 0, 32, 0},
    {"hi", 1, 0, 0, 0, 0, 0},
    {"hi game -1.25 -5", 1, 0, 0, -1.25f, -5, 1}, // the title's fills
    {"hi +5", 1, 0, 0, 0, 5, 0},
    {"hi-4 +5", 1, -4, 0, 0, 5, 0},
    {"hi+1", 1, 1, 0, 0, 0, 0},
    {"hi+1 -5", 1, 1, 0, 0, -5, 0},
    {"ramp lo factor -1", 0, 0, 1600, -1, 0, 0},
    {"ramp lo units -100", 0, 0, 1600, 0, -100, 0},
    {"ramp hi factor +1", 1, 0, 1600, 1, 0, 0},
};
#define OE_X 40
#define OE_Y 40
static void oe_offset(int fill, int lines_points, float factor, float units)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, 0x0330, lines_points);
    p = pb_push1(p, 0x0334, lines_points);
    p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, fill);
    *(float *)(p + 1) = factor;
    *(float *)(p + 2) = units;
    pb_push(p, 0x0384, 2);
    p += 3;
    pb_end(p);
}
static void oe_range(uint32_t control, double lo, double hi)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, 0x1d78, control);
    *(float *)(p + 1) = (float)lo;
    *(float *)(p + 2) = (float)hi;
    pb_push(p, NV097_SET_CLIP_MIN, 2);
    p += 3;
    pb_end(p);
}
// The case's results: a line of data, and (in the screen's summary) the pixels drawn. Returns pixels drawn.
static int oe_case(const oe_surface_t *s, uint32_t control, int write, const oe_case_t *c)
{
    const int z16 = s->z16;
    raster_setup(z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, z16 ? 0x8000 : 0x800000);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, write);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, write);
    pb_end(p);
    oe_range(control, s->lo, s->hi);
    oe_offset(1, c->game, c->factor, c->units);
    const double at = c->end ? s->hi + c->dz : s->lo + c->dz;
    const double z0 = c->end ? at - c->ramp : at, z1 = c->end ? at : at + c->ramp;
    raster_begin();
    raster_quad(OE_X, OE_Y, OE_X + 16, OE_Y + 16, z0, z1, 0, 1, 1, 0, 0, 0, 0, 1.0f);
    raster_draw();
    // What it drew, before anything else draws.
    int drawn = 0;
    uint32_t columns = 0;
    for (int y = OE_Y; y < OE_Y + 16; y++)
        for (int x = OE_X; x < OE_X + 16; x++) drawn += (color_at(x, y) & 0xffffff) != 0;
    for (int x = 0; x < 16; x++) columns |= (uint32_t)((color_at(OE_X + x, OE_Y + 8) & 0xffffff) != 0) << x;
    // The state back to the buffer's whole range, culled outside, no offset: the search (for depths not in memory) draws
    // flat quads inside it.
    oe_offset(0, 0, 0, 0);
    oe_range(1, 0, z16 ? 65535.0 : 16777215.0);
    p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 1);
    pb_end(p);
    char line[400];
    int used = snprintf(line, sizeof line, "%s ctl %X %s %s: drawn %d cols %04X", s->name, (unsigned)control,
                        write ? "always+write" : "test off", c->name, drawn, (unsigned)columns);
    if (write) {
        point_count = 0;
        for (int x = 0; x < 16; x++) add_point(OE_X + x, OE_Y + 8);
        measure();
        used += snprintf(line + used, sizeof line - (size_t)used, " depth");
        for (int x = 0; x < 16 && used < (int)sizeof line - 12; x++)
            used += snprintf(line + used, sizeof line - (size_t)used, " %u", (unsigned)point_depth[x]);
    }
    data("%s\r\n", line);
    poll_pads();
    return drawn;
}
static void oe_run(const char *section, const uint32_t *controls, int n_controls)
{
    if (!section_begin(section)) return;
    if (!gpu_ready(section)) { section_end(section); return; }
    gpu_mask();
    group();
    out("-- %s: a polygon offset past the clip range's ends --", section);
    const int n_surfaces = (int)(sizeof oe_surfaces / sizeof oe_surfaces[0]), n_cases = (int)(sizeof oe_cases / sizeof oe_cases[0]);
    int blur[4] = {-1, -1, -1, -1}, fills[4] = {-1, -1, -1, -1}; // the title's surface, test off, per control
    for (int k = 0; k < n_controls; k++)
        for (int s = 0; s < n_surfaces; s++)
            for (int write = 0; write < 2; write++)
                for (int c = 0; c < n_cases && raster_timeouts < 3; c++) {
                    const int drawn = oe_case(&oe_surfaces[s], controls[k], write, &oe_cases[c]);
                    if (s == 2 && !write && c == 1 && k < 4) blur[k] = drawn;
                    if (s == 2 && !write && c == 10 && k < 4) fills[k] = drawn;
                }
    raster_setup(0); // SET_ZMIN_MAX_CONTROL 1, the range and no offset again
    for (int k = 0; k < n_controls && k < 4; k++)
        out("ctl %X: the title's blur drew %d, its fills %d of 256", (unsigned)controls[k], blur[k], fills[k]);
    gpu_unmask();
    section_end(section);
}
static void off_ends(void)
{
    static const uint32_t controls[2] = {0x1, 0x11};
    oe_run("off_ends", controls, 2);
}


// ---------------------------------------------------------------- off_title2
// The blur of off_ends on the title's own kinds of target: B8, a zeta at offset 0, the blue-only color mask.
typedef struct { const char *name; double z; float factor, units; } ot_case_t;
static const ot_case_t ot_cases[] = {
    {"lo", 0, 0, 0},
    {"lo game -1.25 -5", 0, -1.25f, -5}, // the blur
    {"lo -1", 0, 0, -1},
    {"lo-1", -1, 0, 0},
    {"hi game -1.25 -5", 16777215, -1.25f, -5}, // its fills
    {"hi +5", 16777215, 0, 5},
};
#define OT_X 40
#define OT_Y 40
#define OT_SIZE 128

typedef struct {
    const char *name;
    int bytes;       // color bytes a pixel: 1 B8, 2 G8B8, 4 A8R8G8B8
    int zeta0;       // zeta offset 0 pitch 2560 (else the probe's zeta buffer)
    uint32_t mask;   // SET_COLOR_MASK
} ot2_surface_t;
static const ot2_surface_t ot2_surfaces[] = {
    {"argb zeta0", 4, 1, 0x01010101},          // a 32-bit target: the control case
    {"argb zeta0 mask b", 4, 1, 0x00000001},   // the title's mask on a 32-bit target
    {"b8 zeta0 mask b", 1, 1, 0x00000001},     // the title's draw
    {"b8 zeta0", 1, 1, 0x01010101},
    {"b8 zeta", 1, 0, 0x00000001},
    {"g8b8 zeta0", 2, 1, 0x01010101},
};
static uint32_t ot2_at(int bytes, int x, int y)
{
    if (bytes == 1) return ((volatile uint8_t *)raster_color)[y * OT_SIZE + x];
    if (bytes == 2) return ((volatile uint16_t *)raster_color)[y * OT_SIZE + x];
    return ((volatile uint32_t *)raster_color)[y * OT_SIZE + x] & 0xffffff;
}
static int ot2_square(int bytes)
{
    int n = 0;
    for (int y = OT_Y; y < OT_Y + 16; y++)
        for (int x = OT_X; x < OT_X + 16; x++) n += ot2_at(bytes, x, y) != 0;
    return n;
}
static int ot2_case(const ot2_surface_t *s, uint32_t control, const ot_case_t *c)
{
    raster_setup(1);
    raster_texturing(TEXTURE_NONE, 0);
    // The CPU clears the target's whole 128x128 at its widest (32-bit) size.
    volatile uint32_t *color = (volatile uint32_t *)raster_color;
    for (int k = 0; k < OT_SIZE * OT_SIZE; k++) color[k] = 0;
    __asm__ __volatile__("sfence");
    const int before = ot2_square(s->bytes);
    const uint32_t format = s->bytes == 1 ? 0x9u : s->bytes == 2 ? 0xAu : 0x8u;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, OT_SIZE << 16, OT_SIZE << 16);
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, format | 0x10u | 0x100u);
    const uint32_t color_pitch = OT_SIZE * (uint32_t)s->bytes, zeta_pitch = s->zeta0 ? 2560 : OT_SIZE * 2;
    p = pb_push1(p, NV097_SET_SURFACE_PITCH, color_pitch | zeta_pitch << 16);
    p = pb_push2(p, NV097_SET_SURFACE_COLOR_OFFSET, raster_color_p, s->zeta0 ? 0 : raster_zeta_p);
    p = pb_push1(p, NV097_SET_CONTROL0, 0x00100001);
    p = pb_push1(p, NV097_SET_COLOR_MASK, s->mask);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, 0);
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 0);
    pb_end(p);
    oe_range(control, 0, 16777215);
    oe_offset(1, 1, c->factor, c->units);
    raster_begin();
    raster_quad(OT_X, OT_Y, OT_X + 16, OT_Y + 16, c->z, c->z, 0, 1, 1, 0, 0, 0, 0, 1.0f);
    raster_draw();
    const int drawn = ot2_square(s->bytes);
    int outside = 0;
    for (int x = 0; x < OT_SIZE; x++) outside += ot2_at(s->bytes, x, OT_Y - 2) != 0;
    oe_offset(0, 0, 0, 0);
    p = pb_begin();
    p = pb_push1(p, NV097_SET_COLOR_MASK, 0x01010101);
    pb_end(p);
    raster_setup(1);
    data("%s ctl %X %s: before %d drawn %d outside %d\r\n", s->name, (unsigned)control, c->name, before, drawn, outside);
    poll_pads();
    return before ? -1 : drawn;
}
static void off_title2(void)
{
    if (!section_begin("off_title2")) return;
    if (!gpu_ready("off_title2")) { section_end("off_title2"); return; }
    gpu_mask();
    static const uint32_t controls[] = {1, 0x11};
    enum { SURFACES = sizeof ot2_surfaces / sizeof *ot2_surfaces, CASES = sizeof ot_cases / sizeof *ot_cases };
    int drawn[SURFACES][2][CASES];
    for (int k = 0; k < SURFACES; k++)
        for (int n = 0; n < 2; n++)
            for (int c = 0; c < CASES; c++) drawn[k][n][c] = ot2_case(&ot2_surfaces[k], controls[n], &ot_cases[c]);
    out("-- off_title2: drawn of 256 (-1 not cleared) --");
    out("cases lo, lo game, lo -1, lo-1, hi game, hi +5");
    for (int k = 0; k < SURFACES; k++)
        for (int n = 0; n < 2; n++)
            out("%s ctl %X: %d %d %d %d %d %d", ot2_surfaces[k].name, (unsigned)controls[n], drawn[k][n][0],
                drawn[k][n][1], drawn[k][n][2], drawn[k][n][3], drawn[k][n][4], drawn[k][n][5]);
    raster_setup(0);
    gpu_unmask();
    section_end("off_title2");
}


static void depth_range_tests(void)
{
    tests_w(0);
    tests_zmodes();
    z24_end();
    z24_title();
}
