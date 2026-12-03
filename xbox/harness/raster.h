// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Drawing for the graphics tests: the GPU set up with its own untiled color and depth surfaces, a passthrough vertex
// program (a corner lands exactly where it says in the surface), quads and flat rectangles, test textures, and
// readback: colors from memory, depths from memory where the machine writes them there, otherwise by a search with
// depth-tested pixels (what an emulator that keeps depth to itself needs). The tests print what they read, so each
// line can be judged without the source.
#include <pbkit/pbkit.h>

#include "vectors.h"

#define SURFACE_W 640
#define SURFACE_H 480
#define VERTEX_MAX 6144

typedef struct { float pos[4], color[4], tex[4]; } vertex_t;
static vertex_t *raster_vertices;
static uint32_t *raster_color;
static uint8_t *raster_zeta;
static uint32_t *raster_texture, *raster_texture_swizzled, *raster_palette;
static uint8_t *raster_texture_paletted;
static uint32_t raster_color_p, raster_zeta_p, raster_texture_p, raster_texture_swizzled_p, raster_palette_p, raster_texture_paletted_p;
static int raster_vertex_count, raster_z16, raster_zeta_in_memory, raster_timeouts;

static void *raster_alloc(uint32_t bytes, uint32_t *physical)
{
    void *memory = MmAllocateContiguousMemoryEx(bytes, 0, 0x03FFAFFF, 0x4000, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (memory) *physical = (uint32_t)memory & 0x03FFFFFF;
    return memory;
}

#include "gpu.h"
// v19: errors taken while the GPU's interrupts are masked (gpu.h); one 3 s wait without idle marks the GPU stopped.
static void raster_idle(void)
{
    if (raster_timeouts >= 3) return; // the GPU has stopped: run through the rest of the section
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_WAIT_FOR_IDLE, 0);
    pb_end(p);
    // v21: idle three polls in a row, with no error pending: v20's wait ended while PGRAPH sat on an error not yet
    // taken (pb_busy reads false then), and its pixels were read before the draw.
    const DWORD start = GetTickCount();
    for (int quiet = 0; quiet < 3;) {
        if (gpu_mask_depth) gpu_poll();
        if (pb_busy() || (gpu_mask_depth && VIDEOREG(NV_PGRAPH_INTR))) quiet = 0;
        else quiet++;
        if (GetTickCount() - start > 3000) { gpu_stopped_now(); break; }
    }
}

// mov oPos, v0 / mov oD0, v3 / mov oT0, v9
static const uint32_t passthrough_program[] = {
    0x00000000, 0x0020001b, 0x0836106c, 0x2070f800,
    0x00000000, 0x0020061b, 0x0836106c, 0x2070f818,
    0x00000000, 0x0020121b, 0x0836106c, 0x2070f849,
};

#include "base.h"
static void raster_setup(int z16)
{
    raster_z16 = z16;
    raster_idle();
    pb_reset();
    gpu_base();
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_CONTEXT_DMA_A, 3);
    p = pb_push2(p, NV097_SET_CONTEXT_DMA_COLOR, 3, 3);
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, SURFACE_W << 16, SURFACE_H << 16);
    // R5G6B5 with Z16, A8R8G8B8 with Z24S8: the sizes titles pair.
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, z16 ? 0x113u : 0x128u);
    p = pb_push1(p, NV097_SET_SURFACE_PITCH, (uint32_t)(SURFACE_W * (z16 ? 2 : 4)) * 0x10001u);
    p = pb_push2(p, NV097_SET_SURFACE_COLOR_OFFSET, raster_color_p, raster_zeta_p);
    p = pb_push1(p, NV097_SET_CONTROL0, 0x00100001); // a z-buffer, fixed point, perspective-correct texturing
    pb_end(p);

    p = pb_begin();
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 1);
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DITHER_ENABLE, 0);
    p = pb_push1(p, NV097_SET_ZMIN_MAX_CONTROL, 1);
    p = pb_push1(p, 0x1d84, 0); // no occlusion or stencil culling
    *(float *)(p + 1) = 0.0f;
    *(float *)(p + 2) = z16 ? 65535.0f : 16777215.0f;
    pb_push(p, NV097_SET_CLIP_MIN, 2);
    p += 3;
    pb_end(p);

    p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_START, 0);
    p = pb_push1(p, NV097_SET_TRANSFORM_EXECUTION_MODE, 2 | 1 << 2);
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, 0);
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
    for (unsigned k = 0; k < sizeof passthrough_program / 16; k++)
        p = pb_push4(p, NV097_SET_TRANSFORM_PROGRAM, passthrough_program[k * 4], passthrough_program[k * 4 + 1],
                     passthrough_program[k * 4 + 2], passthrough_program[k * 4 + 3]);
    pb_end(p);

    p = pb_begin();
    pb_push(p++, NV097_SET_VERTEX_DATA_ARRAY_FORMAT, 16);
    for (int k = 0; k < 16; k++)
        *p++ = k == 0 || k == 3 || k == 9 ? (uint32_t)sizeof(vertex_t) << 8 | 4 << 4 | 2 : 2;
    const uint32_t vertices_p = (uint32_t)raster_vertices & 0x03FFFFFF;
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 0 * 4, vertices_p);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 3 * 4, vertices_p + 16);
    p = pb_push1(p, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 9 * 4, vertices_p + 32);
    pb_end(p);

    p = pb_begin();
    p = pb_push1(p, NV097_SET_COMBINER_CONTROL, 1);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_ICW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_OCW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_ICW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_OCW, 0);
    p = pb_push1(p, NV097_SET_SHADER_OTHER_STAGE_INPUT, 0);
    pb_end(p);
    raster_idle();
}

// The pixel is the vertex color, or texture 0: linear texels or swizzled, linear-filtered or nearest.
enum { TEXTURE_NONE, TEXTURE_LINEAR_LAYOUT, TEXTURE_SWIZZLED, CONSTANT_WHITE };
static void raster_texturing(int layout, int smooth)
{
    uint32_t *p = pb_begin();
    if (layout == TEXTURE_NONE) {
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, 0x0003FFC0);
        p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 0);
        p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x00000004, 0x00001400);
    } else if (layout == CONSTANT_WHITE) {
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, 0x0003FFC0);
        p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 0);
        p = pb_push2(p, 0x1e20, 0xffffffff, 0xffffffff); // the final combiner's constants
        p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x00000001, 0x00001100);
    } else {
        const int swizzled = layout == TEXTURE_SWIZZLED;
        p = pb_push2(p, NV097_SET_TEXTURE_OFFSET, swizzled ? raster_texture_swizzled_p : raster_texture_p,
                     swizzled ? 0x06610629 : 0x00011229);
        p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS, 0x00030303); // clamp to edge
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, 0x4003FFC0);
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL1, 64 * 4 << 16);
        p = pb_push1(p, NV097_SET_TEXTURE_FILTER, smooth ? 0x02022000 : 0x01012000);
        p = pb_push1(p, NV097_SET_TEXTURE_IMAGE_RECT, 64 << 16 | 64);
        p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 1);
        p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x00000008, 0x00001800);
    }
    pb_end(p);
}

// A title's font texture: 128x128 paletted, with the filter and control words it draws text with.
static void raster_font_texture(uint32_t filter, uint32_t control0)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_TEXTURE_OFFSET, raster_texture_paletted_p, 0x07710b29);
    p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS, 0x00010303);
    p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0, control0);
    p = pb_push1(p, NV097_SET_TEXTURE_CONTROL1, 0x0a000000);
    p = pb_push1(p, NV097_SET_TEXTURE_FILTER, filter);
    p = pb_push1(p, 0x1b20, raster_palette_p); // 256 entries, in context DMA A
    p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 1);
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x00000008, 0x00001800);
    pb_end(p);
}

static void raster_depth(int function, int write)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_DEPTH_FUNC, function);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, write);
    pb_end(p);
}

static void raster_clear(int color, int zeta, uint32_t depth)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, raster_z16 ? depth : depth << 8, 0, (color ? 0xf0 : 0) | (zeta ? 3 : 0));
    pb_end(p);
}

static void raster_begin(void) { raster_vertex_count = 0; }
static void raster_vertex(double x, double y, double z, double w, double u, double v, float shade)
{
    if (raster_vertex_count >= VERTEX_MAX) return;
    vertex_t *at = &raster_vertices[raster_vertex_count++];
    at->pos[0] = (float)x; at->pos[1] = (float)y; at->pos[2] = (float)z; at->pos[3] = (float)w;
    at->color[0] = at->color[1] = at->color[2] = shade; at->color[3] = 1.0f;
    at->tex[0] = (float)u; at->tex[1] = (float)v; at->tex[2] = 0.0f; at->tex[3] = 1.0f;
}
// An upright rectangle of two triangles: its depth runs from z0 to z1 and its texture from u0 to u1
// across it (or down it), its w constant.
static void raster_quad(double x0, double y0, double x1, double y1, double z0, double z1, int down, double w0, double w1,
                        double u0, double v0, double u1, double v1, float shade)
{
    const double z_tr = down ? z0 : z1, z_bl = down ? z1 : z0, w_tr = down ? w0 : w1, w_bl = down ? w1 : w0;
    raster_vertex(x0, y0, z0, w0, u0, v0, shade);
    raster_vertex(x1, y0, z_tr, w_tr, u1, v0, shade);
    raster_vertex(x0, y1, z_bl, w_bl, u0, v1, shade);
    raster_vertex(x1, y0, z_tr, w_tr, u1, v0, shade);
    raster_vertex(x1, y1, z1, w1, u1, v1, shade);
    raster_vertex(x0, y1, z_bl, w_bl, u0, v1, shade);
}
static void raster_flat(double x0, double y0, double x1, double y1, double z, float shade)
{
    raster_quad(x0, y0, x1, y1, z, z, 0, 1, 1, 0, 0, 0, 0, shade);
}
static void raster_draw_as(uint32_t primitive)
{
    if (!raster_vertex_count || raster_timeouts >= 3) return;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, primitive);
    for (int at = 0; at < raster_vertex_count; at += 255) {
        const int count = raster_vertex_count - at < 255 ? raster_vertex_count - at : 255; // a multiple of 3
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (uint32_t)(count - 1) << 24 | (uint32_t)at);
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
    raster_idle();
    pb_reset();
}
static void raster_draw(void) { raster_draw_as(NV097_SET_BEGIN_END_OP_TRIANGLES); }

static uint32_t color_at(int x, int y)
{
    if (!raster_z16) return ((volatile uint32_t *)raster_color)[y * SURFACE_W + x];
    const uint32_t c = ((volatile uint16_t *)raster_color)[y * SURFACE_W + x];
    return (c >> 11) * 255 / 31 << 16 | (c >> 5 & 63) * 255 / 63 << 8 | (c & 31) * 255 / 31;
}
static int covered(int x, int y) { return (color_at(x, y) & 0xff) > 0x40; }
static uint32_t zeta_at(int x, int y)
{
    if (raster_z16) return ((volatile uint16_t *)raster_zeta)[y * SURFACE_W + x];
    return ((volatile uint32_t *)raster_zeta)[y * SURFACE_W + x] >> 8;
}

#define POINTS_MAX 512
static int point_x[POINTS_MAX], point_y[POINTS_MAX], point_count;
static uint32_t point_depth[POINTS_MAX];
static void add_point(int x, int y)
{
    if (point_count >= POINTS_MAX) return;
    point_x[point_count] = x;
    point_y[point_count++] = y;
}
// The depth at each point, by halving: a flat pixel at depth d passes >= where the stored depth is
// no greater than d.
static void measure_by_search(void)
{
    static uint32_t low[POINTS_MAX], high[POINTS_MAX];
    for (int k = 0; k < point_count; k++) { low[k] = 0; high[k] = raster_z16 ? 0xffff : 0xffffff; }
    raster_depth(NV097_SET_DEPTH_FUNC_V_GEQUAL, 0);
    for (int pass = raster_z16 ? 16 : 24; pass > 0; pass--) {
        raster_clear(1, 0, 0);
        raster_begin();
        for (int k = 0; k < point_count; k++)
            raster_flat(point_x[k], point_y[k], point_x[k] + 1, point_y[k] + 1, (low[k] + high[k]) / 2, 1.0f);
        raster_draw();
        for (int k = 0; k < point_count; k++) {
            const uint32_t middle = (low[k] + high[k]) / 2;
            if (covered(point_x[k], point_y[k])) high[k] = middle;
            else low[k] = middle + 1;
        }
        poll_pads();
    }
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    for (int k = 0; k < point_count; k++) point_depth[k] = low[k];
}
static void measure(void)
{
    if (!raster_zeta_in_memory) { measure_by_search(); return; }
    for (int k = 0; k < point_count; k++) point_depth[k] = zeta_at(point_x[k], point_y[k]);
}

// ---------------------------------------------------------------- output
#define LINE_WIDTH 62 // the screen's 63 columns, less one so a full line adds no empty row
static char line_text[COLS + 1];
static int line_used;
static void line_start(const char *label) { line_used = snprintf(line_text, sizeof line_text, "%s", label); }
static void line_flush(void)
{
    if (line_used) out("%s", line_text);
    line_used = 0;
}
static void line_add(const char *indent, const char *format, ...)
{
    char piece[40];
    va_list args;
    va_start(args, format);
    const int length = vsnprintf(piece, sizeof piece, format, args);
    va_end(args);
    if (line_used + length > LINE_WIDTH) { line_flush(); line_start(indent); }
    line_used += snprintf(line_text + line_used, sizeof line_text - line_used, "%s", piece);
}
static const char *hundredths(double value, char *text) // printf has no %f here
{
    const int v = (int)(value * 100.0 + (value < 0 ? -0.5 : 0.5)), a = v < 0 ? -v : v;
    snprintf(text, 16, "%s%d.%02d", v < 0 ? "-" : "", a / 100, a % 100);
    return text;
}


static void raster_fill_textures(void)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const uint32_t texel = 0xff000000u | (x & 1 ? 0xff0000u : 0) | (y & 1 ? 0xff00u : 0) | (uint32_t)(x * 4);
            raster_texture[y * 64 + x] = texel;
            uint32_t at = 0;
            for (int bit = 0; bit < 6; bit++) at |= (uint32_t)(x >> bit & 1) << (bit * 2) | (uint32_t)(y >> bit & 1) << (bit * 2 + 1);
            raster_texture_swizzled[at] = texel;
        }
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) {
            uint32_t at = 0;
            for (int bit = 0; bit < 7; bit++) at |= (uint32_t)(x >> bit & 1) << (bit * 2) | (uint32_t)(y >> bit & 1) << (bit * 2 + 1);
            raster_texture_paletted[at] = (uint8_t)(((y - 40) & 15) << 4 | (x & 15));
        }
    for (uint32_t k = 0; k < 256; k++) raster_palette[k] = 0xff000000u | (k & 15) << 20 | (k >> 4) << 12;
    __asm__ __volatile__("sfence");
}

