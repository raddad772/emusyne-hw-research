// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The vertex unit's arithmetic, bit for bit. A vertex program computes a value (from constants, from
// a fetched attribute, or a title's own program on its own vertices), takes its exponent and mantissa
// apart with LOG and EXP, and colors a 4x4 cell with the 32 bits: red and green the mantissa's top 16,
// blue its low 7 and the sign, alpha the exponent. The cells are read back from memory.

enum { MUX_R = 1, MUX_V = 2, MUX_C = 3 };
enum { MAC_NOP, MAC_MOV, MAC_MUL, MAC_ADD, MAC_MAD, MAC_DP3, MAC_DPH, MAC_DP4, MAC_DST, MAC_MIN, MAC_MAX, MAC_SLT, MAC_SGE, MAC_ARL };
enum { ILU_NOP, ILU_MOV, ILU_RCP, ILU_RCC, ILU_RSQ, ILU_EXP, ILU_LOG, ILU_LIT };
enum { SWZ_XYZW = 0x1b, SWZ_X = 0x00, SWZ_Y = 0x55, SWZ_Z = 0xaa, SWZ_W = 0xff };
#define ENC_ROW 188 // the encoder's constants, rows 188 and 189

typedef struct { uint32_t mux, reg, swz, neg; } src_t;
static src_t src(uint32_t mux, uint32_t reg, uint32_t swz) { src_t s = {mux, reg, swz, 0}; return s; }
static src_t neg(src_t s) { s.neg = 1; return s; }
static const src_t NONE = {MUX_V, 0, SWZ_XYZW, 0};
typedef struct { uint32_t words[136 * 4]; unsigned n; } vprog_t;
// out: 0 nothing, 1 an output register, 2 a constant; from_ilu: what goes there is the ILU's.
static void vs_emit(vprog_t *p, uint32_t mac, uint32_t ilu, src_t a, src_t b, src_t c, int a0x, uint32_t r, uint32_t mac_mask,
                    uint32_t ilu_mask, int out_kind, uint32_t out_at, uint32_t out_mask, int from_ilu, int final)
{
    uint32_t creg = 0, vreg = 0;
    const src_t *all[3] = {&a, &b, &c};
    for (int k = 0; k < 3; k++) {
        if (all[k]->mux == MUX_C) creg = all[k]->reg;
        if (all[k]->mux == MUX_V && all[k]->reg) vreg = all[k]->reg;
    }
    const uint32_t ar = a.mux == MUX_R ? a.reg : 0, br = b.mux == MUX_R ? b.reg : 0, cr = c.mux == MUX_R ? c.reg : 0;
    uint32_t *w = p->words + p->n * 4;
    if (p->n >= 136) return;
    w[0] = 0;
    w[1] = ilu << 25 | mac << 21 | creg << 13 | vreg << 9 | a.neg << 8 | a.swz;
    w[2] = ar << 28 | a.mux << 26 | b.neg << 25 | b.swz << 17 | br << 13 | b.mux << 11 | c.neg << 10 | c.swz << 2 | cr >> 2;
    w[3] = (cr & 3) << 30 | c.mux << 28 | mac_mask << 24 | r << 20 | ilu_mask << 16 | (out_kind ? out_mask : 0) << 12 |
           (out_kind == 2 ? 0u : 1u) << 11 | (out_kind ? out_at : 0xffu) << 3 | (from_ilu ? 4u : 0u) | (a0x ? 2u : 0u) | (final ? 1u : 0u);
    p->n++;
}
static void vs_mac(vprog_t *p, uint32_t mac, src_t a, src_t b, src_t c, uint32_t r, uint32_t mask)
{
    vs_emit(p, mac, 0, a, b, c, 0, r, mask, 0, 0, 0, 0, 0, 0);
}
static void vs_ilu(vprog_t *p, uint32_t ilu, src_t c, uint32_t r, uint32_t mask)
{
    vs_emit(p, 0, ilu, NONE, NONE, c, 0, r, 0, mask, 0, 0, 0, 0, 0);
}
static void vs_mov_indexed(vprog_t *p, uint32_t r, uint32_t row) // mov r, c[a0.x + row]
{
    vs_emit(p, MAC_MOV, 0, src(MUX_C, row, SWZ_XYZW), NONE, NONE, 1, r, 15, 0, 0, 0, 0, 0, 0);
}
static void vs_arl(vprog_t *p, src_t a) { vs_emit(p, MAC_ARL, 0, a, NONE, NONE, 0, 0, 0, 0, 0, 0, 0, 0, 0); }
// r0's component as a color, and the cell's corner (v10) as the position: ends the program.
static void vs_encode(vprog_t *p, unsigned component)
{
    const uint32_t k0 = ENC_ROW, k1 = ENC_ROW + 1; // (127, 0, 255, -1), (256, 128, 1/255, 1/1020)
    const src_t x = src(MUX_R, 0, component * 0x55u);
    vs_ilu(p, ILU_LOG, x, 2, 15);                                                                   // exponent, mantissa
    vs_mac(p, MAC_SLT, x, src(MUX_C, k0, SWZ_Y), NONE, 3, 8);                                       // sign
    vs_mac(p, MAC_ADD, src(MUX_R, 2, SWZ_X), NONE, src(MUX_C, k0, SWZ_X), 7, 8);                    // biased
    vs_mac(p, MAC_MAX, src(MUX_R, 7, SWZ_X), src(MUX_C, k0, SWZ_Y), NONE, 7, 8);
    vs_mac(p, MAC_MIN, src(MUX_R, 7, SWZ_X), src(MUX_C, k0, SWZ_Z), NONE, 7, 8);
    vs_mac(p, MAC_ADD, src(MUX_R, 2, SWZ_Y), NONE, src(MUX_C, k0, SWZ_W), 4, 8);                    // the fraction
    vs_mac(p, MAC_MUL, src(MUX_R, 4, SWZ_X), src(MUX_C, k1, SWZ_X), NONE, 4, 8);
    vs_ilu(p, ILU_EXP, src(MUX_R, 4, SWZ_X), 5, 15);
    vs_mac(p, MAC_ADD, src(MUX_R, 4, SWZ_X), NONE, neg(src(MUX_R, 5, SWZ_Y)), 8, 8);                // its top 8 bits
    vs_mac(p, MAC_MUL, src(MUX_R, 5, SWZ_Y), src(MUX_C, k1, SWZ_X), NONE, 4, 4);
    vs_ilu(p, ILU_EXP, src(MUX_R, 4, SWZ_Y), 6, 15);
    vs_mac(p, MAC_ADD, src(MUX_R, 4, SWZ_Y), NONE, neg(src(MUX_R, 6, SWZ_Y)), 8, 4);                // the next 8
    vs_mac(p, MAC_MUL, src(MUX_R, 6, SWZ_Y), src(MUX_C, k1, SWZ_Y), NONE, 8, 2);                    // the last 7
    vs_mac(p, MAC_MAD, src(MUX_R, 3, SWZ_X), src(MUX_C, k1, SWZ_Y), src(MUX_R, 8, SWZ_Z), 8, 2);    // and the sign
    vs_mac(p, MAC_MOV, src(MUX_R, 7, SWZ_X), NONE, NONE, 8, 1);
    vs_emit(p, MAC_MAD, 0, src(MUX_R, 8, SWZ_XYZW), src(MUX_C, k1, SWZ_Z), src(MUX_C, k1, SWZ_W), 0, 0, 0, 0, 1, 3, 15, 0, 0); // oD0
    vs_emit(p, MAC_MOV, 0, src(MUX_V, 10, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 0, 15, 0, 1);       // oPos
}

typedef struct { float v0[4], v3[4], v7[4], cell[4], index[4]; } cell_vertex_t;
#define CELLS_MAX 6600
static cell_vertex_t *cell_vertices;
static uint32_t cell_vertices_p;
static unsigned cell_count;
static const float zero4[4] = {0, 0, 0, 1};

static void vp_arrays(void)
{
    uint32_t *p = pb_begin();
    pb_push(p++, NV097_SET_VERTEX_DATA_ARRAY_FORMAT, 16);
    for (int k = 0; k < 16; k++)
        *p++ = k == 0 || k == 3 || k == 7 || k == 10 || k == 11 ? (uint32_t)sizeof(cell_vertex_t) << 8 | 4 << 4 | 2 : 2;
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 0 * 4, cell_vertices_p);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 3 * 4, cell_vertices_p + 16);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 7 * 4, cell_vertices_p + 32);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 10 * 4, cell_vertices_p + 48);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 11 * 4, cell_vertices_p + 64);
    pb_end(p);
}
static void upload_program(const uint32_t *words, unsigned count)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
    for (unsigned k = 0; k < count; k++) {
        p = pb_push4(p, NV097_SET_TRANSFORM_PROGRAM, words[k * 4], words[k * 4 + 1], words[k * 4 + 2], words[k * 4 + 3]);
        if (k % 16 == 15) { pb_end(p); p = pb_begin(); }
    }
    pb_end(p);
}
static void upload_constants(unsigned row, const uint32_t *words, unsigned rows)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_CONSTANT_LOAD, row);
    for (unsigned k = 0; k < rows; k++) {
        p = pb_push4(p, NV097_SET_TRANSFORM_CONSTANT, words[k * 4], words[k * 4 + 1], words[k * 4 + 2], words[k * 4 + 3]);
        if (k % 16 == 15) { pb_end(p); p = pb_begin(); }
    }
    pb_end(p);
}
static void upload_encoder(void)
{
    static const float rows[8] = {127.0f, 0.0f, 255.0f, -1.0f, 256.0f, 128.0f, 1.0f / 255.0f, 0.25f / 255.0f};
    upload_constants(ENC_ROW, (const uint32_t *)rows, 2);
}
static void vp_setup(void)
{
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_ALPHA_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 0);
    p = pb_push1(p, NV097_SET_COLOR_MASK, 0x01010101);
    pb_end(p);
    vp_arrays();
    upload_encoder();
}
static void cells_begin(void) { cell_count = 0; }
// A cell of four corners with the same attributes; its number is its place on the surface.
static void cell_add(const float *v0, const float *v3, const float *v7, float index)
{
    if (cell_count >= CELLS_MAX) return;
    const float x = (float)(cell_count % 160 * 4), y = (float)(cell_count / 160 * 4);
    for (int k = 0; k < 4; k++) {
        cell_vertex_t *at = &cell_vertices[cell_count * 4 + k];
        memcpy(at->v0, v0, 16);
        memcpy(at->v3, v3, 16);
        memcpy(at->v7, v7, 16);
        at->cell[0] = x + (k == 1 || k == 2 ? 4.0f : 0.0f);
        at->cell[1] = y + (k >= 2 ? 4.0f : 0.0f);
        at->cell[2] = 100.0f;
        at->cell[3] = 1.0f;
        at->index[0] = index; at->index[1] = at->index[2] = 0.0f; at->index[3] = 1.0f;
    }
    cell_count++;
}
static void cells_draw(unsigned first, unsigned count)
{
    if (raster_timeouts >= 3) return;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_QUADS);
    for (unsigned at = first * 4; at < (first + count) * 4; at += 252) {
        const unsigned n = (first + count) * 4 - at < 252 ? (first + count) * 4 - at : 252;
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (n - 1) << 24 | at);
        if ((at - first * 4) / 252 % 24 == 23) { pb_end(p); p = pb_begin(); }
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static uint32_t cell_value(unsigned cell)
{
    const uint32_t c = raster_color[(cell / 160 * 4 + 1) * SURFACE_W + cell % 160 * 4 + 1];
    return (c >> 7 & 1) << 31 | (c >> 24) << 23 | (c >> 16 & 255) << 15 | (c >> 8 & 255) << 7 | (c & 127);
}
static void cells_clear(void)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0xffffff00, 0x55555555, 0xf3);
    pb_end(p);
}

