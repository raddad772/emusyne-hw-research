// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// w_straddle: triangles reaching behind the eye. Triangles given as a vertex program leaves them, x y in pixels, w as
// is: which pixels each covers, flat white on black, the 256x192 at (16, 16) sampled every 2nd pixel, a bit each.
// A(56,46) B(236,46) C(146,186), w for A B C:
//   control 1 1 1 | C -1 | 4 4 -.25 | .25 .25 -4 | B C -1 | all -1 | C -.001 | C +.001
// Uses the texture sections' drawing helpers (tests/textures/textures.h). Nothing risky: draws and reads.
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
