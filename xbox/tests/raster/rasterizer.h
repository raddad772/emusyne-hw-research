// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The rasterizer (harness/raster.h draws and reads back): which pixels an edge covers, where depths and texture
// coordinates are taken from, how a depth is rounded, whether w moves a depth, and how a quad is split. Parts A-F,
// each run as its own section; F's polygon_offset and depth_ends here run as off_cal (depth_range.h).
// Every section prints screen lines only, which probe-data.txt holds as "| text" between "#### NAME" and
// "#### end NAME"; a long line goes on in indented "|     " lines.
//
// r15_edges (A): "A100 left to K  right from K  top to K  bottom from K" (and A400): a rectangle's edge at
// 0.5 + k/256 of pixel 100 (400), k -48 to 47; the last k at which a left (top) edge still covers the pixel, the first
// at which a right (bottom) edge does; "(uneven)" if coverage changes more than once along k. "A negative x -63.5 +
// d/64: d:N ..": a slanted edge whose first corner is left of the surface, N of 64 pixel centers covered. "A 2 samples
// (...): X0 X1", "A 4 samples (...): X0 X1 Y0 Y1": on a multisampled surface, the last k/32 a left (top) edge in
// pixel 20 can be at and still cover each sample.
// r15_depths (C, B): "C Z24 1000+k/16: ..": flat quads at depth 1000 + k/16 (k 0-17), the stored depth less 1000,
// then the first pixel of a 64-pixel ramp from 1000 to 1001 from which it stores 1001 (64: none). "Z24 x 4096/px: ..":
// a 64-pixel ramp moved n/64 pixel (n 0-19), the depth 20 pixels in less the depth expected there at pixel centers
// (also along y, with w 2 to 8, and in Z16). "B SET: N depths; ...": random triangles (harness/vectors.h's sets), then
// one line per way of placing the corners (as given, moved to the 1/16 grid toward zero, down or to nearest, as given
// +-1/32 pixel): how many depths equal the plane through them floored, how many rounded, the mean and worst error in
// depth units; "depths #HASH" (and how many depths a search with depth-tested pixels confirms); "e*100:" two depths a
// triangle, the error against the corners as given in hundredths of a unit.
// r15_w (D): "D equal: CASE P/N": 32 triangles drawn at w 1, then the same corners at other w with the depth test at
// EQUAL: P pixels passed of N drawn. "Z24 slope 37,23: equal P lequal Q of N": a slanted rectangle drawn whole, then as
// four triangles meeting at a point inside it, the pixels of the second drawing that pass EQUAL and LEQUAL.
// r15_textures (E): "linear x: ..": a 1:1 texture moved n/32 pixel (n 0-33), the red (green for y) of the fifth pixel,
// the share of the odd texel before it, for linear and swizzled layouts, w 4 and nearest filtering. "n 0-31: ..": the
// texture moved n/256 texel, red = the next texel's share (the filter's steps). "c .5 lin: P:R,G ..": a 16x16 cell
// with its corners at x.c, red and green at the diagonal pixels P -1 to 16. "all: x .. y ..": a font glyph through a
// title's font filter state and parts of it: red along row 365 and green down column 491, 16 times the texel column
// (row less 40) sampled, less a half texel where the filter blends two ("-" where nothing drew).
// r15_quads (F): "F quad, corner white: center W:S ..", "F quad strip, ...": a 32x32 quad with corner W white and the
// others black, S the shade at pixel (116, 116): which diagonal the quad is split along.

// ---------------------------------------------------------------- A: coverage
// A rectangle's edge at 0.5 + k/256 of pixel 100 (or 400), k -48 to 47: the last k that covers the
// pixel (left, top), or the first that does (right, bottom).
static void coverage_edges(int at)
{
    static const char *const names[4] = {"left", "right", "top", "bottom"};
    line_start("");
    for (int side = 0; side < 4; side++) {
        raster_clear(1, 1, 0xffff);
        raster_begin();
        for (int k = -48; k < 48; k++) {
            const double edge = at + 0.5 + k / 256.0, row = 8 + (k + 48) * 4;
            switch (side) {
                case 0: raster_flat(edge, row, at + 20, row + 3, 100, 1.0f); break;
                case 1: raster_flat(at - 20, row, edge, row + 3, 100, 1.0f); break;
                case 2: raster_flat(row + 100, edge, row + 103, at + 20, 100, 1.0f); break;
                default: raster_flat(row + 100, at - 20, row + 103, edge, 100, 1.0f); break;
            }
        }
        raster_draw();
        int last = -99, first = 99, changes = 0, before = -1;
        for (int k = -48; k < 48; k++) {
            const int row = 8 + (k + 48) * 4 + 1;
            const int in = side < 2 ? covered(at, row) : covered(row + 100, at);
            if (in) { last = k; if (first == 99) first = k; }
            if (before >= 0 && in != before) changes++;
            before = in;
        }
        line_add("   ", "%s%s %s %d%s", side ? "  " : "", names[side], side & 1 ? "from" : "to", side & 1 ? first : last,
                 changes == 1 ? "" : " (uneven)");
    }
    char text[COLS + 1];
    snprintf(text, sizeof text, "A%d %s", at, line_text);
    line_used = 0;
    out("%s", text);
}
// A slanted edge through the centers of pixels (n, 100 + n), its first corner left of the surface at
// x = -63.5 + d: how many of 64 centers it covers. d within a sixteenth tells which way a negative
// position goes to the grid.
static void coverage_negative(void)
{
    static const int steps[] = {-4, -2, -1, 0, 1, 2, 4}; // 1/64 pixel
    raster_clear(1, 1, 0xffff);
    line_start("A negative x -63.5 + d/64:");
    for (unsigned k = 0; k < sizeof steps / sizeof steps[0]; k++) {
        raster_clear(1, 1, 0xffff);
        raster_begin();
        raster_vertex(-63.5 + steps[k] / 64.0, 36.5, 100, 1, 0, 0, 1.0f);
        raster_vertex(300, 36.5, 100, 1, 0, 0, 1.0f);
        raster_vertex(64.5, 164.5, 100, 1, 0, 0, 1.0f);
        raster_draw();
        int count = 0;
        for (int n = 0; n < 64; n++) count += covered(n, 100 + n);
        line_add("   ", " %d:%d", steps[k], count);
    }
    line_flush();
}

// ---------------------------------------------------------------- B: where depths are taken from
// A 64-pixel ramp whose corners move right (or down) by n/64 pixel with their depths unchanged: the
// depth 20 pixels in, less what it is at n = 0 for a ramp taken at pixel centers.
static void depth_shift(const char *label, int z16, int down, double base, double per_pixel, double w0, double w1)
{
    raster_setup(z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, z16 ? 0xffff : 0xffffff);
    raster_begin();
    point_count = 0;
    for (int n = 0; n < 20; n++) {
        const double from = 100 + n / 64.0, row = 8 + n * 6;
        if (down) raster_quad(row, from, row + 4, from + 64, base, base + 64 * per_pixel, 1, w0, w1, 0, 0, 0, 0, 1.0f);
        else raster_quad(from, row, from + 64, row + 4, base, base + 64 * per_pixel, 0, w0, w1, 0, 0, 0, 0, 1.0f);
        if (down) add_point((int)row + 1, 120); else add_point(120, (int)row + 1);
    }
    raster_draw();
    measure();
    const double expected = base + per_pixel * 20.5;
    line_start(label);
    for (int n = 0; n < 20; n++) line_add("   ", " %d", (int)point_depth[n] - (int)expected);
    line_flush();
}

// Triangles at random positions: each reading of the rasterizer against the depths drawn.
static void depth_set(int index)
{
    const set_t *s = &sets[index];
    static triangle_t triangles[32];
    static uint32_t measured[32][8];
    rng_state = s->seed;
    for (int k = 0; k < s->count; k++) make_triangle(s, k, &triangles[k]);
    raster_setup(s->z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    for (int first = 0; first < s->count; first += s->big ? 1 : s->count) {
        raster_clear(1, 1, s->z16 ? 0xffff : 0xffffff);
        raster_begin();
        point_count = 0;
        for (int k = first; k < s->count && k < first + (s->big ? 1 : s->count); k++) {
            for (int c = 0; c < 3; c++)
                raster_vertex(triangles[k].v[c].x, triangles[k].v[c].y, triangles[k].v[c].z, triangles[k].v[c].w, 0, 0, 1.0f);
            for (int i = 0; i < triangles[k].points; i++) add_point(triangles[k].px[i], triangles[k].py[i]);
        }
        raster_draw();
        measure();
        int at = 0;
        for (int k = first; k < s->count && k < first + (s->big ? 1 : s->count); k++)
            for (int i = 0; i < triangles[k].points; i++) measured[k][i] = point_depth[at++];
    }
    int agree = -1;
    if (index == 0 && raster_zeta_in_memory) {
        measure_by_search();
        agree = 0;
        for (int k = 0, at = 0; k < s->count; k++)
            for (int i = 0; i < triangles[k].points; i++) agree += measured[k][i] == point_depth[at++];
    }
    group();
    int total = 0;
    for (int k = 0; k < s->count; k++) total += triangles[k].points;
    out("B %s: %d depths; exact if floored, if rounded; error", s->name, total);
    for (int reading = 0; reading < READ_COUNT; reading++) {
        int floored = 0, rounded = 0;
        double sum = 0, worst = 0;
        for (int k = 0; k < s->count; k++)
            for (int i = 0; i < triangles[k].points; i++) {
                const double p = predict(&triangles[k], reading, triangles[k].px[i], triangles[k].py[i]);
                const double error = (double)measured[k][i] - p;
                floored += measured[k][i] == (uint32_t)floor(p);
                rounded += measured[k][i] == (uint32_t)floor(p + 0.5);
                sum += error;
                if (fabs(error) > worst) worst = fabs(error);
            }
        char mean[16], most[16];
        out(" %s %3d %3d  mean %s worst %s", reading_names[reading], floored, rounded,
            hundredths(sum / total, mean), hundredths(worst, most));
    }
    // The errors against the corners as they are, hundredths, two depths a triangle.
    uint32_t sum = 0;
    for (int k = 0; k < s->count; k++)
        for (int i = 0; i < triangles[k].points; i++) sum = sum * 31 + measured[k][i];
    if (agree >= 0) out(" depths #%04X; %d the same by search", (unsigned)(sum & 0xffff), agree);
    else out(" depths #%04X", (unsigned)(sum & 0xffff));
    line_start(" e*100:");
    for (int k = 0; k < s->count; k++)
        for (int i = 0; i < 2; i++) {
            const double e = (double)measured[k][i] - predict(&triangles[k], READ_ORIGINAL, triangles[k].px[i], triangles[k].py[i]);
            line_add(" ", " %d", (int)(e * 100.0 + (e < 0 ? -0.5 : 0.5)));
        }
    line_flush();
}

// ---------------------------------------------------------------- C: rounding to the buffer
static void depth_rounding(int z16)
{
    raster_setup(z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, z16 ? 0xffff : 0xffffff);
    raster_begin();
    point_count = 0;
    for (int k = 0; k < 18; k++) {
        raster_flat(8 + k * 8, 8, 14 + k * 8, 14, 1000 + k / 16.0, 1.0f);
        add_point(10 + k * 8, 10);
    }
    // One step of depth over 64 pixels: the pixel where it changes.
    raster_quad(100, 40, 164, 44, 1000, 1001, 0, 1, 1, 0, 0, 0, 0, 1.0f);
    for (int x = 100; x < 164; x++) add_point(x, 41);
    raster_draw();
    measure();
    line_start(z16 ? "C Z16 1000+k/16:" : "C Z24 1000+k/16:");
    for (int k = 0; k < 18; k++) line_add("   ", " %d", (int)point_depth[k] - 1000);
    line_flush();
    int step = 64;
    for (int x = 63; x >= 0; x--) if ((int)point_depth[18 + x] >= 1001) step = x; else break;
    out("   1000 to 1001 over 64 pixels: 1001 from pixel %d, first %d", step, (int)point_depth[18]);
}

// ---------------------------------------------------------------- D: does w move a depth?
// Thirty-two triangles at w 1, then the same corners at other w with the depth test at EQUAL: how
// many of their pixels pass. The second is the depths' spread when they are drawn over instead.
static void depth_equal(void)
{
    static const struct { const char *name; double w[3]; } cases[] = {
        {"same", {1, 1, 1}}, {"w 4", {4, 4, 4}}, {"w 1 2 3", {1, 2, 3}}, {"w 1 9 70", {1, 9, 70}},
        {"w .01 5 5", {0.01, 5, 5}}, {"w 1e6", {1e6, 1e6, 1e6}}, {"w 0", {0, 0, 0}},
    };
    const set_t *s = &sets[0];
    static triangle_t triangles[32];
    rng_state = s->seed;
    for (int k = 0; k < s->count; k++) make_triangle(s, k, &triangles[k]);
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    line_start("D equal:");
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        raster_texturing(TEXTURE_NONE, 0);
        raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
        raster_clear(1, 1, 0xffffff);
        raster_begin();
        for (int k = 0; k < s->count; k++)
            for (int i = 0; i < 3; i++)
                raster_vertex(triangles[k].v[i].x, triangles[k].v[i].y, triangles[k].v[i].z, 1, 0, 0, 0.5f);
        raster_draw();
        raster_texturing(CONSTANT_WHITE, 0);
        raster_depth(NV097_SET_DEPTH_FUNC_V_EQUAL, 0);
        raster_begin();
        for (int k = 0; k < s->count; k++)
            for (int i = 0; i < 3; i++)
                raster_vertex(triangles[k].v[i].x, triangles[k].v[i].y, triangles[k].v[i].z, cases[c].w[i], 0, 0, 1.0f);
        raster_draw();
        int drawn = 0, passed = 0;
        for (int y = 0; y < SURFACE_H; y++)
            for (int x = 0; x < SURFACE_W; x++) {
                const uint32_t shade = color_at(x, y) & 0xff;
                drawn += shade > 0x40;
                passed += shade > 0xc0;
            }
        line_add("   ", "  %s %d/%d", cases[c].name, passed, drawn);
        poll_pads();
    }
    line_flush();
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
}

// A rectangle at a slant to the depth axis, drawn whole and then cut at a corner inside it into four
// triangles whose corners lie in its plane (to a depth unit): how many pixels of the second drawing
// pass EQUAL and LEQUAL, and the depths' differences at points.
static void depth_other_triangles(const char *label, int z16, double across, double down)
{
    const double x0 = 100.3, y0 = 60.7, x1 = 420.6, y1 = 380.2, xm = 233.4, ym = 177.9, base = z16 ? 9000 : 4000000;
    const double cx[5] = {x0, x1, x1, x0, xm}, cy[5] = {y0, y0, y1, y1, ym};
    int passed[2] = {0, 0}, drawn = 0;
    raster_setup(z16);
    for (int test = 0; test < 2; test++) {
        raster_texturing(TEXTURE_NONE, 0);
        raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
        raster_clear(1, 1, z16 ? 0xffff : 0xffffff);
        raster_begin();
        static const int whole[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) {
            const int c = whole[k];
            raster_vertex(cx[c], cy[c], base + across * (cx[c] - x0) + down * (cy[c] - y0), 1, 0, 0, 0.5f);
        }
        raster_draw();
        raster_texturing(CONSTANT_WHITE, 0);
        raster_depth(test ? NV097_SET_DEPTH_FUNC_V_LEQUAL : NV097_SET_DEPTH_FUNC_V_EQUAL, 0);
        raster_begin();
        for (int k = 0; k < 12; k++) {
            const int c = k % 3 == 2 ? 4 : (k / 3 + k % 3) % 4;
            raster_vertex(cx[c], cy[c], base + across * (cx[c] - x0) + down * (cy[c] - y0), 1, 0, 0, 0.5f);
        }
        raster_draw();
        drawn = 0;
        for (int y = 60; y < 384; y++)
            for (int x = 98; x < 424; x++) {
                const uint32_t shade = color_at(x, y) & 0xff;
                drawn += shade > 0x40;
                passed[test] += shade > 0xc0;
            }
    }
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    out("%s equal %d lequal %d of %d", label, passed[0], passed[1], drawn);
}

// ---------------------------------------------------------------- E: where a texture is taken from
// The filter's own steps: a rectangle whose corners stay on whole pixels, its texture moved by n/256
// texel, n = 0-32 and near the half: red is the share of the next (odd) texel.
static void texture_fine(const char *label, int first, int step)
{
    raster_setup(0);
    raster_texturing(TEXTURE_LINEAR_LAYOUT, 1);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, 0xffffff);
    raster_begin();
    for (int k = 0; k < 32; k++) {
        const double u = (first + k * step) / 256.0, y = 8 + k * 12;
        raster_quad(100, y, 116, y + 8, 100, 100, 0, 1, 1, u, 0, 16 + u, 8, 1.0f);
    }
    raster_draw();
    line_start(label);
    for (int k = 0; k < 32; k++) line_add("   ", " %u", (unsigned)(color_at(104, 8 + k * 12 + 3) >> 16 & 0xff));
    line_flush();
}

// A 1:1 rectangle of a texture whose red is 0 in even columns and 255 in odd ones (green, rows),
// moved by n/32 pixel: red at the fifth pixel is how much of the odd column before it the filter took.
static void texture_shift(const char *label, int layout, int smooth, int down, double w)
{
    const double unit = layout == TEXTURE_SWIZZLED ? 1.0 / 64.0 : 1.0;
    raster_setup(0);
    raster_texturing(layout, smooth);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, 0xffffff);
    raster_begin();
    for (int n = 0; n < 34; n++) {
        const double along = 100 + n / 32.0, across = (n % 17) * 18 + 8, bank = n / 17;
        if (down) raster_quad(across + bank * 310, along, across + bank * 310 + 16, along + 16, 100, 100, 0, w, w, 0, 0, 16 * unit, 16 * unit, 1.0f);
        else raster_quad(along + bank * 100, across, along + bank * 100 + 16, across + 16, 100, 100, 0, w, w, 0, 0, 16 * unit, 16 * unit, 1.0f);
    }
    raster_draw();
    line_start(label);
    for (int n = 0; n < 34; n++) {
        const int across = (n % 17) * 18 + 8, bank = n / 17;
        const uint32_t pixel = down ? color_at(across + bank * 310 + 5, 104) : color_at(104 + bank * 100, across + 5);
        line_add("   ", " %u", (unsigned)(down ? pixel >> 8 & 0xff : pixel >> 16 & 0xff));
    }
    line_flush();
}
// A glyph cell, as a title's text draws it: 16x16 of the atlas from texel 16, its corners at x.5, so
// the first pixel's center is the cell's edge. Red and green of the first pixels and the last.
static void texture_glyph(const char *label, int layout, double corner)
{
    const double unit = layout == TEXTURE_SWIZZLED ? 1.0 / 64.0 : 1.0;
    raster_setup(0);
    raster_texturing(layout, 1);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, 0xffffff);
    raster_begin();
    raster_quad(100 + corner, 100 + corner, 116 + corner, 116 + corner, 100, 100, 0, 1, 1, 16 * unit, 16 * unit, 32 * unit, 32 * unit, 1.0f);
    raster_draw();
    line_start(label);
    static const int at[] = {99, 100, 101, 102, 114, 115, 116};
    for (unsigned k = 0; k < sizeof at / sizeof at[0]; k++) {
        const uint32_t pixel = color_at(at[k], at[k]);
        line_add("   ", " %d:%u,%u", at[k] - 100, (unsigned)(pixel >> 16 & 0xff), (unsigned)(pixel >> 8 & 0xff));
    }
    line_flush();
}

// A 13x14 cell 1:1 from a paletted texture, a fan of four corners at 485.5, 358.5 with texels 3-16 across
// and 42-56 down, through a font's filter state (trilinear, LOD bias -4, anisotropy) and parts of it.
// The texture's red is 16 times its column (from 0), green 16 times its row less 40: the value over 16
// is the texel position sampled, less a half if the filter blends two.
static void font_glyph(const char *label, uint32_t filter, uint32_t control0, double corner, int brief)
{
    raster_setup(0);
    raster_font_texture(filter, control0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, 0xffffff);
    raster_begin();
    const double x0 = 485 + corner, y0 = 358 + corner, x1 = x0 + 13, y1 = y0 + 14, t = 1.0 / 128.0;
    raster_vertex(x0, y0, 0, 1, 3 * t, 42 * t, 1.0f);
    raster_vertex(x1, y0, 0, 1, 16 * t, 42 * t, 1.0f);
    raster_vertex(x1, y1, 0, 1, 16 * t, 56 * t, 1.0f);
    raster_vertex(x0, y1, 0, 1, 3 * t, 56 * t, 1.0f);
    raster_draw_as(NV097_SET_BEGIN_END_OP_TRIANGLE_FAN);
    line_start(label);
    line_add("   ", " x");
    for (int x = 484; x <= 499; x += brief && x > 485 && x < 497 ? 11 : 1) {
        const uint32_t pixel = color_at(x, 365);
        if (pixel >> 24) line_add("   ", " %u", (unsigned)(pixel >> 16 & 0xff)); else line_add("   ", " -");
    }
    line_add("   ", "  y");
    for (int y = 357; y <= 373; y += brief && y > 358 && y < 371 ? 12 : 1) {
        const uint32_t pixel = color_at(491, y);
        if (pixel >> 24) line_add("   ", " %u", (unsigned)(pixel >> 8 & 0xff)); else line_add("   ", " -");
    }
    line_flush();
}
static void font_tests(void)
{
    font_glyph("all:", 0x02063c01, 0x4003fff0, 0.5, 0);
    font_glyph("no aniso:", 0x02063c01, 0x4003ffc0, 0.5, 1);
    font_glyph("no LOD bias:", 0x02062000, 0x4003fff0, 0.5, 1);
    font_glyph("bilinear:", 0x02022000, 0x4003ffc0, 0.5, 1);
    font_glyph("nearest:", 0x01012000, 0x4003ffc0, 0.5, 1);
    font_glyph("at .53125:", 0x02063c01, 0x4003fff0, 0.53125, 1);
    font_glyph("at .46875:", 0x02063c01, 0x4003fff0, 0.46875, 1);
    font_glyph("at 0:", 0x02063c01, 0x4003fff0, 0, 1);
    font_glyph("at .03125:", 0x02063c01, 0x4003fff0, 0.03125, 1);
}


// ---------------------------------------------------------------- F: other rules of the rasterizer
// Polygon offset: a flat rectangle and ramps (across, down and both) at depth 100000 or so, drawn with
// SET_POLYGON_OFFSET_FACTOR and _UNITS; what the offset added.
static void raster_offset(int on, float factor, float units)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, on);
    *(float *)(p + 1) = factor;
    *(float *)(p + 2) = units;
    pb_push(p, 0x384, 2);
    p += 3;
    pb_end(p);
}
static void polygon_offset(int z16)
{
    static const struct { float factor, units; } cases[] = {
        {0, 0}, {0, 0.25f}, {0, 0.5f}, {0, 1}, {0, 1.5f}, {0, 8}, {0, -1}, {0, -0.5f}, {1, 0}, {0.5f, 0}, {2, 0}, {-1, 0}, {1, 8},
    };
    const double base = z16 ? 10000 : 100000;
    raster_setup(z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    raster_clear(1, 1, z16 ? 0xffff : 0xffffff);
    point_count = 0;
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const double y = 8 + c * 34;
        raster_offset(1, cases[c].factor, cases[c].units);
        raster_begin();
        raster_flat(8, y, 40, y + 32, base, 1.0f);
        raster_quad(108, y, 140, y + 32, base, base + 32 * 100, 0, 1, 1, 0, 0, 0, 0, 1.0f);
        raster_quad(208, y, 240, y + 32, base, base + 32 * 100, 1, 1, 1, 0, 0, 0, 0, 1.0f);
        // 60 a pixel across and 30 down
        raster_vertex(308, y, base, 1, 0, 0, 1.0f);
        raster_vertex(340, y, base + 32 * 60, 1, 0, 0, 1.0f);
        raster_vertex(308, y + 32, base + 32 * 30, 1, 0, 0, 1.0f);
        raster_draw();
        add_point(16, (int)y + 8);
        add_point(116, (int)y + 8);
        add_point(216, (int)y + 8);
        add_point(316, (int)y + 8);
    }
    raster_offset(0, 0, 0);
    measure();
    line_start(z16 ? "F offset Z16 (factor,units/4: flat x y xy):" : "F offset Z24 (factor,units/4: flat x y xy):");
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        const uint32_t *d = &point_depth[c * 4], *first = &point_depth[0];
        line_add(" ", "  %d,%d: %d %d %d %d", (int)(cases[c].factor * 4), (int)(cases[c].units * 4), (int)d[0] - (int)first[0],
                 (int)d[1] - (int)first[1], (int)d[2] - (int)first[2], (int)d[3] - (int)first[3]);
    }
    line_flush();
}

// Flat rectangles past the ends of the depth range: drawn, and with what depth.
static void depth_ends(int z16)
{
    static const double past[] = {0, 0.25, 0.5, 0.75, 1, 1.25, 2, 16};
    const double top = z16 ? 65535.0 : 16777215.0;
    raster_setup(z16);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    for (int end = 0; end < 2; end++) {
        raster_texturing(TEXTURE_NONE, 0);
        raster_clear(1, 1, 1000);
        raster_begin();
        point_count = 0;
        for (int k = 0; k < 8; k++) {
            const double z = end ? top + past[k] : -past[k];
            raster_flat(8 + k * 20, 8, 24 + k * 20, 24, z, 1.0f);
            add_point(16 + k * 20, 16);
        }
        raster_draw();
        int drawn[8];
        for (int k = 0; k < 8; k++) drawn[k] = covered(16 + k * 20, 16);
        measure();
        char label[40];
        snprintf(label, sizeof label, "F %s %s:", z16 ? "Z16" : "Z24", end ? "top +" : "0 -");
        line_start(label);
        for (int k = 0; k < 8; k++) {
            const int hundred = (int)(past[k] * 100);
            if (drawn[k]) line_add("   ", "  %d.%02d:%d", hundred / 100, hundred % 100, end ? (int)point_depth[k] - (int)top : (int)point_depth[k]);
            else line_add("   ", "  %d.%02d:-", hundred / 100, hundred % 100);
        }
        line_flush();
    }
}

// A multisampled surface, 160x120 pixels of 2 (CENTER_CORNER_2) or 4 (SQUARE_OFFSET_4) samples: the
// last sixteenth a left (top) edge can be at in pixel 20 and still cover each of its samples.
static void coverage_samples(int mode)
{
    const int wide = 2, tall = mode == 2 ? 2 : 1;
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, 160 << 16, 120 << 16);
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, 0x128u | (uint32_t)mode << 12);
    p = pb_push1(p, 0x1d7c, 0xffff0001); // multisampling on, every sample
    pb_end(p);
    line_start(mode == 2 ? "A 4 samples (last edge k/32 covering x0 x1 y0 y1):" : "A 2 samples (last edge k/32 covering x0 x1):");
    int last[4] = {-99, -99, -99, -99};
    for (int down = 0; down < tall; down++) {
        p = pb_begin();
        p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, 159 << 16, 119 << 16);
        p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0xffffff00, 0, 0xf3);
        pb_end(p);
        raster_begin();
        for (int k = 0; k < 34; k++) {
            const double edge = 20 + k / 32.0, row = 4 + k * 3;
            if (down) raster_flat(row, edge, row + 2, 40, 100, 1.0f);
            else raster_flat(edge, row, 40, row + 2, 100, 1.0f);
        }
        raster_draw();
        for (int k = 0; k < 34; k++)
            for (int sample = 0; sample < 2; sample++) {
                const int row = 4 + k * 3;
                const int in = down ? covered(row * wide, 20 * tall + sample) : covered(20 * wide + sample, row * tall);
                if (in) last[down * 2 + sample] = k;
            }
    }
    for (int k = 0; k < tall * 2; k++) line_add("   ", " %d", last[k]);
    line_flush();
    p = pb_begin();
    p = pb_push1(p, 0x1d7c, 0xffff0000);
    pb_end(p);
}

// How a quad is split: one corner white, the pixel a third in from the corner across.
static void quad_split(void)
{
    static const double cx[4] = {0, 32, 32, 0}, cy[4] = {0, 0, 32, 32};
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    for (int strip = 0; strip < 2; strip++) {
        line_start(strip ? "F quad strip, corner white: center" : "F quad, corner white: center");
        for (int white = 0; white < 4; white++) {
            raster_clear(1, 1, 0xffffff);
            raster_begin();
            for (int k = 0; k < 4; k++) {
                const int c = strip && k >= 2 ? 5 - k : k;
                raster_vertex(100 + cx[c], 100 + cy[c], 100, 1, 0, 0, c == white ? 1.0f : 0.0f);
            }
            __asm__ __volatile__("sfence");
            uint32_t *p = pb_begin();
            p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
            p = pb_push1(p, NV097_SET_BEGIN_END, strip ? NV097_SET_BEGIN_END_OP_QUAD_STRIP : NV097_SET_BEGIN_END_OP_QUADS);
            p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, 3u << 24);
            p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
            pb_end(p);
            raster_idle();
            pb_reset();
            line_add("   ", " %d:%u", white, (unsigned)(color_at(116, 116) & 0xff));
        }
        line_flush();
    }
}


// ---------------------------------------------------------------- the rasterizer sections (A-F)
// Each part its own section, after graphics_start; F's polygon offset and depth ends run as off_cal. Their lines are
// screen lines only.
static int r15_begin(const char *name)
{
    if (!section_begin(name)) return 0;
    if (!gpu_ready(name)) { section_end(name); return 0; }
    gpu_mask();
    return 1;
}
static void r15_end(const char *name)
{
    raster_setup(0);
    gpu_unmask();
    section_end(name);
}
static void r15_tests(void)
{
    if (r15_begin("r15_edges")) {
        group();
        out("-- A: the edge at .5 + k/256 of a pixel: it is covered --");
        raster_setup(0);
        raster_texturing(TEXTURE_NONE, 0);
        raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
        coverage_edges(100);
        coverage_edges(400);
        coverage_negative();
        coverage_samples(1);
        coverage_samples(2);
        r15_end("r15_edges");
    }
    if (r15_begin("r15_depths")) {
        group();
        out("-- C: depths between two steps --");
        depth_rounding(0);
        depth_rounding(1);
        group();
        out("-- B: a ramp moved n/64 pixel, n = 0-19: depth change --");
        depth_shift("Z24 x 4096/px:", 0, 0, 4000000, 4096, 1, 1);
        depth_shift("Z24 y 4096/px:", 0, 1, 4000000, 4096, 1, 1);
        depth_shift("Z24 x w 2-8:", 0, 0, 4000000, 4096, 2, 8);
        group();
        depth_shift("Z16 x 256/px:", 1, 0, 4000, 256, 1, 1);
        depth_shift("Z16 x 256/px w 2-8:", 1, 0, 4000, 256, 2, 8);
        depth_shift("Z16 y 256/px w 2-8:", 1, 1, 4000, 256, 2, 8);
        for (int k = 0; k < SET_COUNT; k++) depth_set(k);
        r15_end("r15_depths");
    }
    if (r15_begin("r15_w")) {
        group();
        out("-- D: the same corners at another w: depths equal --");
        depth_equal();
        group();
        out("-- D: one plane drawn with other triangles --");
        depth_other_triangles("Z24 slope 37,23:", 0, 37, 23);
        depth_other_triangles("Z24 slope .4,.3:", 0, 0.4, 0.3);
        depth_other_triangles("Z16 slope 20,12:", 1, 20, 12);
        depth_other_triangles("Z16 slope .4,.3:", 1, 0.4, 0.3);
        r15_end("r15_w");
    }
    if (r15_begin("r15_textures")) {
        group();
        out("-- E: 1:1 texture moved n/32 pixel: the texel before --");
        texture_shift("linear x:", TEXTURE_LINEAR_LAYOUT, 1, 0, 1);
        texture_shift("linear y:", TEXTURE_LINEAR_LAYOUT, 1, 1, 1);
        group();
        texture_shift("swizzled x:", TEXTURE_SWIZZLED, 1, 0, 1);
        texture_shift("swizzled x w 4:", TEXTURE_SWIZZLED, 1, 0, 4);
        group();
        texture_shift("nearest x:", TEXTURE_LINEAR_LAYOUT, 0, 0, 1);
        texture_shift("nearest swizzled y:", TEXTURE_SWIZZLED, 0, 1, 1);
        group();
        out("-- E: the filter's steps: texture moved n/256 texel --");
        texture_fine("n 0-31:", 0, 1);
        texture_fine("n 112-143:", 112, 1);
        texture_fine("n 0-248 by 8:", 0, 8);
        group();
        out("-- E: a 16x16 cell 1:1, its corners at x.c; pixel:red,green --");
        texture_glyph("c .5      lin:", TEXTURE_LINEAR_LAYOUT, 0.5);
        texture_glyph("c .5      swz:", TEXTURE_SWIZZLED, 0.5);
        texture_glyph("c .53125  swz:", TEXTURE_SWIZZLED, 0.53125);
        texture_glyph("c .03125  swz:", TEXTURE_SWIZZLED, 0.03125);
        texture_glyph("c 0       swz:", TEXTURE_SWIZZLED, 0.0);
        group();
        out("-- E: does filter state move the sample? (texel*16) --");
        font_tests();
        r15_end("r15_textures");
    }
    if (r15_begin("r15_quads")) {
        group();
        quad_split();
        r15_end("r15_quads");
    }
}

