// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// gpu_base(): the GPU state every graphics section starts from, whatever the section before it set: blending, alpha
// and stencil tests, lighting, fog, culling, polygon offset, point and line state, multisampling and the texture
// stages off or at their defaults, depth test on with ALWAYS. A section calls it (directly or through raster_setup)
// and then sets only what it measures.
static void gpu_base(void)
{
    raster_idle();
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_ALPHA_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 0);
    p = pb_push1(p, NV097_SET_CULL_FACE_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 1);
    p = pb_push1(p, NV097_SET_DITHER_ENABLE, 0);
    p = pb_push1(p, NV097_SET_LIGHTING_ENABLE, 0);
    p = pb_push1(p, 0x0318, 0); // point parameters
    p = pb_push1(p, 0x031c, 0); // point sprites
    p = pb_push1(p, 0x0320, 0); // smooth lines
    p = pb_push1(p, 0x0324, 0); // smooth polygons
    p = pb_push1(p, 0x0328, 0); // skinning
    p = pb_push1(p, NV097_SET_STENCIL_TEST_ENABLE, 0);
    pb_end(p);
    p = pb_begin();
    p = pb_push1(p, 0x0330, 0); // polygon offset: points, lines, fill
    p = pb_push1(p, 0x0334, 0);
    p = pb_push1(p, NV097_SET_POLY_OFFSET_FILL_ENABLE, 0);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_SFACTOR, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_DFACTOR, 0);
    p = pb_push1(p, 0x034c, 0);      // blend color
    p = pb_push1(p, 0x0350, 0x8006); // add
    p = pb_push1(p, NV097_SET_DEPTH_FUNC, NV097_SET_DEPTH_FUNC_V_ALWAYS);
    p = pb_push1(p, NV097_SET_COLOR_MASK, 0x01010101);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, 1);
    p = pb_push1(p, 0x0360, 0xff);   // stencil: write mask, always, 0, read mask, keep
    p = pb_push4(p, 0x0364, 0x0207, 0, 0xff, 0x1e00);
    p = pb_push2(p, 0x0374, 0x1e00, 0x1e00);
    p = pb_push1(p, 0x037c, 0x1d01); // smooth shading
    p = pb_push1(p, 0x0380, 8);      // line width 1
    pb_end(p);
    p = pb_begin();
    p = pb_push2(p, 0x0384, 0, 0);   // polygon offset factor, units
    p = pb_push2(p, 0x038c, 0x1b02, 0x1b02); // fill
    p = pb_push1(p, 0x039c, 0x0405); // cull back
    p = pb_push1(p, 0x03a0, 0x0900); // front clockwise
    p = pb_push1(p, 0x043c, 8);      // point size 1
    p = pb_push1(p, 0x029c, 0x2601); // fog linear, off
    p = pb_push1(p, 0x02a4, 0);
    p = pb_push1(p, 0x02b4, 0);      // window clip: inside these
    p = pb_push1(p, 0x02c0, 0x0fff0000);
    p = pb_push1(p, 0x02e0, 0x0fff0000);
    p = pb_push1(p, 0x03b8, 0);      // specular off
    p = pb_push1(p, 0x147c, 0);      // stipple off
    p = pb_push1(p, 0x16bc, 1);      // edge flag
    p = pb_push1(p, 0x17bc, 0);      // logic op off
    p = pb_push1(p, 0x17c4, 0);      // one-sided light
    p = pb_push1(p, 0x17cc, 0);      // no pixel count
    pb_end(p);
    p = pb_begin();
    p = pb_push1(p, 0x09f8, 4);      // swath width
    p = pb_push1(p, 0x1d78, 1);      // cull near and far
    p = pb_push1(p, 0x1d7c, 0xffff0000); // no multisampling, every sample
    p = pb_push1(p, 0x1d80, 0);      // depth not compressed
    p = pb_push1(p, 0x1d84, 0);      // no occlusion culling
    p = pb_push1(p, 0x1e68, 0x7f800000);
    p = pb_push1(p, NV097_SET_CONTROL0, 0x00100001);
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_CXT_WRITE_EN, 0);
    for (int stage = 0; stage < 4; stage++) {
        p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0 + stage * 64, 0x0003ffc0);
        p = pb_push1(p, 0x1b24 + stage * 64, 0); // border color
    }
    p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, 0);
    p = pb_push1(p, NV097_SET_SHADER_OTHER_STAGE_INPUT, 0);
    pb_end(p);
    raster_idle();
}

