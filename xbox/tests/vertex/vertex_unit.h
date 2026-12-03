// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The vertex unit, bit for bit: constants read back, the MAC and ILU operations, ARL's rounding, the vertex fetch of
// every array format, the constants through RDI, and ARL on an index taken from a normalized attribute. Each value a
// program computes is read through pixels with harness/vprog.h's cells (vs_encode colors a 4x4 cell with its 32 bits,
// cell_value reads them back). main.c runs readback, mac, ilu, arl, fetch, rdi (vertex_unit_tests), later arl_s1.
// Lines are in probe-data.txt between "#### NAME" and "#### end NAME". Tables are data_words: "label n", then the n
// words as 8-digit hex, 8 a line; a row's x, y, z, w are consecutive words unless said otherwise.
//
// readback: "in 672" is c0-c167 as uploaded (special values - zeros, ones, infinities, NaN, denormals, their negations
// and neighbors one bit off - then random words), "out 672" the same rows read back through pixels.
// rdi: c96-c99 uploaded, then c96-c103 read through RDI selects 17h and CCh ("rdi 17 c96-c103 32", "rdi cc c96-c103
// 32"), each row as RDI returns it: w, z, y, x (c100-c103 hold what earlier sections left there). Then a state program
// launched (LAUNCH_TRANSFORM_PROGRAM, v0 from SET_TRANSFORM_DATA) writes c100 = v0 * c97 + c98 and c101 = v0:
// "after launch: rdi 17 c100 c101 8" (RDI order, w first) and "after launch: pixels c100 c101 8" (x first).
// mac: four input sets (exponents 0 to 7; -20 to 20; sums that nearly cancel; the special values). "mac set S in 672"
// holds 56 tests of three rows a, b, c (c[3t], c[3t+1], c[3t+2]); then "mac set S OP 224" for MOV MUL ADD MAD DP3 DPH
// DP4 DST MIN MAX SLT SGE: the result of OP with inputs A, B, C = a, b, c (each operation takes the inputs it has; ADD
// is A + C), test t's x, y, z, w as words 4t to 4t+3.
// ilu: four input sets (mantissas 1 to 2; exponents -12 to 12; special values a few units off, then any exponent;
// exponents -4 to 6 for LIT). "ilu set S in 672" is the 168 rows, "ilu set S OP 672" for MOV RCP RCC RSQ EXP LOG LIT:
// RCP, RCC and RSQ of each component in turn (word 4r+c = OP(row r's c)); EXP and LOG of x, LIT of x, y, w, MOV of
// x, y, z, w, all four results (word 4r+c = the result's c).
// arl: c[k].x = 1000 + k in c0-c187, 96 addresses a (whole numbers less tiny steps, halves, eighths, and past both
// ends of the table); ARL a0.x = a, MOV r0 = c[a0.x + 60]. "arl in 96" the addresses, "arl out (1000 + row) 96" the
// value read, so the row is out - 1000 and a0.x is out - 1060.
// fetch: 16 formats (UB_D3D x4, S1 x1-x4, F x1-x4, UB_OGL x4, S32K x1-x4, CMP x1, F with size field 7 "F x3w"),
// attribute 1 from 64 elements at stride 32. "fetch FORMAT in 256": each element's first 16 bytes as four words
// (16 edge patterns, then random words or random floats); "fetch FORMAT out 256": v1.x, y, z, w as the program sees
// them.
// arl_s1: per set (as_sets), "NAME: n FIRST to LAST, K HEX, table base B" (K as float bits, "-" when negated), then
// "NAME decode N" (v1.x per n), "NAME product N" (v1.x * K), "NAME index (a0.x + base - 96) N" (c[a0.x + base].x of the
// table c[i] = i - 96), N = LAST - FIRST + 1. Screen lines count which decode each index matches.
// ---------------------------------------------------------------- does it read back?
static uint32_t rng_v;
static uint32_t rng32(void) { rng_v ^= rng_v << 13; rng_v ^= rng_v >> 17; rng_v ^= rng_v << 5; return rng_v; }
static const uint32_t specials[16] = {0x00000000, 0x80000000, 0x3f800000, 0xbf800000, 0x7f800000, 0xff800000, 0x7fc00000, 0x00800000,
                                      0x00400000, 0x7f7fffff, 0xff7fffff, 0x3f800001, 0x1f800000, 0x5f800000, 0x40490fdb, 0x501502f9};
static void vp_self_test(void)
{
    static uint32_t rows[168 * 4];
    if (!section_begin("readback")) return;
    vp_setup();
    rng_v = 0x1234567;
    for (unsigned k = 0; k < 168 * 4; k++) rows[k] = k < 64 ? specials[k % 16] ^ (k < 32 ? 0 : k < 48 ? 0x80000000u : 1u) : rng32();
    upload_constants(0, rows, 168);
    cells_begin();
    for (int component = 0; component < 4; component++)
        for (int row = 0; row < 168; row++) cell_add(zero4, zero4, zero4, (float)row + 0.25f);
    cells_clear();
    for (unsigned component = 0; component < 4; component++) {
        static vprog_t p;
        p.n = 0;
        vs_arl(&p, src(MUX_V, 11, SWZ_X));
        vs_mov_indexed(&p, 0, 0);
        vs_encode(&p, component);
        upload_program(p.words, p.n);
        cells_draw(component * 168, 168);
    }
    unsigned wrong = 0, normal_wrong = 0;
    static uint32_t got[168 * 4];
    for (unsigned k = 0; k < 168 * 4; k++) {
        got[k] = cell_value(k % 4 * 168 + k / 4);
        const uint32_t e = rows[k] >> 23 & 255;
        if (got[k] != rows[k]) { wrong++; if (e != 0 && e != 255) normal_wrong++; }
    }
    group();
    out("-- Vertex unit: constants read back through pixels --");
    out("672 values: %u differ, %u of them ordinary numbers", wrong, normal_wrong);
    data_words("in", rows, 168 * 4);
    data_words("out", got, 168 * 4);
    section_end("readback");
}
// The constants through RDI (selects 17h and CCh), and the state program's launch.
static uint32_t rdi_read(uint32_t select, uint32_t address)
{
    volatile uint32_t *const nv = (volatile uint32_t *)0xFD000000u;
    nv[0x400750 / 4] = (select << 16 & 0x01ff0000) | (address & 0x1ffc);
    return nv[0x400754 / 4];
}
static void vp_rdi(void)
{
    if (!section_begin("rdi")) return;
    static const uint32_t rows[16] = {0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x3f800000, 0x40000000, 0x40400000, 0x40800000,
                                      0xdeadbeef, 0x00000000, 0x80000000, 0x7fc00000, 0x7f800000, 0xff800000, 0x00400000, 0x12345678};
    vp_setup();
    upload_constants(96, rows, 4);
    raster_idle();
    uint32_t got[32];
    for (int s = 0; s < 2; s++) {
        for (uint32_t k = 0; k < 32; k++) got[k] = rdi_read(s ? 0xcc : 0x17, 96 * 16 + k * 4);
        data_words(s ? "rdi cc c96-c103" : "rdi 17 c96-c103", got, 32);
        out("RDI %s c96: %08X %08X %08X %08X", s ? "CC" : "17", (unsigned)got[0], (unsigned)got[1], (unsigned)got[2], (unsigned)got[3]);
    }
    // A state program: c100 = v0 * c97 + c98, c101 = v0, then c100 and c101 read both ways.
    static vprog_t p;
    p.n = 0;
    vs_emit(&p, MAC_MOV, 0, src(MUX_C, 98, SWZ_XYZW), NONE, NONE, 0, 1, 15, 0, 0, 0, 0, 0, 0);
    vs_emit(&p, MAC_MAD, 0, src(MUX_V, 0, SWZ_XYZW), src(MUX_C, 97, SWZ_XYZW), src(MUX_R, 1, SWZ_XYZW), 0, 0, 15, 0, 0, 0, 0, 0, 0);
    vs_emit(&p, MAC_MOV, 0, src(MUX_R, 0, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 2, 100, 15, 0, 0);
    vs_emit(&p, MAC_MOV, 0, src(MUX_V, 0, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 2, 101, 15, 0, 1);
    upload_program(p.words, p.n);
    uint32_t *q = pb_begin();
    q = pb_push1(q, NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, 1);
    q = pb_push4(q, 0x1e80, 0x3fc00000, 0x3eaaaaab, 0xc1234567, 0x49742400); // SET_TRANSFORM_DATA
    q = pb_push1(q, 0x1e90, 0);                                              // LAUNCH_TRANSFORM_PROGRAM
    q = pb_push1(q, NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, 0);
    pb_end(q);
    raster_idle();
    for (uint32_t k = 0; k < 8; k++) got[k] = rdi_read(0x17, 100 * 16 + k * 4);
    data_words("after launch: rdi 17 c100 c101", got, 8);
    cells_begin();
    for (int component = 0; component < 4; component++)
        for (int row = 0; row < 2; row++) cell_add(zero4, zero4, zero4, (float)row + 0.25f);
    upload_encoder();
    cells_clear();
    for (unsigned component = 0; component < 4; component++) {
        p.n = 0;
        vs_arl(&p, src(MUX_V, 11, SWZ_X));
        vs_mov_indexed(&p, 0, 100);
        vs_encode(&p, component);
        upload_program(p.words, p.n);
        cells_draw(component * 2, 2);
    }
    for (unsigned k = 0; k < 8; k++) got[k] = cell_value(k % 4 * 2 + k / 4);
    data_words("after launch: pixels c100 c101", got, 8);
    out("state program c100: %08X %08X %08X %08X", (unsigned)got[0], (unsigned)got[1], (unsigned)got[2], (unsigned)got[3]);
    section_end("rdi");
}

// ---------------------------------------------------------------- the operations
static const struct { const char *name; uint32_t mac; } mac_ops[] = {
    {"MOV", MAC_MOV}, {"MUL", MAC_MUL}, {"ADD", MAC_ADD}, {"MAD", MAC_MAD}, {"DP3", MAC_DP3}, {"DPH", MAC_DPH},
    {"DP4", MAC_DP4}, {"DST", MAC_DST}, {"MIN", MAC_MIN}, {"MAX", MAC_MAX}, {"SLT", MAC_SLT}, {"SGE", MAC_SGE},
};
static uint32_t random_float(int low, int high) // exponents low to high
{
    const uint32_t r = rng32();
    return (r & 0x807fffffu) | (uint32_t)(127 + low + (int)(rng32() % (uint32_t)(high - low + 1))) << 23;
}
static float as_float(uint32_t w) { float f; memcpy(&f, &w, 4); return f; }
static uint32_t as_word(float f) { uint32_t w; memcpy(&w, &f, 4); return w; }
static void vp_mac(void)
{
    static uint32_t rows[168 * 4], got[56 * 4];
    if (!section_begin("mac")) return;
    vp_setup();
    group();
    out("-- Vertex unit: MAC operations, see the data file --");
    for (int set = 0; set < 4; set++) {
        rng_v = 0x9e3779b9u + (uint32_t)set;
        for (int t = 0; t < 56; t++)
            for (int c = 0; c < 4; c++) {
                uint32_t *a = &rows[t * 12 + c], *b = a + 4, *d = a + 8;
                if (set == 0) { *a = random_float(0, 7); *b = random_float(0, 7); *d = random_float(0, 7); }
                else if (set == 1) { *a = random_float(-20, 20); *b = random_float(-20, 20); *d = random_float(-20, 20); }
                else if (set == 2) { // sums that nearly cancel
                    *a = random_float(-3, 3); *b = random_float(-3, 3);
                    const float product = as_float(*a) * as_float(*b);
                    *d = (t & 1 ? as_word(product) : *a) ^ 0x80000000u;
                    *d += rng32() % 5 - 2;
                } else { *a = specials[(t * 4 + c) & 15]; *b = specials[(t * 4 + c) >> 4 & 15]; *d = specials[(t + c * 5) & 15]; }
            }
        upload_constants(0, rows, 168);
        char label[32];
        snprintf(label, sizeof label, "mac set %d in", set);
        data_words(label, rows, 168 * 4);
        for (unsigned op = 0; op < sizeof mac_ops / sizeof mac_ops[0]; op++) {
            cells_begin();
            for (int component = 0; component < 4; component++)
                for (int t = 0; t < 56; t++) cell_add(zero4, zero4, zero4, (float)(t * 3) + 0.25f);
            cells_clear();
            for (unsigned component = 0; component < 4; component++) {
                static vprog_t p;
                p.n = 0;
                vs_arl(&p, src(MUX_V, 11, SWZ_X));
                vs_mov_indexed(&p, 9, 0);
                vs_mov_indexed(&p, 10, 1);
                vs_mov_indexed(&p, 11, 2);
                vs_mac(&p, mac_ops[op].mac, src(MUX_R, 9, SWZ_XYZW), src(MUX_R, 10, SWZ_XYZW), src(MUX_R, 11, SWZ_XYZW), 0, 15);
                vs_encode(&p, component);
                upload_program(p.words, p.n);
                cells_draw(component * 56, 56);
            }
            for (unsigned k = 0; k < 56 * 4; k++) got[k] = cell_value(k % 4 * 56 + k / 4);
            snprintf(label, sizeof label, "mac set %d %s", set, mac_ops[op].name);
            data_words(label, got, 56 * 4);
            poll_pads();
        }
    }
    out("48 tables written");
    section_end("mac");
}
static const struct { const char *name; uint32_t ilu; } ilu_ops[] = {
    {"MOV", ILU_MOV}, {"RCP", ILU_RCP}, {"RCC", ILU_RCC}, {"RSQ", ILU_RSQ}, {"EXP", ILU_EXP}, {"LOG", ILU_LOG}, {"LIT", ILU_LIT},
};
static void vp_ilu(void)
{
    static uint32_t rows[168 * 4], got[168 * 4];
    if (!section_begin("ilu")) return;
    vp_setup();
    group();
    out("-- Vertex unit: ILU operations, see the data file --");
    for (int set = 0; set < 4; set++) {
        rng_v = 0x3c6ef372u + (uint32_t)set;
        for (int k = 0; k < 168 * 4; k++)
            rows[k] = set == 0 ? 0x3f800000u + (uint32_t)k * 0x3061u + (uint32_t)(k % 7) // the mantissa, 1 to 2
                    : set == 1 ? random_float(-12, 12)
                    : set == 2 ? (k < 64 ? specials[k & 15] + (uint32_t)(k >> 4) : random_float(-126, 127))
                               : (random_float(-4, 6)); // LIT's: x, y, w of one size
        upload_constants(0, rows, 168);
        char label[32];
        snprintf(label, sizeof label, "ilu set %d in", set);
        data_words(label, rows, 168 * 4);
        for (unsigned op = 0; op < sizeof ilu_ops / sizeof ilu_ops[0]; op++) {
            const int scalar = ilu_ops[op].ilu >= ILU_RCP && ilu_ops[op].ilu <= ILU_RSQ, whole = !scalar;
            cells_begin();
            for (int component = 0; component < 4; component++)
                for (int row = 0; row < 168; row++) cell_add(zero4, zero4, zero4, (float)row + 0.25f);
            cells_clear();
            for (unsigned component = 0; component < 4; component++) {
                static vprog_t p;
                p.n = 0;
                vs_arl(&p, src(MUX_V, 11, SWZ_X));
                vs_mov_indexed(&p, 9, 0);
                // A scalar operation takes each input in turn; EXP, LOG and LIT take x (LIT x, y, w), all four results.
                vs_ilu(&p, ilu_ops[op].ilu, src(MUX_R, 9, whole ? (ilu_ops[op].ilu == ILU_LIT || ilu_ops[op].ilu == ILU_MOV ? SWZ_XYZW : SWZ_X) : component * 0x55u), 0, 15);
                vs_encode(&p, whole ? component : 0);
                upload_program(p.words, p.n);
                cells_draw(component * 168, 168);
            }
            for (unsigned k = 0; k < 168 * 4; k++) got[k] = cell_value(k % 4 * 168 + k / 4);
            snprintf(label, sizeof label, "ilu set %d %s", set, ilu_ops[op].name);
            data_words(label, got, 168 * 4);
            poll_pads();
        }
    }
    out("28 tables written");
    section_end("ilu");
}
// ARL's rounding: c[a0.x + 60] for addresses near whole numbers, and past the ends.
static void vp_arl(void)
{
    static uint32_t rows[192 * 4];
    if (!section_begin("arl")) return;
    vp_setup();
    for (int k = 0; k < 188; k++) { rows[k * 4] = as_word((float)k + 1000.0f); rows[k * 4 + 1] = rows[k * 4 + 2] = rows[k * 4 + 3] = 0; }
    upload_constants(0, rows, 188);
    upload_encoder();
    static float at[96];
    for (int k = 0; k < 96; k++) {
        const float base = k < 48 ? 5.0f : k < 64 ? -3.0f : 0.0f;
        static const float steps[16] = {0, -1e-7f, -4e-7f, -1e-6f, -1e-5f, -1e-4f, -5e-4f, -9e-4f, -1e-3f, -1.1e-3f, -2e-3f, -0.01f, 0.5f, 0.999f, 0.9991f, 0.9999f};
        at[k] = k < 16 ? base + steps[k] : k < 32 ? 100.0f + steps[k - 16] : k < 48 ? (float)(k - 32) * 0.125f - 1.0f
              : k < 64 ? base + steps[k - 48] : k < 80 ? -56.0f - (float)(k - 64) : 120.0f + (float)(k - 80);
    }
    cells_begin();
    for (int k = 0; k < 96; k++) cell_add(zero4, zero4, zero4, at[k]);
    cells_clear();
    static vprog_t p;
    p.n = 0;
    vs_arl(&p, src(MUX_V, 11, SWZ_X));
    vs_mov_indexed(&p, 0, 60);
    vs_encode(&p, 0);
    upload_program(p.words, p.n);
    cells_draw(0, 96);
    static uint32_t in[96], got[96];
    for (int k = 0; k < 96; k++) { in[k] = as_word(at[k]); got[k] = cell_value((unsigned)k); }
    data_words("arl in", in, 96);
    data_words("arl out (1000 + row)", got, 96);
    section_end("arl");
}
// Vertex fetch: every array format and size, its components as the program sees them.
static void vp_fetch(void)
{
    static const struct { const char *name; uint32_t type, size, bytes; } formats[] = {
        {"UB_D3D x4", 0, 4, 4}, {"S1 x1", 1, 1, 2}, {"S1 x2", 1, 2, 4}, {"S1 x3", 1, 3, 6}, {"S1 x4", 1, 4, 8}, {"F x1", 2, 1, 4},
        {"F x2", 2, 2, 8}, {"F x3", 2, 3, 12}, {"F x4", 2, 4, 16}, {"UB_OGL x4", 4, 4, 4}, {"S32K x1", 5, 1, 2}, {"S32K x2", 5, 2, 4},
        {"S32K x3", 5, 3, 6}, {"S32K x4", 5, 4, 8}, {"CMP x1", 6, 1, 4}, {"F x3w", 2, 7, 12},
    };
    if (!section_begin("fetch")) return;
    vp_setup();
    group();
    out("-- Vertex fetch: formats, see the data file --");
    uint32_t stream_p;
    static uint8_t *stream;
    if (!stream) stream = raster_alloc(64 * 4 * 32, &stream_p);
    if (!stream) { section_end("fetch"); return; }
    stream_p = (uint32_t)stream & 0x03FFFFFF;
    for (unsigned f = 0; f < sizeof formats / sizeof formats[0]; f++) {
        rng_v = 0x5bd1e995u + f;
        static uint32_t in[64 * 4];
        for (int k = 0; k < 64; k++)
            for (int w = 0; w < 4; w++) {
                static const uint32_t edges[16] = {0, 0xffffffff, 0x80008000, 0x7fff7fff, 0x80018001, 0x00010001, 0xffff0001, 0x00ff00ff,
                                                   0x7f7f7f7f, 0x80808080, 0x01010101, 0x12345678, 0x3f800000, 0xbf800000, 0x7ff003ff, 0x00200400};
                in[k * 4 + w] = k < 16 ? edges[(k + w) & 15] : formats[f].type == 2 ? random_float(-8, 8) : rng32();
            }
        for (int k = 0; k < 64; k++)
            for (int corner = 0; corner < 4; corner++) memcpy(stream + (k * 4 + corner) * 32, &in[k * 4], 16);
        cells_begin();
        for (int k = 0; k < 64; k++) cell_add(zero4, zero4, zero4, 0);
        for (int component = 1; component < 4; component++)
            for (int k = 0; k < 64; k++) cell_add(zero4, zero4, zero4, 0);
        vp_arrays();
        cells_clear();
        static uint32_t got[64 * 4];
        for (unsigned component = 0; component < 4; component++) {
            uint32_t *q = pb_begin();
            q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 1 * 4, 32u << 8 | formats[f].size << 4 | formats[f].type);
            // The array's element is the cell's place: each component's draw starts 256 vertices on.
            q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 1 * 4, (stream_p - component * 256 * 32) & 0x7fffffff);
            pb_end(q);
            static vprog_t p;
            p.n = 0;
            vs_mac(&p, MAC_MOV, src(MUX_V, 1, SWZ_XYZW), NONE, NONE, 0, 15);
            vs_encode(&p, component);
            upload_program(p.words, p.n);
            cells_draw(component * 64, 64);
        }
        for (unsigned k = 0; k < 64 * 4; k++) got[k] = cell_value(k % 4 * 64 + k / 4);
        char label[32];
        snprintf(label, sizeof label, "fetch %s in", formats[f].name);
        data_words(label, in, 64 * 4);
        snprintf(label, sizeof label, "fetch %s out", formats[f].name);
        data_words(label, got, 64 * 4);
    }
    uint32_t *q = pb_begin();
    q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 1 * 4, 2);
    pb_end(q);
    out("16 formats written");
    section_end("fetch");
}

// ---------------------------------------------------------------- arl_s1
// A title's skinning indexes its constants with ARL on a normalized attribute times a constant. ARL is a plain floor on
// the console, and the index lands next to a whole number, so which constant it addresses depends on the attribute's
// decode (S1 on the console: (2n+1)/65535, toward zero; a decode of n/32767 addresses others) and on MUL's rounding.
// Each set: attribute 1 as S1 x1 (n), or UB_D3D x4 / UB_OGL x4 (n in all four bytes), K in c190.x (negated sets:
// -c190.x, as the title has it; the console's decode makes their index exactly -3n and -n), the table c[i] = i - 96 in
// c0-c187, and three passes over the same cells: v1.x ("decode"), v1.x * K ("product", MUL), and c[a0.x + base].x after
// MUL r1.x = v1.x * K, ARL a0.x = r1.x ("index", read back as a0.x). Each value read through the cells' encoder.
#define AS_MAX 256
// negate: the MUL takes -c190.x (K stored positive), as the title's skinning does: mul r2.xy, -c113.y, v2 (c113.y = 765,
// v2 UB_OGL), arl a0.x, r2.x, then c[a0.x + 96].
typedef struct { const char *name; uint32_t type, size; float k; int first, last, base, negate; } as_set_t;
static const as_set_t as_sets[] = {
    {"S1 x32767", 1, 1, 32767.0f, -90, 90, 96}, {"S1 x32768", 1, 1, 32768.0f, -90, 90, 96},
    {"S1 x65535", 1, 1, 65535.0f, -45, 45, 96}, {"S1 x65536", 1, 1, 65536.0f, -45, 45, 96},
    {"S1 x98301", 1, 1, 98301.0f, -30, 30, 96}, {"S1 x98304", 1, 1, 98304.0f, -30, 30, 96},
    {"UB x255", 0, 4, 255.0f, 0, 187, 0}, {"UB x255.001953", 0, 4, 255.001953125f, 0, 187, 0},
    {"UB x765", 0, 4, 765.0f, 0, 62, 0}, {"UB x765.005859", 0, 4, 765.005859375f, 0, 62, 0},
    {"UBOGL x-765", 4, 4, 765.0f, 0, 31, 96, 1}, {"UBOGL x-255", 4, 4, 255.0f, 0, 94, 96, 1},
    {"UB x-765", 0, 4, 765.0f, 0, 31, 96, 1},
};
static int as_floor_div(double n, double d) // floor(n / d) for an exact n and d > 0
{
    double q = floor(n / d);
    if ((q + 1) * d <= n) q += 1;
    if (q * d > n) q -= 1;
    return (int)q;
}
static void arl_s1(void)
{
    static uint8_t *stream;
    static uint32_t stream_p;
    if (!section_begin("arl_s1")) return;
    if (!gpu_ready("arl_s1")) { section_end("arl_s1"); return; }
    if (!cell_vertices) cell_vertices = raster_alloc(CELLS_MAX * 4 * sizeof(cell_vertex_t), &cell_vertices_p);
    if (!stream) stream = raster_alloc(AS_MAX * 4 * 32, &stream_p);
    if (!cell_vertices || !stream) { out("arl_s1: no memory"); section_end("arl_s1"); return; }
    stream_p = (uint32_t)stream & 0x03FFFFFF;
    gpu_mask();
    group();
    out("-- S1 and UB x K -> ARL: the constant addressed --");
    vp_setup();
    static uint32_t table[188 * 4];
    for (int i = 0; i < 188; i++) { table[i * 4] = as_word((float)(i - 96)); table[i * 4 + 1] = table[i * 4 + 2] = 0; table[i * 4 + 3] = as_word(1.0f); }
    upload_constants(0, table, 188);
    upload_encoder();
    for (unsigned s = 0; s < sizeof as_sets / sizeof as_sets[0] && raster_timeouts < 3; s++) {
        const as_set_t *set = &as_sets[s];
        const unsigned n = (unsigned)(set->last - set->first + 1);
        // The index pass only where a0.x + base stays in the table.
        for (unsigned k = 0; k < n; k++) {
            const int v = set->first + (int)k;
            uint8_t *at = stream + k * 4 * 32;
            for (int corner = 0; corner < 4; corner++, at += 32) {
                if (set->type == 1) { const int16_t w = (int16_t)v; memcpy(at, &w, 2); }
                else memset(at, v & 255, 4);
            }
        }
        const float kv[4] = {set->k, 0, 0, 1};
        upload_constants(190, (const uint32_t *)kv, 1);
        cells_begin();
        for (int pass = 0; pass < 3; pass++)
            for (unsigned k = 0; k < n; k++) cell_add(zero4, zero4, zero4, 0);
        vp_arrays();
        cells_clear();
        for (unsigned pass = 0; pass < 3; pass++) {
            uint32_t *q = pb_begin();
            q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 1 * 4, 32u << 8 | set->size << 4 | set->type);
            // The array's element is the cell's place: each pass's draw starts n cells (4n vertices) on.
            q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 1 * 4, (stream_p - pass * n * 4 * 32) & 0x7fffffff);
            pb_end(q);
            static vprog_t p;
            p.n = 0;
            if (pass == 0) vs_mac(&p, MAC_MOV, src(MUX_V, 1, SWZ_XYZW), NONE, NONE, 0, 15);
            else if (pass == 1 && set->negate) vs_mac(&p, MAC_MUL, neg(src(MUX_C, 190, SWZ_X)), src(MUX_V, 1, SWZ_X), NONE, 0, 8);
            else if (pass == 1) vs_mac(&p, MAC_MUL, src(MUX_V, 1, SWZ_X), src(MUX_C, 190, SWZ_X), NONE, 0, 8);
            else {
                if (set->negate) vs_mac(&p, MAC_MUL, neg(src(MUX_C, 190, SWZ_X)), src(MUX_V, 1, SWZ_X), NONE, 1, 8);
                else vs_mac(&p, MAC_MUL, src(MUX_V, 1, SWZ_X), src(MUX_C, 190, SWZ_X), NONE, 1, 8);
                vs_arl(&p, src(MUX_R, 1, SWZ_X));
                vs_mov_indexed(&p, 0, (uint32_t)set->base);
            }
            vs_encode(&p, 0);
            upload_program(p.words, p.n);
            cells_draw(pass * n, n);
        }
        static uint32_t in[AS_MAX], decode[AS_MAX], product[AS_MAX], index[AS_MAX];
        unsigned both = 0, rule_a = 0, rule_b = 0, below = 0, other = 0; // rule a: n/32767 (S1) or n/255 (UB); b: (2n+1)/65535
        for (unsigned k = 0; k < n; k++) {
            const int v = set->first + (int)k;
            in[k] = (uint32_t)v;
            decode[k] = cell_value(k);
            product[k] = cell_value(n + k);
            index[k] = cell_value(2 * n + k);
            // index read back = a0.x + base - 96; as a0.x it is that + 96 - base
            const int got = (int)as_float(index[k]) + 96 - set->base;
            // the two decodes times K, floored in exact arithmetic (the products are exact in doubles; as_floor_div fixes
            // the quotient's rounding)
            const double k = set->negate ? -(double)set->k : (double)set->k;
            const int ia = as_floor_div((double)v * k, set->type == 1 ? 32767.0 : 255.0), ib = as_floor_div((double)(2 * v + 1) * k, 65535.0);
            if (set->type == 1 && got == ia && got == ib) both++;
            else if (got == ia) rule_a++;
            else if (set->type == 1 && got == ib) rule_b++;
            else if (set->type != 1 && got == ia - 1) below++;
            else other++;
        }
        char label[48];
        data("%s: n %d to %d, K %s%08X, table base %d\r\n", set->name, set->first, set->last, set->negate ? "-" : "",
             (unsigned)as_word(set->k), set->base);
        snprintf(label, sizeof label, "%s decode", set->name);
        data_words(label, decode, n);
        snprintf(label, sizeof label, "%s product", set->name);
        data_words(label, product, n);
        snprintf(label, sizeof label, "%s index (a0.x + base - 96)", set->name);
        data_words(label, index, n);
        if (set->type == 1) out("%s: both %u, n/32767 %u, (2n+1)/65535 %u, other %u", set->name, both, rule_a, rule_b, other);
        else out("%s: floor(n/255 K) %u, one below %u, other %u", set->name, rule_a, below, other);
        (void)in;
        poll_pads();
    }
    uint32_t *q = pb_begin();
    q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 1 * 4, 2);
    pb_end(q);
    raster_setup(0);
    gpu_unmask();
    section_end("arl_s1");
}


static void vertex_unit_tests(void)
{
    if (!cell_vertices) cell_vertices = raster_alloc(CELLS_MAX * 4 * sizeof(cell_vertex_t), &cell_vertices_p);
    if (!cell_vertices) { out("no memory for the cells"); return; }
    vp_self_test();
    vp_mac();
    vp_ilu();
    vp_arl();
    vp_fetch();
    vp_rdi();
}
