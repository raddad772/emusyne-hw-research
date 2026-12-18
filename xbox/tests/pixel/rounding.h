// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// cmb_round: where the pixel pipeline rounds to 8 bits: after a texture filter, after each general combiner stage
// (the x/2 output mapping among them), and down a chain of 2:1 shrinks, each level drawn from the one before. Made-up
// textures only (tx_rng, from tx_begin's seed). Uses the texture sections' drawing helpers (tests/textures/textures.h).
// Nothing risky: draws and reads.
//
// Values are in 255ths (a texel byte). Each case is counted against four rules, each applied after the filter and
// after every stage (a stage's output clamped to 1 first):
//   kept   nothing rounded on the way; the output rounded half up (the cases are made so it is whole where it matters)
//   up     rounded to a whole 255th, halves up
//   cut    cut to a whole 255th
//   even   rounded to a whole 255th, halves to even
// Screen and data: "CASE: kept K up U cut C even E of N", then "CASE: RGB N" and the output bytes (96 a line).
//
// box     A 64x64 linear A8R8G8B8 texture of 6-bit texels (each channel 0-63), bilinear at the corner four texels
//         share (texel coordinates 2i + 1, 2j + 1: weights exactly 1/4), one 4x4 cell a sample (tx_cell), 1024
//         samples: the filter's output is the sum s of the four texels over 4, in quarters. "box sums: RGB 3072": s.
//           box x1           T0 straight to the final combiner: s/4, rounded somewhere
//           box x4           stage 0 T0 times 1, output times 4: s if the filter keeps its quarters
//           box x/2 x4 x2    stage 0 T0 x/2, stage 1 times 4, stage 2 times 2: s if nothing is rounded
// stage   A 256x1 linear texture, texel n = (n, 255 - n, 167n + 89 mod 256), nearest at the texel centers (inputs
//         exact), one cell a texel.
//           stage x/2 x2         stage 0 x/2, stage 1 times 2: n if nothing is rounded
//           stage x/2^3 x4 x2    stages 0-2 x/2, stage 3 times 4, stage 4 times 2: n if nothing is rounded
// chain   A 256x256 linear texture of random texels shrunk 2:1 eight times, to 1x1, bilinear at the corner four texels
//         share, T0 straight to the final combiner. Each level is drawn at the surface's corner and copied by the CPU
//         into a texture of its own, which the next level is drawn from. "cells": each pixel its own 1x1 quad with
//         constant coordinates (weights exact); "quad": one quad a level, the coordinates interpolated to the same
//         places. Data per level N (128 to 1): "chain V N: whole W of T, .25 down D up U, .5 down D up U, .75 down
//         D up U, other O": every channel of every pixel against the sum s of the four texels it was drawn from, by
//         s's quarter (whole: the output is s/4; down: s/4 cut; up: one more); "chain V N: source blocks once R,
//         every level E of M": the level against the source's block averages rounded half up once, and against
//         the source rounded half up level by level; then "chain V 16x16: RGB 768". Screen: "chain V: up U cut C
//         even E of 65535" over the eight levels (against the level drawn from), and "chain V 1x1: RRGGBB, every
//         level RRGGBB, once RRGGBB".

// Stage `stage`: A times 1 into R0, output mapping op (0 times 1, 2 times 2, 4 times 4, 6 x/2), color and alpha.
static void round_stage(int stage, uint32_t a, uint32_t op)
{
    const uint32_t in = a << 24 | 0x20u << 16; // B: zero inverted, 1
    const uint32_t to = 0xcu << 4 | op << 15;  // AB into R0
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_ICW + (uint32_t)stage * 4, in);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_OCW + (uint32_t)stage * 4, to);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_ICW + (uint32_t)stage * 4, in | 0x10u << 24 | 0x10u << 16);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_OCW + (uint32_t)stage * 4, to);
    pb_end(p);
}
// n stages, stage 0 reading T0 and the rest R0 (signed identity), shown by the final combiner; n 0: T0 shown.
static void round_program(const uint8_t *ops, int n)
{
    if (!n) { tx_show(8); return; }
    tx_show(0x0c);
    for (int k = 0; k < n; k++) round_stage(k, k ? 0xccu : 0x08u, ops[k]);
    tx_put1(NV097_SET_COMBINER_CONTROL, (uint32_t)n);
}

// A value in 256ths of a 255th, rounded by rule (0 kept, 1 up, 2 cut, 3 even).
static int round_rule(int rule, int x)
{
    const int q = x >> 8, r = x & 255;
    switch (rule) {
    case 1: return (q + (r >= 128)) << 8;
    case 2: return q << 8;
    case 3: return (q + (r > 128 || (r == 128 && (q & 1)))) << 8;
    default: return x;
    }
}
// The output for input x (256ths of a 255th, the filter's output), through the stages ops[0..n).
static int round_model(int rule, int x, const uint8_t *ops, int n)
{
    x = round_rule(rule, x);
    for (int k = 0; k < n; k++) {
        x = ops[k] == 6 ? x / 2 : ops[k] == 4 ? x * 4 : ops[k] == 2 ? x * 2 : x;
        if (x > 255 * 256) x = 255 * 256;
        x = round_rule(rule, x);
    }
    return (x + 128) >> 8;
}

static uint8_t round_in[3072], round_out[3072];
// Draws the cells (the caller's), reads them, counts the case against the rules; inputs in round_in (256ths: x256).
static void round_case(const char *name, const uint8_t *ops, int n, int samples, int x256)
{
    round_program(ops, n);
    tx_draw();
    unsigned hits[4] = {0, 0, 0, 0};
    for (int k = 0; k < samples; k++) {
        const uint32_t c = tx_cell_px((unsigned)k);
        for (int ch = 0; ch < 3; ch++) {
            const int at = k * 3 + ch, got = (int)(c >> (16 - 8 * ch) & 0xff);
            round_out[at] = (uint8_t)got;
            for (int rule = 0; rule < 4; rule++) hits[rule] += round_model(rule, round_in[at] * x256, ops, n) == got;
        }
    }
    out("%s: kept %u up %u cut %u even %u of %d", name, hits[0], hits[1], hits[2], hits[3], samples * 3);
    char label[64];
    snprintf(label, sizeof label, "%s: RGB", name);
    tx_hex(label, round_out, (unsigned)samples * 3);
    tx_clear();
    poll_pads();
}

// ---------------------------------------------------------------- the shrink chain
#define CHAIN_TOP 256
static uint32_t chain_src[CHAIN_TOP * CHAIN_TOP];   // the source texels
static uint32_t chain_prev[128 * 128], chain_cur[128 * 128]; // the level drawn from, and the level read back
static uint32_t chain_sum[3][128 * 128];          // the source's block sums, per channel
static uint8_t chain_up[3][128 * 128];            // the source rounded half up level by level
static int round_even4(int s) { const int q = s >> 2, r = s & 3; return q + (r == 3 || (r == 2 && (q & 1))); }
static void chain_run(const char *name, int cells, uint32_t src_p)
{
    uint32_t in_p = src_p;
    const uint32_t *prev = chain_src;
    int prev_w = CHAIN_TOP;
    unsigned up = 0, cut = 0, even = 0, total = 0;
    for (int size = CHAIN_TOP / 2; size >= 1; size /= 2) {
        const int from = size * 2;
        tx_bind(0, in_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, CHAIN_TOP * 4, TX_SMOOTH,
                (uint32_t)from << 16 | (uint32_t)from);
        tx_clear();
        if (cells) {
            for (int y = 0; y < size; y++)
                for (int x = 0; x < size; x++) {
                    if (tx_n + 4 > TX_VERTS) tx_draw();
                    for (int k = 0; k < 4; k++)
                        tx_tex(tx_corner(x + (k == 1 || k == 2), y + (k >= 2)), 0, 2 * x + 1, 2 * y + 1, 0, 1);
                }
        } else {
            for (int k = 0; k < 4; k++) {
                const int right = k == 1 || k == 2, below = k >= 2;
                tx_tex(tx_corner(right * size, below * size), 0, right * from, below * from, 0, 1);
            }
        }
        tx_draw();
        // The level read back, and into a texture of its own for the next.
        uint32_t out_p;
        uint32_t *out_t = (uint32_t *)tx_alloc((uint32_t)size * CHAIN_TOP * 4, &out_p);
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) out_t[y * CHAIN_TOP + x] = chain_cur[y * size + x] = tx_px(x, y);
        __asm__ __volatile__("sfence");
        // Against the level drawn from: by the quarter of each sum.
        unsigned whole = 0, whole_of = 0, down[4] = {0, 0, 0, 0}, ups[4] = {0, 0, 0, 0}, other = 0;
        unsigned once = 0, every = 0;
        const int block = CHAIN_TOP / size;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                for (int ch = 0; ch < 3; ch++) {
                    const int shift = 16 - 8 * ch, at = y * size + x;
                    int s = 0, s_up = 0;
                    uint32_t s_src = 0;
                    for (int j = 0; j < 2; j++)
                        for (int i = 0; i < 2; i++) {
                            s += (int)(prev[(2 * y + j) * prev_w + 2 * x + i] >> shift & 0xff);
                            if (size == CHAIN_TOP / 2) {
                                const int v = (int)(chain_src[(2 * y + j) * CHAIN_TOP + 2 * x + i] >> shift & 0xff);
                                s_up += v;
                                s_src += (uint32_t)v;
                            } else { // the models' level above, kept in place (its index is never below this one)
                                s_up += chain_up[ch][(2 * y + j) * from + 2 * x + i];
                                s_src += chain_sum[ch][(2 * y + j) * from + 2 * x + i];
                            }
                        }
                    chain_up[ch][at] = (uint8_t)((s_up + 2) >> 2);
                    chain_sum[ch][at] = s_src;
                    const int got = (int)(chain_cur[at] >> shift & 0xff), q = s >> 2, r = s & 3;
                    if (!r) { whole_of++; whole += got == q; if (got != q) other++; }
                    else if (got == q) down[r]++;
                    else if (got == q + 1) ups[r]++;
                    else other++;
                    up += got == (s + 2) >> 2;
                    cut += got == q;
                    even += got == round_even4(s);
                    total++;
                    const uint32_t area = (uint32_t)(block * block);
                    once += (uint32_t)got == (s_src + area / 2) / area;
                    every += got == chain_up[ch][at];
                }
        data("chain %s %d: whole %u of %u, .25 down %u up %u, .5 down %u up %u, .75 down %u up %u, other %u\r\n", name,
             size, whole, whole_of, down[1], ups[1], down[2], ups[2], down[3], ups[3], other);
        data("chain %s %d: source blocks once %u, every level %u of %d\r\n", name, size, once, every, size * size * 3);
        if (size == 16) {
            for (int at = 0; at < 256; at++)
                for (int ch = 0; ch < 3; ch++) round_out[at * 3 + ch] = (uint8_t)(chain_cur[at] >> (16 - 8 * ch));
            char label[48];
            snprintf(label, sizeof label, "chain %s 16x16: RGB", name);
            tx_hex(label, round_out, 768);
        }
        // The next level is drawn from this one.
        for (int at = 0; at < size * size; at++) chain_prev[at] = chain_cur[at];
        prev = chain_prev;
        prev_w = size;
        in_p = out_p;
        poll_pads();
    }
    out("chain %s: up %u cut %u even %u of %u", name, up, cut, even, total);
    const uint32_t area = CHAIN_TOP * CHAIN_TOP;
    unsigned once[3];
    for (int ch = 0; ch < 3; ch++) once[ch] = (unsigned)((chain_sum[ch][0] + area / 2) / area);
    out("chain %s 1x1: %06X, every level %02X%02X%02X, once %02X%02X%02X", name, (unsigned)(chain_cur[0] & 0xffffff),
        (unsigned)chain_up[0][0], (unsigned)chain_up[1][0], (unsigned)chain_up[2][0], once[0], once[1], once[2]);
    tx_clear();
}

static void cmb_round(void)
{
    if (!tx_begin("cmb_round")) return;
    tx_stages(1, 0, 0, 0);
    // box: 64x64 6-bit texels, samples at the corners four texels share.
    uint32_t box_p;
    uint32_t *box = (uint32_t *)tx_alloc(64 * 64 * 4, &box_p);
    for (int k = 0; k < 64 * 64; k++) box[k] = 0xff000000u | (tx_rng() & 0x003f3f3fu);
    __asm__ __volatile__("sfence");
    for (int k = 0; k < 1024; k++) {
        const int i = k % 32, j = k / 32;
        for (int ch = 0; ch < 3; ch++) {
            const int shift = 16 - 8 * ch;
            const uint32_t *t = box + 2 * j * 64 + 2 * i;
            round_in[k * 3 + ch] = (uint8_t)((t[0] >> shift & 0xff) + (t[1] >> shift & 0xff) + (t[64] >> shift & 0xff) +
                                             (t[65] >> shift & 0xff));
        }
    }
    tx_hex("box sums: RGB", round_in, 3072);
    tx_bind(0, box_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 64 * 4, TX_SMOOTH, 64 << 16 | 64);
    static const struct { const char *name; uint8_t ops[5]; int n; } boxes[3] = {
        {"box x1", {0}, 0}, {"box x4", {4}, 1}, {"box x/2 x4 x2", {6, 4, 2}, 3}};
    for (int c = 0; c < 3; c++) {
        tx_clear();
        for (int k = 0; k < 1024; k++) tx_cell((unsigned)k, 2 * (k % 32) + 1, 2 * (k / 32) + 1, 0, 1);
        round_case(boxes[c].name, boxes[c].ops, boxes[c].n, 1024, 64); // s quarters: s * 64 256ths
    }
    // stage: exact inputs, nearest at the texel centers.
    uint32_t ramp_p;
    uint32_t *ramp = (uint32_t *)tx_alloc(256 * 4, &ramp_p);
    for (uint32_t n = 0; n < 256; n++) {
        ramp[n] = 0xff000000u | n << 16 | (255 - n) << 8 | ((167 * n + 89) & 0xff);
        for (int ch = 0; ch < 3; ch++) round_in[n * 3 + ch] = (uint8_t)(ramp[n] >> (16 - 8 * ch));
    }
    __asm__ __volatile__("sfence");
    tx_bind(0, ramp_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 1024, TX_NEAREST, 256 << 16 | 1);
    static const struct { const char *name; uint8_t ops[5]; int n; } stages[2] = {
        {"stage x/2 x2", {6, 2}, 2}, {"stage x/2^3 x4 x2", {6, 6, 6, 4, 2}, 5}};
    for (int c = 0; c < 2; c++) {
        tx_clear();
        for (int k = 0; k < 256; k++) tx_cell((unsigned)k, k + 0.5, 0.5, 0, 1);
        round_case(stages[c].name, stages[c].ops, stages[c].n, 256, 256);
    }
    // chain: a random 256x256 source, shrunk to 1x1 twice.
    round_program(0, 0);
    uint32_t src_p;
    uint32_t *src = (uint32_t *)tx_alloc(CHAIN_TOP * CHAIN_TOP * 4, &src_p);
    for (int k = 0; k < CHAIN_TOP * CHAIN_TOP; k++) src[k] = chain_src[k] = 0xff000000u | (tx_rng() & 0xffffff);
    __asm__ __volatile__("sfence");
    chain_run("cells", 1, src_p);
    chain_run("quad", 0, src_p);
    // The stages back as tx_end expects them: none.
    for (int k = 0; k < 5; k++) {
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_COMBINER_COLOR_ICW + (uint32_t)k * 4, 0);
        p = pb_push1(p, NV097_SET_COMBINER_COLOR_OCW + (uint32_t)k * 4, 0);
        p = pb_push1(p, NV097_SET_COMBINER_ALPHA_ICW + (uint32_t)k * 4, 0);
        p = pb_push1(p, NV097_SET_COMBINER_ALPHA_OCW + (uint32_t)k * 4, 0);
        pb_end(p);
    }
    tx_end("cmb_round");
}
