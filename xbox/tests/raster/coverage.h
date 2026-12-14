// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Which pixels a shared triangle edge covers, and whether one plane drawn twice ties in depth. Uses the texture
// sections' drawing helpers (tests/textures/textures.h). Nothing risky: draws and reads.
//
//   fill_rule   Two triangles sharing an edge: A adds red 40h, B green 40h (blend ONE, ONE), flat. Edges vertical,
//               horizontal, 1:1 both ways, steep 4:1 and shallow 1:4, the shared edge moved across a pixel in 17 steps
//               of 1/16 (-8..+8 from x.0 or y.0), each with both windings. Counted in a band of pixels around the
//               edge's middle: A only, B only, both (covered twice) and neither (a gap), and the same for the pixels
//               whose centres the CPU finds exactly on the edge. Lines: "dir wN o/16: A B X G on: A B X G", dir one of
//               vert horz d+1 d-1 steep (4:1) shal (1:4). The "on:" split depends on the CPU's double arithmetic as
//               well as the GPU; the first four counts are the GPU's alone.
//   depth_tie   A sloped plane (Z24) drawn once with depth writes, then again in red with depth writes off and each
//               test (LESS LEQUAL EQUAL GEQUAL GREATER), by the same two triangles, the same with each one's vertices
//               rotated, and by the quad's other diagonal: how many of the 128x64 pixels pass.
static void edge_vertex(double x, double y, float r, float g)
{
    tx_vertex_t *v = tx_corner(x, y);
    v->d0[0] = r;
    v->d0[1] = g;
    v->d0[2] = 0;
    v->d0[3] = 1;
}

// One case: the shared edge P0-P1 and the two apexes, A's on one side and B's on the other.
static void fill_case(const char *name, double p0x, double p0y, double p1x, double p1y, double ax, double ay,
                      double bx, double by, int wind)
{
    tx_clear();
    if (wind) {
        edge_vertex(p0x, p0y, 0.25f, 0); edge_vertex(p1x, p1y, 0.25f, 0); edge_vertex(ax, ay, 0.25f, 0);
        edge_vertex(p0x, p0y, 0, 0.25f); edge_vertex(bx, by, 0, 0.25f); edge_vertex(p1x, p1y, 0, 0.25f);
    } else {
        edge_vertex(p1x, p1y, 0.25f, 0); edge_vertex(p0x, p0y, 0.25f, 0); edge_vertex(ax, ay, 0.25f, 0);
        edge_vertex(p1x, p1y, 0, 0.25f); edge_vertex(bx, by, 0, 0.25f); edge_vertex(p0x, p0y, 0, 0.25f);
    }
    tx_draw_range(0, 6, NV097_SET_BEGIN_END_OP_TRIANGLES);
    tx_idle();
    tx_n = 0;
    // The band: pixels whose centre (x + .5, y + .5) is within 1.5 pixels of the edge's line, along its middle 70%.
    const double dx = p1x - p0x, dy = p1y - p0y, len = sqrt(dx * dx + dy * dy);
    unsigned only_a = 0, only_b = 0, both = 0, gap = 0, on_a = 0, on_b = 0, on_both = 0, on_gap = 0;
    const int x0 = (int)fmin(p0x, p1x) - 3, x1 = (int)fmax(p0x, p1x) + 3;
    const int y0 = (int)fmin(p0y, p1y) - 3, y1 = (int)fmax(p0y, p1y) + 3;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const double cx = x + 0.5 - p0x, cy = y + 0.5 - p0y;
            const double t = (cx * dx + cy * dy) / (len * len), dist = (cx * dy - cy * dx) / len;
            if (t < 0.15 || t > 0.85 || fabs(dist) > 1.5) continue;
            const uint32_t c = tx_px(x, y);
            const int a = ((c >> 16) & 0xff) >= 0x20, b = ((c >> 8) & 0xff) >= 0x20;
            const int on = fabs(dist) < 1e-9;
            if (a && b) { both++; on_both += on; }
            else if (a) { only_a++; on_a += on; }
            else if (b) { only_b++; on_b += on; }
            else { gap++; on_gap += on; }
        }
    out("%s: A%u B%u X%u G%u on: A%u B%u X%u G%u", name, only_a, only_b, both, gap, on_a, on_b, on_both, on_gap);
}

static void fill_rule(void)
{
    if (!tx_begin("fill_rule")) return;
    tx_stages(0, 0, 0, 0);
    tx_show(4); // v0, the diffuse color
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_FLAT);
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_SFACTOR, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_DFACTOR, 1);
    p = pb_push1(p, NV097_SET_BLEND_EQUATION, 0x8006); // FUNC_ADD
    pb_end(p);
    // A 48-pixel edge through (64, 64) in each direction; o/16 moves it across the pixel grid.
    static const struct { const char *name; double ex, ey, nx, ny; } dirs[6] = {
        {"vert", 0, 1, 1, 0}, {"horz", 1, 0, 0, 1}, {"d+1", 1, 1, 1, -1},
        {"d-1", 1, -1, 1, 1}, {"steep", 1, 4, 4, -1}, {"shal", 4, 1, 1, -4}};
    for (int d = 0; d < 6; d++) {
        const double el = sqrt(dirs[d].ex * dirs[d].ex + dirs[d].ey * dirs[d].ey);
        const double ux = dirs[d].ex / el, uy = dirs[d].ey / el; // along the edge
        const double nl = sqrt(dirs[d].nx * dirs[d].nx + dirs[d].ny * dirs[d].ny);
        const double vx = dirs[d].nx / nl, vy = dirs[d].ny / nl; // across it
        for (int wind = 0; wind < 2; wind++)
            for (int o = -8; o <= 8; o++) {
                // Moved across along x (or y for the horizontal and shallow ones) by o/16, so the edge's
                // points stay on the 1/16 grid where the direction allows.
                const int by_y = d == 1 || d == 5;
                const double mx = by_y ? 0 : o / 16.0, my = by_y ? o / 16.0 : 0;
                const double cx = 64 + mx, cy = 64 + my;
                char name[64];
                snprintf(name, sizeof name, "%s w%d %+d/16", dirs[d].name, wind, o);
                fill_case(name, cx - ux * 24, cy - uy * 24, cx + ux * 24, cy + uy * 24, cx - vx * 20, cy - vy * 20,
                          cx + vx * 20, cy + vy * 20, wind);
                poll_pads();
            }
    }
    p = pb_begin();
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 0);
    p = pb_push1(p, NV097_SET_SHADE_MODEL, NV097_SET_SHADE_MODEL_SMOOTH);
    pb_end(p);
    tx_end("fill_rule");
}

// The plane's corners: x 64..192, y 64..128, z rising along both (Z24 units, not whole).
static void tie_vertex(double x, double y, float r)
{
    tx_vertex_t *v = tx_corner(x, y);
    v->pos[2] = (float)(1000003.7 + (x - 64) * 31337.31 + (y - 64) * 17171.17);
    v->d0[0] = r; v->d0[1] = 1 - r; v->d0[2] = 0; v->d0[3] = 1;
}
static void tie_quad(int how, float r)
{
    const double X0 = 64, X1 = 192, Y0 = 64, Y1 = 128;
    switch (how) {
    case 0: // diagonal (X0,Y0)-(X1,Y1)
        tie_vertex(X0, Y0, r); tie_vertex(X1, Y0, r); tie_vertex(X1, Y1, r);
        tie_vertex(X0, Y0, r); tie_vertex(X1, Y1, r); tie_vertex(X0, Y1, r);
        break;
    case 1: // the same triangles, each one's vertices rotated
        tie_vertex(X1, Y0, r); tie_vertex(X1, Y1, r); tie_vertex(X0, Y0, r);
        tie_vertex(X1, Y1, r); tie_vertex(X0, Y1, r); tie_vertex(X0, Y0, r);
        break;
    default: // the other diagonal (X1,Y0)-(X0,Y1)
        tie_vertex(X0, Y0, r); tie_vertex(X1, Y0, r); tie_vertex(X0, Y1, r);
        tie_vertex(X1, Y0, r); tie_vertex(X1, Y1, r); tie_vertex(X0, Y1, r);
        break;
    }
    tx_draw_range(0, 6, NV097_SET_BEGIN_END_OP_TRIANGLES);
    tx_idle();
    tx_n = 0;
}

static void depth_tie(void)
{
    if (!tx_begin("depth_tie")) return;
    tx_stages(0, 0, 0, 0);
    tx_show(4);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 1);
    pb_end(p);
    static const struct { const char *name; int func; } tests[5] = {
        {"LESS", 0x201}, {"LEQUAL", 0x203}, {"EQUAL", 0x202}, {"GEQUAL", 0x206}, {"GREATER", 0x204}};
    static const char *hows[3] = {"same", "rotated", "other diagonal"};
    for (int how = 0; how < 3; how++)
        for (int t = 0; t < 5; t++) {
            raster_clear(1, 1, 0xffffff);
            raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
            tie_quad(0, 0); // green, writes depth
            raster_depth(tests[t].func, 0);
            tie_quad(how, 1); // red where the test passes
            unsigned pass = 0, drawn = 0;
            for (int y = 64; y < 128; y++)
                for (int x = 64; x < 192; x++) {
                    const uint32_t c = tx_px(x, y);
                    if (c & 0x00ffff00) drawn++;
                    if (((c >> 16) & 0xff) >= 0x80) pass++;
                }
            out("%s %s: %u of %u pass", hows[how], tests[t].name, pass, drawn);
            poll_pads();
        }
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 0);
    p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 0);
    pb_end(p);
    tx_end("depth_tie");
}
