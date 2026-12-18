// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Corners behind the eye, and a w-buffer's w at its end. Uses the texture sections' drawing helpers
// (tests/textures/textures.h) and depth_range.h's oe_range. Nothing risky: draws and reads.
//
// w_straddle: triangles reaching behind the eye. Triangles given as a vertex program leaves them, x y in pixels, w as
// is: which pixels each covers, flat white on black, the 256x192 at (16, 16) sampled every 2nd pixel, a bit each.
// A(56,46) B(236,46) C(146,186), w for A B C:
//   control 1 1 1 | C -1 | 4 4 -.25 | .25 .25 -4 | B C -1 | all -1 | C -.001 | C +.001
// w_limit: a 32x32 quad at (64, 64), every corner z 100 and the same w, through the pass-through program onto a
// fixed-point w-buffer (CONTROL0 00110001h, Z24S8 cleared to 123456h), depth ALWAYS with writes, the clip range 0 to
// 16777215 under SET_ZMIN_MAX_CONTROL 1 (cull) and 11h (cull, ZCLAMP_EN). w 16777200 16777214 16777215 16777216
// 16777218 16777472 33554432. Screen lines "w_limit ctl C w W: drawn N z D": N pixels drawn of 1024, D the depth
// stored at (80, 80) (BADBAD where depths are not read from memory).
static void straddle_corner(double x, double y, double w)
{
    tx_vertex_t *v = tx_corner(x, y);
    v->pos[2] = 100;
    v->pos[3] = (float)w;
}
static void w_straddle(void)
{
    if (!tx_begin("w_straddle")) return;
    static const float cases[8][3] = {{1, 1, 1}, {1, 1, -1}, {4, 4, -0.25f}, {0.25f, 0.25f, -4}, {1, -1, -1}, {-1, -1, -1}, {1, 1, -0.001f}, {1, 1, 0.001f}};
    static const char *names[8] = {"control 1 1 1", "C -1", "4 4 -.25", ".25 .25 -4", "B C -1", "all -1", "C -.001", "C +.001"};
    tx_stages(0, 0, 0, 0);
    tx_show(4); // v0, the diffuse color
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_FLAT);
    pb_end(p);
    for (unsigned c = 0; c < 8; c++) {
        tx_clear();
        straddle_corner(56, 46, cases[c][0]);
        straddle_corner(236, 46, cases[c][1]);
        straddle_corner(146, 186, cases[c][2]);
        tx_draw_range(0, 3, NV097_SET_BEGIN_END_OP_TRIANGLES);
        tx_idle();
        tx_n = 0;
        unsigned n = 0, covered = 0;
        for (int y = 16; y < 16 + 192; y += 2)
            for (int x = 16; x < 16 + 256; x += 16) {
                uint8_t bits = 0;
                for (int b = 0; b < 8; b++)
                    if (tx_px(x + b * 2, y) & 0x00ffffff) { bits |= (uint8_t)(1u << b); covered++; }
                tx_bytes[n++] = bits;
            }
        char label[64];
        snprintf(label, sizeof label, "%s: 96 rows of 16 bytes, bit b = x + 2b", names[c]);
        tx_hex(label, tx_bytes, n);
        out("%s: %u of 12288 covered", names[c], covered);
        poll_pads();
    }
    p = pb_begin();
    p = pb_push1(p, NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_SMOOTH);
    pb_end(p);
    tx_end("w_straddle");
}

// The w-buffer's setup for each draw: the surfaces afresh, then CONTROL0's w-buffer.
static void limit_setup(void)
{
    raster_setup(0);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CONTROL0, 0x00110001); // a w-buffer, fixed point
    pb_end(p);
    raster_texturing(TEXTURE_NONE, 0);
    tx_arrays(0);
    tx_program(0xff);
    tx_stages(0, 0, 0, 0);
    tx_show(4); // v0, the diffuse color
    p = pb_begin();
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 1);
    pb_end(p);
    tx_n = 0;
}
static void w_limit(void)
{
    if (!tx_begin("w_limit")) return;
    static const double ws[7] = {16777200, 16777214, 16777215, 16777216, 16777218, 16777472, 33554432};
    static const uint32_t controls[2] = {1, 0x11};
    for (int c = 0; c < 2; c++)
        for (int n = 0; n < 7; n++) {
            limit_setup();
            oe_range(controls[c], 0, 16777215);
            raster_clear(1, 1, 0x123456);
            raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
            for (int k = 0; k < 4; k++) {
                tx_vertex_t *v = tx_corner(64 + (k == 1 || k == 2 ? 32 : 0), 64 + (k >= 2 ? 32 : 0));
                v->pos[2] = 100;
                v->pos[3] = (float)ws[n];
            }
            tx_draw();
            unsigned drawn = 0;
            for (int y = 64; y < 96; y++)
                for (int x = 64; x < 96; x++) drawn += (color_at(x, y) & 0xffffff) != 0;
            out("w_limit ctl %X w %u: drawn %u z %06X", (unsigned)controls[c], (unsigned)ws[n], drawn,
                raster_zeta_in_memory ? (unsigned)zeta_at(80, 80) : 0xbadbadu);
            poll_pads();
        }
    raster_setup(0);
    tx_end("w_limit");
}
