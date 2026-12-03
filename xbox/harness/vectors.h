// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The rasterizer sections' random triangles and what each reading of the rasterizer predicts for them. sets[] names
// each set (seed, count, depth format, z and w ranges); make_triangle() rebuilds a set's triangle k from its seed (the
// same seed gives the same triangles, so a tool off the console can rebuild them), with the pixels well inside it it
// is read at; predict() gives the depth a reading (corners as is, snapped to 1/16 three ways, or shifted 1/32) puts at
// a pixel's center. Used by tests/raster/rasterizer.h and depth_range.h.
#include <math.h>
#include <stdint.h>

typedef struct { double x, y, z, w; } corner_t;
typedef struct { corner_t v[3]; int px[8], py[8], points; } triangle_t;

static uint32_t rng_state;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}
// [low, high) in 1/1024 steps: exact in a float for every value the probe uses.
static double rng_range(double low, double high)
{
    const uint32_t steps = (uint32_t)((high - low) * 1024.0);
    return low + (double)(rng() % steps) / 1024.0;
}

static double grid(double v, int how) // 0 as is, 1 toward zero, 2 down, 3 nearest, to 1/16
{
    const double s = v * 16.0;
    switch (how) {
        case 1: return (s < 0 ? -floor(-s) : floor(s)) / 16.0;
        case 2: return floor(s) / 16.0;
        case 3: return floor(s + 0.5) / 16.0;
        default: return v;
    }
}

// The depth plane through the corners, its corners moved to the grid `how`, at (x, y).
static double plane_at(const triangle_t *t, int how, double x, double y)
{
    const double x0 = grid(t->v[0].x, how), y0 = grid(t->v[0].y, how), z0 = t->v[0].z;
    const double x1 = grid(t->v[1].x, how) - x0, y1 = grid(t->v[1].y, how) - y0, z1 = t->v[1].z - z0;
    const double x2 = grid(t->v[2].x, how) - x0, y2 = grid(t->v[2].y, how) - y0, z2 = t->v[2].z - z0;
    const double det = x1 * y2 - x2 * y1;
    const double a = (z1 * y2 - z2 * y1) / det, b = (x1 * z2 - x2 * z1) / det;
    return z0 + a * (x - x0) + b * (y - y0);
}

enum { READ_ORIGINAL, READ_TRUNC, READ_FLOOR, READ_NEAREST, READ_PLUS32, READ_MINUS32, READ_COUNT };
static const char *const reading_names[READ_COUNT] = {"corners as is ", "to 1/16, to 0 ", "to 1/16, down ",
                                                      "to 1/16, near ", "as is, +1/32  ", "as is, -1/32  "};
static double predict(const triangle_t *t, int reading, int px, int py)
{
    const double x = px + 0.5, y = py + 0.5;
    switch (reading) {
        case READ_TRUNC: return plane_at(t, 1, x, y);
        case READ_FLOOR: return plane_at(t, 2, x, y);
        case READ_NEAREST: return plane_at(t, 3, x, y);
        case READ_PLUS32: return plane_at(t, 0, x + 1.0 / 32.0, y + 1.0 / 32.0);
        case READ_MINUS32: return plane_at(t, 0, x - 1.0 / 32.0, y - 1.0 / 32.0);
        default: return plane_at(t, 0, x, y);
    }
}

// Is the pixel's whole square, with a pixel to spare, inside the triangle?
static int well_inside(const triangle_t *t, int px, int py)
{
    double area = 0;
    for (int e = 0; e < 3; e++) {
        const corner_t *a = &t->v[e], *b = &t->v[(e + 1) % 3], *c = &t->v[(e + 2) % 3];
        const double side = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
        const double here = (b->x - a->x) * (py + 0.5 - a->y) - (b->y - a->y) * (px + 0.5 - a->x);
        const double length = fabs(b->x - a->x) + fabs(b->y - a->y);
        if (side == 0 || here / side < 0 || fabs(here) < 1.5 * length) return 0;
        area = side;
    }
    return area != 0;
}

typedef struct {
    const char *name;
    uint32_t seed;
    int count;                           // triangles
    int z16;                             // the depth format
    int big;                             // corners well outside the surface, one triangle at a time
    double z_low, z_high, w_low, w_high; // z in depth units
} set_t;
// Cells of 80x120 (small) so triangles don't overlap; a big one has the surface to itself.
#define CELL_W 80
#define CELL_H 120
static const set_t sets[] = {
    {"Z24 w=1", 0x1234567, 32, 0, 0, 4000000, 4060000, 1, 1},
    {"Z24 w 1-9", 0x2345671, 32, 0, 0, 4000000, 4060000, 1, 9},
    {"Z16 w=1", 0x3456712, 32, 1, 0, 8000, 20000, 1, 1},
    {"Z16 w 1-9", 0x4567123, 32, 1, 0, 8000, 20000, 1, 9},
    {"Z24 big", 0x5671234, 16, 0, 1, 4000000, 5000000, 1, 1},
};
#define SET_COUNT ((int)(sizeof sets / sizeof sets[0]))

static void make_triangle(const set_t *s, int index, triangle_t *t)
{
    const double left = s->big ? 0 : (index % 8) * CELL_W, top = s->big ? 0 : (index / 8) * CELL_H;
    for (;;) {
        for (int k = 0; k < 3; k++) {
            corner_t *c = &t->v[k];
            if (s->big) {
                c->x = rng_range(-900, 1500);
                c->y = rng_range(-900, 1300);
            } else {
                c->x = rng_range(left + 2, left + CELL_W - 2);
                c->y = rng_range(top + 2, top + CELL_H - 2);
            }
            c->z = floor(rng_range(s->z_low, s->z_high));
            c->w = s->w_high > s->w_low ? rng_range(s->w_low, s->w_high) : s->w_low;
        }
        t->points = 0;
        for (int tries = 0; tries < 64 && t->points < (s->big ? 8 : 4); tries++) {
            const int px = (int)left + (int)(rng() % (s->big ? 640 : CELL_W));
            const int py = (int)top + (int)(rng() % (s->big ? 480 : CELL_H));
            if (!well_inside(t, px, py)) continue;
            t->px[t->points] = px;
            t->py[t->points] = py;
            t->points++;
        }
        if (t->points == (s->big ? 8 : 4)) return;
    }
}

