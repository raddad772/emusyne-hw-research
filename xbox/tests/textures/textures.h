// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Textures, the fixed pipeline's lights, fog and points, and vertex-program state. Every section draws cells whose
// texture coordinates (or colors) are constant or move by known amounts into raster_color and writes the pixels read
// back. tx_tests() runs, in order: tx_lod_b, tx_aniso, tx_dxt, tx_kernel, tx_shadow, tx_bump, tx_none, tx_spec,
// tx_fog, tx_twoside, tx_vsinit, tx_current, tx_yuv, tx_formats, tx_wrap, tx_key, tx_volume, tx_coords, tx_cube,
// tx_dot, tx_lights, tx_points, tx_palette, tx_spec2, tx_dxt_dither, tx_bump_entries, tx_wrap_v. tx_late_tests() runs
// tx_csc, tx_lodbias, tx_edge, tx_edge_sw, tx_under, pts_size and tx_place after every other graphics section.
//
// Each section's lines are between "#### NAME" and "#### end NAME" in probe-data.txt. Common layouts:
//   "LABEL n" then hex bytes without spaces, 96 bytes a line (tx_hex): n is the byte count. The label says which
//     bytes of each sampled pixel (as stored, A8R8G8B8): "red green" = 2 a sample, "RGB" = 3, "ARGB" = 4, "red" = 1.
//   "LABEL n" then n words in 8-digit hex, 8 a line (data_words): whole pixels (AARRGGBB) unless said.
//   Samples count from k = 0. A cell is 4x4 pixels, 160 to a row, its pixel (1, 1) read (tx_cell); a derivative cell
//     is 8x8, 80 to a row, its pixel (3, 3) read, the coordinate moving by the given derivatives about that pixel.
//   A section ends with a screen line ("| ...: written"); "GPU STOPPED" before it means the GPU stopped and the
//   section's later lines are not measurements. After tx_palette, "textures: N bytes of memory used" is written.
//
// tx_lod_b: the level of detail. Texture "mips": 128x128 A8R8G8B8 swizzled, 8 levels, level L one color (red 255 if L
//   is odd else 0, blue the other way, green 16 L); trilinear, so between L and L+1 at fraction f green is 16 (L + f)
//   and red 255 f (L even) or 255 (1 - f) (L odd). "derivatives du/dx dv/dx du/dy dv/dy, 1/16 texel a pixel" then 40
//   lines of 8 "a,b,c,d": the 320 sets (single entries, diagonals, a turn in 5-degree steps, a stretch, one axis
//   turned, then random). "128x128: red green": 320 pairs, one a set; "128x32", "32x128": the first 128 sets on
//   non-square textures (same texel derivatives). "w 1-8: 4 rows of 64, red green", "q 1-8", "q 2", "w and q 1-8":
//   4 pixel rows of 64 across which w (or q, or both) runs from 1 to 8 (q 2: constant). Then 12 tables (labels name
//   the texture, filter and bias) of 96 pairs at (32+k)/64 texels a pixel on red stripes (odd texel columns red,
//   levels >= 1 green) sampled a quarter texel past an edge: red 0 = nearest, about 40h = bilinear, green 255 = a
//   lower level. "min 3|4 scale 1+k/32": 224 pairs at 1 + k/32 texels a pixel, the level MIN 3 and 4 pick (green/16).
// tx_lodbias: the LOD bias. "bias B (BBBB)" and "lodbias_c01 02043C01": 33 red green pairs on "mips", trilinear
//   (FILTER 02062000h | bias; the second the whole word 02043C01h), at 2^(k/4) texels a pixel (LOD k/4, k = 0..32):
//   green/16 is the level read. Bias 0, -1 .. -5 (0000, 1F01h .. 1B01h, 1/256 signed).
// tx_aniso: anisotropy, CONTROL0 bits 5:4 = N. "level axis A aniso N" (A u, v or 45): 61 red green pairs on "mips",
//   2 texels a pixel across the axis and 2 (1 + k/4) along it. "taps axis A aniso N ratio R": 129 bytes, red (u) or
//   green (v) where one lit column (row) of a 64x64 texture is sampled (k-64)/8 texel from it, R texels a pixel
//   across it and 1 along it: the filter's outline.
// tx_dxt: DXT decoding. A 128x128 texture of 1024 blocks drawn 1:1, each block's texel row taking indices 0-3, block
//   k's colors from tx_dxt_colors(). For "DXT1 c0 over c1", "DXT1 c0 not over c1", "DXT3", "DXT5": "...: index 0-3
//   and, or": 8 words, the AND of every block's pixel of index 0-3, then the OR; "...: RGB of index 2, 3 a block": 6
//   bytes a block (3, index 2 alone, for c0 not over c1; DXT5's line says "as DXT3's" when the bytes are the same).
//   "DXT1|DXT3 endpoints: RGB c0 = k, c1 = 63-k": 64 blocks, RGB of index 0 then 1 (565 of (k & 31, k, k >> 1)).
//   "DXT3 alphas 0-15": block 0's explicit alphas 0-F. "DXT5 alphas: a0 a1, codes 0-7": 512 blocks of 10 bytes, the
//   two endpoints (16 chosen pairs, then random) then the alpha each code reads as.
// tx_kernel: filter kernels. One white texel at (32, 32) of a black 64x64 linear texture; bilinear, quincunx (FILTER
//   04072000h) and gaussian (04074000h), magnified ("mag"), minified 2x ("min s2"), at scale .5 and 4. "CASE 25x25":
//   625 red bytes at ((k%25 - 12)/4, (k/25 - 12)/4) texel from the texel's center, row by row. "CASE rows": 194 red
//   bytes, 97 at (k-48)/16 texel across through the center, then 97 half a texel below. "noise bilinear: RGB at
//   centers, then corners", "noise quincunx", "noise gaussian": RGB of 64 samples at texel centers then 64 at texel
//   corners of hashed texels (texel n = (n * 2654435761) >> 8): the weighted sum's rounding.
// tx_shadow: depth textures. A 256x64 depth buffer, Z24S8 then Z16 (labels start Z24/Z16), drawn in bands: rows 0-7
//   1000, 8-15 large (16000000 / 60000), 16-23 1000 left of column 32 and 3000 from it, 24-31 mixed (123456h /
//   1234h), 32-39 0, 40-47 the most (16777215 / 65535), 48-55 as 16-23 but from row 52 3000 left and 1000 right,
//   56-63 1000. Read as a linear depth texture under stage program 2 (r/q the reference) unless said.
//   "Zn mode M CASE: funcs 0-7, 64 bits each; odd X": 16 words, two for each compare function 0-7; bit k set where
//   cell k passed (blue >= 80h) for reference base + (k-32) step on the CASE's band ("q 3": s t r q times 3; mode 1 =
//   2D projective); X = a pixel neither 0 nor FFFFFFFF, if any. "Zn edge across|down func F: red 5 x 33": 165 red
//   bytes, bilinear, references 500 1500 2000 2500 3500 x 33 places 1/32 texel apart over a 1000/3000 edge, then
//   "ARGB of reference 2000's 33" (words). "Zn corner 9x9": 81 blue bytes over the corner (32, 52), 1/8 texel apart,
//   function 3, reference 2000. "Zn filter F scale S": 33 blue bytes across the column-32 edge, FILTER F, S texels a
//   pixel. "Zn outside B: ARGB 3 refs x 4 sides": 12 words, cell k left, right, above, below the map (k % 4) with
//   reference 500, 1500, the most (k / 4); B 0-3 border mode with border color 0, FFFFFFFF, 00FFFFFF, 80000000; B 4
//   address mode 5. "Zn zslope: 6 thresholds x 4 slopes x 64 bits": 48 words, two a row, row r under
//   SHADOW_ZSLOPE_THRESHOLD 0 1 8 64 1024 1e30 (r / 4) with the reference rising .25 4 32 256 a pixel (r % 4); bit x
//   set where function 3 passed.
// tx_bump, tx_bump_entries: bump environment maps. Stage 0 a 16x16 texture whose texel n holds the byte n as du, dv or
//   luminance; stage 1 a 256x256 identity picture (red its column, green its row) sampled at texel 0 moved by the
//   matrix times (du, dv), shown by the final combiner. tx_bump: "FMT du|dv [signed] x .9|1.8: red": 256 red bytes
//   (32 for R6G5B5) with the one entry that maps it to u at .9 or 1.8 ("signed" = FILTER sign bits F0000000h,
//   "signed BG" = C0000000h). "entry E, n 0-127": 128 red green pairs, du = dv = n, entry E alone at .25; "du alone,
//   entries 1 .25, 2 .5"; "q*100 Q": 64 pairs with stage 1's coordinates (.5, .25) at q = Q/100; "linear, matrix
//   ...": stage 1 a linear texture (coordinates in texels). "luminance FMT scale*100 S offset*100 O: ARGB": stage 1
//   (luminance form) one color 80FF8020, ARGB of 65 samples, luminance 4k then 255 (64, k, for R6G5B5).
//   tx_bump_entries: "du|dv only, entry E .25, n 0-127: red green": 128 pairs, a G8B8 texture with only du (or dv)
//   = n, entry E alone at .25; "entries 0 .25 1 .5" and "entries 2 .25 3 .5": one row of the matrix.
// tx_none: texture registers of stages that sample nothing. Four stages bound to an 8x8 texture of 60A0C040, with
//   coordinates (.25 .5 .75 1), (.1 .2 .3 .4), (1.5 .6 .002 2), (.9 .7 .5 .3). "CASE": 4 words, t0-t3 as the final
//   combiner shows them under the case's stage programs and enables. "pass through s = (k-102)/1024: red" (1229
//   bytes), "t = (k-102)/256: green" (400), "r = -k/1024: blue" (64): pass-through's rounding and clamps; "pass
//   through negated ...": 65 words, the negated registers (what is below zero).
// tx_spec, tx_spec2: specular. Light 0 infinite along z with specular color (1, 8, 64), so red, green, blue are the
//   value x1, x8, x64; specular (register 5) shown. tx_spec: "normals 1.5 -1 0 2 .9 1": 6 words, normal (0, 0, n)
//   under tx_curves[1]; then the same with the light behind, not separate (LIGHT_CONTROL 0: specular, then diffuse)
//   and specular off (diffuse, specular). "spot curve N: RGB (x1 x8 x64) of 41": diffuse of a spot light at (0, 0, 1)
//   over a vertex at the eye, falloff tx_curves[N], cone value k/32. tx_spec2: a local viewer (LIGHT_CONTROL 10001h),
//   every vertex at (0, 0, -4), the eye at the origin, so H = (0, 0, 1) and N.H = n for normal (0, 0, n), n = k/64
//   (k <= 64) then 1 - (128-k)/512. "local viewer curve C: RGB (x1 x8 x64) of 129": tx_curves[C] (the six floats at
//   09E0h); "local viewer extra curve C": t21_curves[C]; "infinite H +z|-z N +n|-n curve 0|10": an infinite viewer
//   with the half vector (1028h) at (0, 0, +-1) and normals +-n.
// tx_fog: fog factors, shown in every channel (one blue byte a sample). "linear d = (k-32)/1024": 1100 bytes, factor
//   d. "MODE d = (k-32)/16": 160 bytes for each of tx_fogs (name, FOG_MODE, parameters). "row R: MODE": 64 pixels
//   across which d runs from a to b (rows 7 and 8 with w 1 to 4): whether curve and clamp are per vertex or per pixel.
//   "MODE: 12 odd distances": d = nan -nan inf -inf -0 0 max -max, the smallest denormal, 1, -1, snan. "program, gen
//   0 1 2 3 6, off, register 3": 7 words, oFog = (5, 6, 7, 8) under each FOG_GEN_MODE, fog off, then the fog register.
//   "fixed, gen G, 64 places": the fixed pipeline's distance at 64 eye positions for FOG_GEN_MODE G (fog plane
//   (.5, -.25, 1, .125), FOG_COORD 5, specular alpha k/8).
// tx_twoside: two-sided colors. Cell k: bit 0 winding reversed, bit 1 LIGHT_TWO_SIDE_ENABLE, bit 2 front face
//   counterclockwise (fixed pipeline: bit 3 normal away). "program, back outputs written|not, register 4|5": 8 words,
//   oD0 (.1 .2 .3 .4), oD1 (.35 .45 .55 .65) and, if written, oB0 (.6 .7 .8 .9), oB1 (.95 .15 .25 .05); register 4 =
//   diffuse, 5 = specular. "fixed, register R, color material C": 16 words, light colors red for the front and green
//   for the back, scene ambient blue .25 front and .5 back, material alpha .75 / .375; C 1: diffuse from the vertex.
// tx_vsinit: what a vertex program starts with and leaves unwritten. "r0-r12 (oPos) unwritten, x y z w": 52 float
//   words, temporaries read by a program that has not written them (another wrote r0-r11 = c0-c11 = 1000 + n first);
//   "c[a0.x + 3], a0 unwritten (1012 on)": 4 floats. "OUT PART: written, then first, last": 3 pixels, OUT (oD0 oD1
//   oFog oT0-oT3, oT through pass-through stages) from a program writing every output, then the first and last of 8
//   cells drawn next by one writing oPos alone ("unwritten") or only the named components. "oD0|oD1 odd values": 16
//   words (nan -nan inf -inf -0 max -max denormal 1+ 2 -1 snan -snan 1- 1/512 ~1/510). "oD0 = k/4096, ...": RGB of 512
//   cells. "point, oPts mask M: ...": a point whose program writes oPts = (4, 8, 16, 32) through mask M, pixels lit.
// tx_current: vertex attributes' current values as a program reads them, "LABEL: x y z w" as float words. "as found,
//   vN": at the start. "FORM": the attribute set to (11, 12, 13, 14), then given by that method with 1 2 3 4 (floats),
//   3 -2 -32768 32767 (shorts) or bytes 40 01 FF 80. Then forms given in part, "array KIND drawn (4 vertices)" / "...
//   off after it" (v8 from an array, then the array off), and v8 given before, between and after immediate vertices.
// tx_csc: COLOR_SPACE_CONVERT (CONTROL0 bit 28) and the combiners. A 256x16 YUY2 texture (rows: 0 a Y ramp, 1 Cb, 2
//   Cr, 3 four colors 64 texels each, 4-7 random, tx_rng seed 6C8E9CF5h) drawn 1:1 under cases pass, half, title,
//   title d1 (see the section), convert 1 then 0: "CASE convert C row R: RGB of N" (N 256 for row 3, else 64). If
//   the conversion is at the fetch, half is the picture darker; if it is after the combiners, half turns green-dark.
// tx_yuv: YUY2 and UYVY (the same 256x16 bytes read both ways), CONTROL0 bit 28 (convert) on and off. Rows: 0 a Y
//   ramp, 1 U, 2 V, 3 Y 16 with U = V ramping, 4-11 random (tx_rng seed 6C8E9CF5), 12-15 chroma steps. "FMT convert C
//   row R: RGB of N": row R drawn 1:1 (rows 0-5 for YUY2 converted, else row 0; 256 pixels converted, 64 not); "FMT
//   convert C row 5: ARGB of 32": words. "FMT across chroma steps, nearest|bilinear: RGB of 96": u = 16 + k/8, row 13.
// tx_formats: what each format's texels read as. "FMT: ARGB of 64": a 64x1 texture ("L " = linear, else swizzled)
//   drawn 1:1; the first 32 texels step every field (16-bit: k << 11 | (2k + (k & 1)) << 5 | k | (k & 1) << 15;
//   32-bit: k * 08080808h + k * 10h; 8-bit: 8k + (k & 7)), the rest random (tx_rng seed 8F1BBCDCh + format index).
//   "FMT above zero|below zero: ARGB of N": bump formats with FILTER sign bits as named, shown plain and negated in
//   the combiner; N 256 (all), 64 (R6G5B5) or 68 (n = 0, 4 .. 252, then 255, 127, 129, 1). "bilinear plain|signed[
//   below zero]: ARGB of 65": between alternating texels 00407F81 and FFC1817F at u = 10.5 + k/64 texels.
// tx_edge, tx_edge_sw: the nearest filter on exact texel edges. "[sw ]CASE: texel red by x" (or "by y"): one red
//   byte a pixel (the texel picked), cases centers, edges, 2/5 across a 256-texel row and edges v down a column; "sw
//   2d edges: texel u<<4|v by pixel": 256 bytes over a 16x16 swizzled texture. tx_edge is a linear texture (texel
//   coordinates), tx_edge_sw a swizzled one (normalized). The screen lines count pixels at floor(u), one below, other.
// tx_wrap, tx_wrap_v: address modes 1-5 (wrap, mirror, clamp to edge, border with color 40FF8020, OpenGL clamp) on an
//   8x8 texture, texel (x, y) = alpha FF, red 16 + 32x, green 16 + 32y. tx_wrap: "swizzled|linear mode M
//   nearest|bilinear u = -12 + k/4": 130 alpha red pairs at v = 4.5 texels (linear: modes 3-5); "mode M fine u = -1 +
//   k/64" and "7 + k/64": 129 pairs, bilinear; "swizzled|linear nearest u = 3 + (k-32)/16384": 65 pairs, the texel
//   chosen at an edge; "cylinder off|on ends E: red of 64": a 64-texel ramp (red 4x) across 64 pixels between ends
//   .9/.1, .1/.9, .7/.3, .2/.6. tx_wrap_v: tx_wrap's swizzled runs down the texture (v, at u = 4.5): alpha green.
// tx_key: color keys and alpha kill ("control C": CONTROL0 bits 2:0, the key operation in 1:0, alpha kill in 2). An
//   8x1 texture: the key FF4080C0, the key with alpha 0, another color with alpha 0, another, the key, the key with
//   blue + 1, alpha 1, white; the target cleared to 12345678, which a killed pixel leaves. "FMT key K control C
//   nearest": 8 words; "... bilinear (.5 + k/8)": 57 ARGB samples. A8R8G8B8 under controls 0-7; other formats and
//   keys under control 1. "with the alpha test, control C": 8 words, alpha test greater than 0.
// tx_volume: 3D textures. "order of WxHxD, x fastest: 16-bit": each texel's memory index (green, blue bytes), read
//   x fastest. "DXT1|DXT3 WxHxD: green of block": a green byte a block (block n of memory is green n), by slice, row,
//   column. "CASE r = k/64 - .25: RGB": 97 samples of an 8x8x8 texture (red 255 on odd slices, green 255 on odd x,
//   blue 32 x slice) as r runs. "noise 4x4x4 at 1.5 + (x, y, z)/4: ARGB of 125": words, trilinear between random
//   texels, then "the noise, as stored" (64 words).
// tx_coords: coordinates far from 0, and q. A 64x64 texture: red 255 on odd columns, green 4 x column, blue 4 x row.
//   "N [-]2^P (0 for 2^0) + (10.5 + k/32)/64: red": 64 red bytes, bilinear, red the fraction (steps of 8) until u
//   loses bits; "interpolated N 2^P (0 in the first): red of 64": u interpolated over 64 pixels from N + 8.5/64 to N
//   + 12.5/64. "q cases: 12 with s t times q, 12 without": 24 words, q = 1, 2, 1e-3, 1e6, 1e-10, -1, -.5, 0, -0, inf,
//   nan, 1e-39. "odd s, repeat|clamp|linear clamp": 8 words, s = nan, inf, -inf, -0, max, -max, +-(2^23 + 1). "q row
//   R: column * 4 of 64": green bytes across 64 pixels, s and q interpolated between the ends in ends[R].
// tx_cube: cube maps of 8x8 faces: red 40 face + 10 (+x -x +y -y +z -z), green 16 + 32x, blue 16 + 32y.
//   "nearest|smooth: 27 directions, 3 edges of 64: RGB": the 27 directions with x, y, z each -1, 0, 1 (x fastest:
//   which face wins a tie), then 64 steps each across the edges +x/+y, +x/+z, -z/-y.
// tx_dot: DOT_RGBMAPPING. Stage 0 a 16x16 texture of byte n (red n, green 255 - n, blue n ^ 80h; for mappings 4 and 7
//   HILO words: edge values, then random); stage 1 a dot product with (m, 0, 0) and stage 2 dot ST with (0, m, 0),
//   addressing the identity picture. "mapping M x .9|14.4: red green of N": N pairs (256, or 128 for HILO); "mapping
//   M third x .9, x 14.4: of 128": HILO's third component, (0, 0, .9) in stage 1 and (0, 0, 14.4) in stage 2.
// tx_lights: fixed-pipeline lighting, diffuse shown, light color (1, 8, 64) where red green blue are x1 x8 x64.
//   "N.L = k/256, RGB x1 x8 x64": 257 samples. "normals, as given|normalized": 10 words (the normals listed in the
//   code, light along (.6, 0, .8)). "direction length*10 L: W": an infinite light along (0, 0, L/10). "local L: ...":
//   40 RGB samples, a local light at (0, 0, d) over a vertex at the eye, attenuation and range set L of locals[].
//   "eye E light type T: control ...": 6 words, specular under each LIGHT_CONTROL, vertex at (3, 0, -4), eye at (0,
//   0, 0) or (1, 0, 2), light infinite (1) or local (2). "diffuse under color material 0, 10, 20, 54", "specular
//   under the same": 4 words, where alpha comes from.
// tx_points: "point case C: A across from X, D down from Y, N pixels": one fixed-pipeline point at (200.5, 200.5) with
//   cases[C]'s point parameters (0A30h) and eye distance: pixels lit along row 200 from x = X, down column 200 from
//   y = Y, and in all.
// pts_size: "point, SET_POINT_SIZE S, oPts P: A across from X, D down from Y, N pixels": one point at (320.5, 240.5)
//   from a program writing oPts = P (4 32 63 64 100 300), SET_POINT_SIZE S (8 1 64, eighths of a pixel): pixels lit
//   along row 240 from x = X, down column 320 from y = Y, and in all.
// tx_palette: a 256x1 palette-index texture of index n, entry n = (A n, R n, G 255 - n, B n ^ 55h). "palette length
//   code L: alpha red of 256": under SET_TEXTURE_PALETTE length code 0-3 (256, 128, 64, 32 entries), what past the
//   end reads. "bilinear 16.5 and 100.5 + k/16: ARGB of 34": words, filtered between indices.
// tx_dxt_dither: DXT1 at all 16 texel positions, and whether a dither follows the texel or the screen. Blocks 0-127 of
//   tx_dxt_colors set 0 (four colors) with every index 2, then 3, and set 1 (three colors) index 2: "...: blocks
//   0-127, 16 texels RGB", each block's texels row by row. For four colors index 2 also: drawn at (1, 2) ("N of 2048
//   texels changed"), magnified 2x (texels changed, and texels whose 2x2 pixels differ) and "magnified 2x: row 0
//   texels 0-63, 2x2 pixels RGB".

// ---------------------------------------------------------------- drawing
typedef struct { float pos[4], d0[4], d1[4], fog[4], t[4][4]; } tx_vertex_t; // 128 bytes
#define TX_VERTS 8192
#define TX_POOL (3u << 20)
#define TX_SMOOTH 0x02022000u // minify and magnify: the four nearest texels
#define TX_NEAREST 0x01012000u
#define TX_ON 0x4003ffc0u // CONTROL0: on, LOD 0 to 4095/256
static tx_vertex_t *tx_v;
static uint8_t *tx_pool;
static uint32_t tx_v_p, tx_pool_p, tx_pool_used, tx_seed;
static unsigned tx_n;
static int tx_waits;

static uint32_t tx_rng(void) { tx_seed ^= tx_seed << 13; tx_seed ^= tx_seed >> 17; tx_seed ^= tx_seed << 5; return tx_seed; }
static int tx_bad(void) { return raster_timeouts != tx_waits || raster_timeouts >= 3; } // the GPU stopped
static void tx_idle(void)
{
    if (tx_bad()) return;
    raster_idle();
    if (!tx_bad()) pb_reset();
}
// Memory for a texture: each its own, so no texel cache holds another's.
static uint8_t *tx_alloc(uint32_t bytes, uint32_t *physical)
{
    bytes = (bytes + 1023) & ~1023u;
    if (tx_pool_used + bytes > TX_POOL) tx_pool_used = 0;
    uint8_t *at = tx_pool + tx_pool_used;
    *physical = tx_pool_p + tx_pool_used;
    tx_pool_used += bytes;
    memset(at, 0, bytes);
    return at;
}
static uint32_t tx_swizzle(uint32_t x, uint32_t y, uint32_t z, int lx, int ly, int lz)
{
    uint32_t at = 0;
    int shift = 0;
    for (int bit = 0; bit < 12; bit++) {
        if (bit < lx) at |= (x >> bit & 1) << shift++;
        if (bit < ly) at |= (y >> bit & 1) << shift++;
        if (bit < lz) at |= (z >> bit & 1) << shift++;
    }
    return at;
}
static uint32_t *tx_pushf(uint32_t *p, uint32_t method, const float *v, int n)
{
    pb_push(p, method, n);
    memcpy(p + 1, v, (size_t)n * 4);
    return p + 1 + n;
}
static void tx_put1(uint32_t method, uint32_t value)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, method, value);
    pb_end(p);
}
static void tx_putf(uint32_t method, float value) { tx_put1(method, as_word(value)); }
static void tx_put3f(uint32_t method, float a, float b, float c)
{
    const float v[3] = {a, b, c};
    uint32_t *p = pb_begin();
    p = tx_pushf(p, method, v, 3);
    pb_end(p);
}
static void tx_put4f(uint32_t method, float a, float b, float c, float d)
{
    const float v[4] = {a, b, c, d};
    uint32_t *p = pb_begin();
    p = tx_pushf(p, method, v, 4);
    pb_end(p);
}

// oPos = v0, oD0 = v3, oD1 = v4, oFog = v5, oT0-oT3 = v9-v12; mask: which outputs, in this order.
static const uint8_t tx_outputs[8][2] = {{0, 0}, {3, 3}, {4, 4}, {5, 5}, {9, 9}, {10, 10}, {11, 11}, {12, 12}};
static void tx_program(unsigned mask)
{
    static vprog_t p;
    unsigned last = 0;
    p.n = 0;
    for (unsigned k = 0; k < 8; k++) if (mask >> k & 1) last = k;
    for (unsigned k = 0; k <= last; k++)
        if (mask >> k & 1)
            vs_emit(&p, MAC_MOV, 0, src(MUX_V, tx_outputs[k][1], SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, tx_outputs[k][0], 15, 0, k == last);
    upload_program(p.words, p.n);
}
static void tx_arrays(int fixed) // fixed: the fog member is the normal, texture 3 the weights
{
    uint32_t *p = pb_begin();
    pb_push(p++, NV097_SET_VERTEX_DATA_ARRAY_FORMAT, 16);
    for (int k = 0; k < 16; k++) {
        int size = k == 0 || k == 3 || k == 4 || (k >= 9 && k <= 12) ? 4 : 0;
        if (k == 5 && !fixed) size = 4;
        if (k == 2 && fixed) size = 3;
        if (k == 1 && fixed) size = 4;
        if (k == 12 && fixed) size = 0;
        *p++ = size ? (uint32_t)sizeof(tx_vertex_t) << 8 | (uint32_t)size << 4 | 2 : 2;
    }
    const uint32_t array = NV097_SET_VERTEX_DATA_ARRAY_OFFSET;
    p = pb_push1(p, array + 0 * 4, tx_v_p);
    p = pb_push1(p, array + 1 * 4, tx_v_p + 112);
    p = pb_push1(p, array + 2 * 4, tx_v_p + 48);
    p = pb_push1(p, array + 3 * 4, tx_v_p + 16);
    p = pb_push1(p, array + 4 * 4, tx_v_p + 32);
    p = pb_push1(p, array + 5 * 4, tx_v_p + 48);
    for (uint32_t k = 0; k < 4; k++) p = pb_push1(p, array + (9 + k) * 4, tx_v_p + 64 + k * 16);
    pb_end(p);
}
static void tx_clear(void) { raster_clear(1, 0, 0); }
// The final combiner shows one register; the general stage does nothing.
static void tx_show(uint32_t code)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, code, (code | 0x10) << 8);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_ICW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_OCW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_ICW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_OCW, 0);
    p = pb_push1(p, NV097_SET_COMBINER_CONTROL, 1);
    pb_end(p);
}
// A register negated in the general stage (signed negate, times one minus zero): what is below zero in it.
static void tx_show_negated(uint32_t code)
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x0c, 0x1c00);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_ICW, (0xe0u | code) << 24 | 0x20u << 16);
    p = pb_push1(p, NV097_SET_COMBINER_COLOR_OCW, 0xc0);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_ICW, (0xf0u | code) << 24 | 0x30u << 16);
    p = pb_push1(p, NV097_SET_COMBINER_ALPHA_OCW, 0xc0);
    p = pb_push1(p, NV097_SET_COMBINER_CONTROL, 1);
    pb_end(p);
}
// The fog factor in every channel: the fog register's alpha times one.
static void tx_show_fog(void)
{
    tx_show(0);
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x13200000, 0x1300);
    pb_end(p);
}
static void tx_stages(uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_SHADER_STAGE_PROGRAM, s0 | s1 << 5 | s2 << 10 | s3 << 15);
    p = pb_push1(p, NV097_SET_SHADER_OTHER_STAGE_INPUT, 0);
    pb_end(p);
}
static uint32_t tx_format(uint32_t color, uint32_t levels, uint32_t lu, uint32_t lv)
{
    return 0x29u | color << 8 | levels << 16 | lu << 20 | lv << 24;
}
static void tx_bind(int stage, uint32_t offset, uint32_t format, uint32_t address, uint32_t control0, uint32_t pitch, uint32_t filter, uint32_t rect)
{
    const uint32_t at = (uint32_t)stage * 64;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_TEXTURE_OFFSET + at, offset, format);
    p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS + at, address);
    p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0 + at, control0);
    // A swizzled bind (pitch 0, rect 0) leaves CONTROL1 and IMAGE_RECT alone, as Direct3D does: the console refuses
    // both at 0 (DATA_ERROR) and drops the method after each.
    if (pitch) p = pb_push1(p, NV097_SET_TEXTURE_CONTROL1 + at, pitch << 16);
    p = pb_push1(p, NV097_SET_TEXTURE_FILTER + at, filter);
    if (rect) p = pb_push1(p, NV097_SET_TEXTURE_IMAGE_RECT + at, rect);
    pb_end(p);
}
// The setup every texture section runs first. Each step is written to the state file with the GPU idle after it, so
// if the GPU refuses one (and stops the console), the last step written names it.
static void tx_step(const char *what)
{
    tx_idle();
    state_add("step", what);
}
static void tx_setup(void)
{
    state_add("step", "tx_setup");
    raster_setup(0);
    tx_step("raster_setup");
    raster_texturing(TEXTURE_NONE, 0);
    tx_step("raster_texturing");
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 0);
    tx_put1(NV097_SET_DEPTH_TEST_ENABLE, 0);
    tx_step("depth");
    tx_arrays(0);
    tx_step("tx_arrays");
    tx_program(0xff);
    tx_step("tx_program");
    tx_show(8);
    tx_step("tx_show");
    tx_clear();
    tx_step("tx_clear");
    tx_n = 0;
}
static int tx_begin(const char *name)
{
    if (!section_begin(name)) return 0;
    if (!gpu_ready(name)) { section_end(name); return 0; } // a fresh GPU if an earlier section stopped it
    tx_waits = raster_timeouts;
    tx_seed = 0x2545f491u;
    tx_setup();
    return 1;
}
// Back to what the sections of other files expect, where gpu_base does not see to it.
static void tx_end(const char *name)
{
    if (!tx_bad()) {
        tx_idle();
        tx_show(8);
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_TRANSFORM_EXECUTION_MODE, 2 | 1 << 2);
        p = pb_push1(p, NV097_SET_SHADOW_COMPARE_FUNC, 0);
        p = pb_push1(p, NV097_SET_SHADOW_ZSLOPE_THRESHOLD, 0x7f800000);
        p = pb_push1(p, NV097_SET_DOT_RGBMAPPING, 0);
        p = pb_push1(p, NV097_SET_LIGHT_TWO_SIDE_ENABLE, 0);
        p = pb_push1(p, NV097_SET_LIGHT_ENABLE_MASK, 0);
        p = pb_push1(p, NV097_SET_CONTROL0, 0x00100001);
        p = pb_push1(p, NV097_SET_FOG_ENABLE, 0);
        p = pb_push1(p, NV097_SET_FOG_GEN_MODE, 0);
        p = pb_push1(p, NV097_SET_SKIN_MODE, 0);
        p = pb_push1(p, 0x03a4, 0); // no normalization
        for (uint32_t stage = 0; stage < 4; stage++) {
            p = pb_push1(p, NV097_SET_TEXTURE_CONTROL0 + stage * 64, 0x0003ffc0);
            p = pb_push1(p, NV097_SET_TEXTURE_ADDRESS + stage * 64, 0x00030303);
            p = pb_push1(p, NV097_SET_TEXTURE_FILTER + stage * 64, TX_SMOOTH);
        }
        pb_end(p);
        p = pb_begin();
        pb_push(p++, NV097_SET_TEXGEN_S, 16);
        for (int k = 0; k < 16; k++) *p++ = 0;
        pb_push(p++, NV097_SET_TEXTURE_MATRIX_ENABLE, 4);
        for (int k = 0; k < 4; k++) *p++ = 0;
        pb_end(p);
        tx_idle();
    } else {
        data("GPU STOPPED\r\n");
        out("%s: the GPU stopped", name);
    }
    section_end(name);
}
static tx_vertex_t *tx_corner(double x, double y)
{
    static tx_vertex_t spare;
    tx_vertex_t *v = tx_n < TX_VERTS ? &tx_v[tx_n++] : &spare;
    const tx_vertex_t start = {{(float)x, (float)y, 0, 1}, {1, 1, 1, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}, {{0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}}};
    *v = start;
    return v;
}
static void tx_tex(tx_vertex_t *v, int stage, double s, double t, double r, double q)
{
    v->t[stage][0] = (float)s; v->t[stage][1] = (float)t; v->t[stage][2] = (float)r; v->t[stage][3] = (float)q;
}
static void tx_draw_range(unsigned first, unsigned count, uint32_t primitive)
{
    if (tx_bad() || !count) return;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, primitive);
    unsigned chunks = 0;
    for (unsigned at = first; at < first + count; at += 252) {
        const unsigned n = first + count - at < 252 ? first + count - at : 252;
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (n - 1) << 24 | at);
        if (++chunks % 24 == 0) { pb_end(p); p = pb_begin(); }
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
}
static void tx_draw(void)
{
    tx_draw_range(0, tx_n, NV097_SET_BEGIN_END_OP_QUADS);
    tx_idle();
    tx_n = 0;
}
// The vertices kept, for another draw under another state.
static void tx_draw_again(void)
{
    tx_draw_range(0, tx_n, NV097_SET_BEGIN_END_OP_QUADS);
    tx_idle();
}
static uint32_t tx_px(int x, int y) { return ((volatile uint32_t *)raster_color)[y * SURFACE_W + x]; }

// Small cells, 4x4, 160 across: the same coordinates at every corner of each.
static tx_vertex_t *tx_cell(unsigned cell, double s, double t, double r, double q)
{
    const double x = cell % 160 * 4, y = cell / 160 * 4;
    tx_vertex_t *first = &tx_v[tx_n < TX_VERTS ? tx_n : 0];
    for (int k = 0; k < 4; k++)
        tx_tex(tx_corner(x + (k == 1 || k == 2 ? 4 : 0), y + (k >= 2 ? 4 : 0)), 0, s, t, r, q);
    return first;
}
static uint32_t tx_cell_px(unsigned cell) { return tx_px((int)(cell % 160 * 4 + 1), (int)(cell / 160 * 4 + 1)); }

// ---------------------------------------------------------------- output
static uint8_t tx_bytes[16384];
static uint32_t tx_words[4096];
static void tx_hex(const char *label, const uint8_t *b, unsigned n) // bytes as hex, 96 a line
{
    data("%s %u\r\n", label, n);
    for (unsigned at = 0; at < n; at += 96) {
        char text[200];
        unsigned used = 0;
        for (unsigned k = at; k < at + 96 && k < n; k++) used += (unsigned)snprintf(text + used, sizeof text - used, "%02X", b[k]);
        data("%s\r\n", text);
    }
}
static void tx_hex_px(const char *label, unsigned first, unsigned count, uint32_t channels) // a cell's channels, AARRGGBB picked by a mask of bytes
{
    unsigned n = 0;
    for (unsigned k = 0; k < count; k++) {
        const uint32_t c = tx_cell_px(first + k);
        for (int b = 3; b >= 0; b--)
            if (channels >> (b * 8) & 1 && n < sizeof tx_bytes) tx_bytes[n++] = (uint8_t)(c >> (b * 8));
    }
    tx_hex(label, tx_bytes, n);
}
static void tx_words_px(const char *label, unsigned first, unsigned count)
{
    for (unsigned k = 0; k < count && k < 4096; k++) tx_words[k] = tx_cell_px(first + k);
    data_words(label, tx_words, count < 4096 ? count : 4096);
}

// ---------------------------------------------------------------- tx_lod_b: the level of detail
// A texture whose levels are each one color: red 255 on odd levels and blue on even ones, green the
// level times 16. Between two levels red and blue show how far, so the level is a byte's fraction.
static void tx_fill_mips(uint8_t *to, int lw, int lh, int stripes)
{
    uint32_t *at = (uint32_t *)to;
    for (int level = 0; level <= (lw > lh ? lw : lh); level++) {
        const int w = lw > level ? 1 << (lw - level) : 1, h = lh > level ? 1 << (lh - level) : 1;
        for (int k = 0; k < w * h; k++) {
            uint32_t c = 0xff000000u | (level & 1 ? 0xff0000u : 0xffu) | (uint32_t)level * 16 << 8;
            if (stripes) c = level ? 0xff00ff00u : 0xff000000u | ((uint32_t)k & 1 ? 0xff0000u : 0u); // swizzled: bit 0 is x's
            *at++ = c;
        }
    }
}
// An 8x8 cell, 80 across, over which stage 0's coordinate moves by four derivatives (texels a pixel)
// about the center of its pixel (3, 3), the one read.
static void tx_jac(unsigned cell, double ux, double vx, double uy, double vy, double u0, double v0, double iw, double ih)
{
    const double x = cell % 80 * 8, y = cell / 80 * 8;
    for (int k = 0; k < 4; k++) {
        const double dx = (k == 1 || k == 2 ? 8 : 0) - 3.5, dy = (k >= 2 ? 8 : 0) - 3.5;
        tx_tex(tx_corner(x + dx + 3.5, y + dy + 3.5), 0, (u0 + ux * dx + uy * dy) * iw, (v0 + vx * dx + vy * dy) * ih, 0, 1);
    }
}
static uint32_t tx_jac_px(unsigned cell) { return tx_px((int)(cell % 80 * 8 + 3), (int)(cell / 80 * 8 + 3)); }
static void tx_jac_dump(const char *label, unsigned count) // red, green
{
    unsigned n = 0;
    for (unsigned k = 0; k < count && n + 2 <= sizeof tx_bytes; k++) {
        const uint32_t c = tx_jac_px(k);
        tx_bytes[n++] = (uint8_t)(c >> 16);
        tx_bytes[n++] = (uint8_t)(c >> 8);
    }
    tx_hex(label, tx_bytes, n);
}
static uint32_t tx_mips_p; // 128x128, 8 levels
static void tx_mips(void)
{
    if (tx_mips_p) return;
    tx_fill_mips(tx_alloc(128 * 128 * 4 * 4 / 3 + 64, &tx_mips_p), 7, 7, 0);
}
static void tx_bind_mips(uint32_t filter, uint32_t control0)
{
    tx_bind(0, tx_mips_p, tx_format(0x06, 8, 7, 7), 0x00010101, control0, 0, filter, 0);
}
#define TX_TRILINEAR 0x02062000u
// Derivatives of every kind: axes, diagonals, a rotation, stretches, then at random; in 1/16 texel a pixel.
#define TX_JACS 320
static int tx_jacs[TX_JACS][4];
static void tx_jac_list(void)
{
    unsigned n = 0;
    for (int k = 0; k < 4; k++)
        for (int s = 1; s <= 3; s++) { memset(tx_jacs[n], 0, 16); tx_jacs[n++][k] = (s * 2 - 1 + (s == 1)) * 16; } // 2, 3, 5 of one entry
    static const int8_t diagonals[12][4] = {{1, 1, 0, 0}, {0, 0, 1, 1}, {1, 0, 1, 0}, {0, 1, 0, 1}, {1, 1, 1, 1}, {1, -1, 1, 1},
                                            {1, 1, -1, 1}, {1, 0, 0, 1}, {2, 1, 0, 0}, {1, 2, 2, 1}, {3, 1, 1, 3}, {-1, 0, 0, -1}};
    for (int k = 0; k < 12; k++, n++)
        for (int i = 0; i < 4; i++) tx_jacs[n][i] = diagonals[k][i] * 48;
    for (int degrees = 0; degrees <= 90; degrees += 5, n++) { // a turn, 4 texels a pixel both ways
        const double c = cos(degrees * 3.14159265358979 / 180) * 64, s = sin(degrees * 3.14159265358979 / 180) * 64;
        tx_jacs[n][0] = (int)floor(c + 0.5); tx_jacs[n][1] = (int)floor(s + 0.5);
        tx_jacs[n][2] = -tx_jacs[n][1]; tx_jacs[n][3] = tx_jacs[n][0];
    }
    for (int k = 0; k <= 16; k++, n++) { tx_jacs[n][0] = 64; tx_jacs[n][1] = tx_jacs[n][2] = 0; tx_jacs[n][3] = k * 4; }
    for (int degrees = 0; degrees <= 90; degrees += 5, n++) { // one axis alone turned, 5 texels a pixel
        tx_jacs[n][0] = (int)floor(cos(degrees * 3.14159265358979 / 180) * 80 + 0.5);
        tx_jacs[n][1] = (int)floor(sin(degrees * 3.14159265358979 / 180) * 80 + 0.5);
        tx_jacs[n][2] = tx_jacs[n][3] = 0;
    }
    tx_seed = 0x9e3779b9u;
    for (; n < TX_JACS; n++)
        for (int i = 0; i < 4; i++) {
            const uint32_t r = tx_rng();
            const int size = (int)(16 + r % 16) << (r >> 8 & 3);
            tx_jacs[n][i] = (r >> 16 & 7) == 0 ? 0 : r >> 20 & 1 ? -size : size;
        }
}
static void tx_jac_run(const char *label, unsigned count, double u0, double v0, double iw, double ih)
{
    for (unsigned k = 0; k < count; k++)
        tx_jac(k, tx_jacs[k][0] / 16.0, tx_jacs[k][1] / 16.0, tx_jacs[k][2] / 16.0, tx_jacs[k][3] / 16.0, u0, v0, iw, ih);
    tx_draw();
    tx_jac_dump(label, count);
    tx_clear();
}
static void tx_lod_b(void)
{
    if (!tx_begin("tx_lod_b")) return;
    tx_mips();
    tx_jac_list();
    data("derivatives du/dx dv/dx du/dy dv/dy, 1/16 texel a pixel\r\n");
    for (unsigned k = 0; k < TX_JACS; k += 8) {
        char text[256];
        unsigned used = 0;
        for (unsigned i = k; i < k + 8; i++)
            used += (unsigned)snprintf(text + used, sizeof text - used, "%d,%d,%d,%d ", tx_jacs[i][0], tx_jacs[i][1], tx_jacs[i][2], tx_jacs[i][3]);
        data("%s\r\n", text);
    }
    tx_stages(1, 0, 0, 0);
    tx_bind_mips(TX_TRILINEAR, TX_ON);
    tx_jac_run("128x128: red green", TX_JACS, 64, 64, 1.0 / 128, 1.0 / 128);
    uint32_t wide_p, tall_p;
    tx_fill_mips(tx_alloc(128 * 32 * 4 * 2, &wide_p), 7, 5, 0);
    tx_fill_mips(tx_alloc(128 * 32 * 4 * 2, &tall_p), 5, 7, 0);
    tx_bind(0, wide_p, tx_format(0x06, 8, 7, 5), 0x00010101, TX_ON, 0, TX_TRILINEAR, 0);
    tx_jac_run("128x32: red green", 128, 64, 16, 1.0 / 128, 1.0 / 32);
    tx_bind(0, tall_p, tx_format(0x06, 8, 5, 7), 0x00010101, TX_ON, 0, TX_TRILINEAR, 0);
    tx_jac_run("32x128: red green", 128, 16, 64, 1.0 / 32, 1.0 / 128);
    poll_pads();
    // 64x4 pixels across which w (then the texture's q) runs from 1 to 8 (u from 0 to 512 texels on the surface's
    // plane).
    tx_bind_mips(TX_TRILINEAR, TX_ON);
    for (int kind = 0; kind < 4; kind++) {
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, down = k >= 2;
            tx_vertex_t *v = tx_corner(8 + right * 64, 8 + kind * 16 + down * 8);
            const double w = right ? 8 : 1, u = right ? 4 : 0, y = down ? 1.0 / 512 : 0;
            if (kind == 0) { v->pos[3] = (float)w; tx_tex(v, 0, u, y, 0, 1); }
            else if (kind == 1) tx_tex(v, 0, u, y, 0, w);
            else if (kind == 2) tx_tex(v, 0, u * 2, y * 2, 0, 2); // q 2 everywhere: a 1 is the same
            else { v->pos[3] = (float)w; tx_tex(v, 0, u * w, y * w, 0, w); } // w and q
        }
    }
    tx_draw();
    for (int kind = 0; kind < 4; kind++) {
        unsigned n = 0;
        for (int y = 2; y < 6; y++)
            for (int x = 0; x < 64; x++) {
                const uint32_t c = tx_px(8 + x, 8 + kind * 16 + y);
                tx_bytes[n++] = (uint8_t)(c >> 16);
                tx_bytes[n++] = (uint8_t)(c >> 8);
            }
        static const char *const names[4] = {"w 1-8: 4 rows of 64, red green", "q 1-8", "q 2", "w and q 1-8"};
        tx_hex(names[kind], tx_bytes, n);
    }
    tx_clear();
    poll_pads();
    // Where minification starts: red stripes sampled at a quarter past a texel's edge: 0 nearest, 64 bilinear. Scale
    // (32+k)/64.
    uint32_t stripes_p, plain_p, linear_p;
    tx_fill_mips(tx_alloc(128 * 128 * 4 * 4 / 3 + 64, &stripes_p), 7, 7, 1);
    tx_fill_mips(tx_alloc(64 * 64 * 4 * 4 / 3 + 64, &plain_p), 6, 6, 1);
    uint32_t *linear = (uint32_t *)tx_alloc(64 * 64 * 4, &linear_p);
    for (int k = 0; k < 64 * 64; k++) linear[k] = 0xff000000u | (k & 1 ? 0xff0000u : 0u);
    static const struct { const char *name; int texture; uint32_t filter; } switches[] = {
        {"swizzled min linear mag nearest", 1, 0x01022000}, {"swizzled min nearest mag linear", 1, 0x02012000},
        {"linear min linear mag nearest", 2, 0x01022000},   {"linear min nearest mag linear", 2, 0x02012000},
        {"mips min 3 mag linear", 0, 0x02032000},           {"mips min 4 mag nearest", 0, 0x01042000},
        {"mips min 5 mag linear", 0, 0x02052000},           {"mips min 6 mag nearest", 0, 0x01062000},
        {"swizzled min linear mag nearest bias .5", 1, 0x01022080}, {"swizzled min linear mag nearest bias -.5", 1, 0x01023f80},
        {"mips min 6 mag nearest bias .5", 0, 0x01062080},  {"mips min 6 mag nearest bias -.5", 0, 0x01063f80},
    };
    for (unsigned s = 0; s < sizeof switches / sizeof switches[0]; s++) {
        const int texture = switches[s].texture;
        if (texture == 0) tx_bind(0, stripes_p, tx_format(0x06, 8, 7, 7), 0x00010101, TX_ON, 0, switches[s].filter, 0);
        else if (texture == 1) tx_bind(0, plain_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON, 0, switches[s].filter, 0);
        else tx_bind(0, linear_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 256, switches[s].filter, 64 << 16 | 64);
        const double t = texture == 0 ? 1.0 / 128 : texture == 1 ? 1.0 / 64 : 1;
        for (unsigned k = 0; k < 96; k++) tx_jac(k, (k + 32) / 64.0, 0, 0, (k + 32) / 64.0, 32.25, 32.5, t, t);
        tx_draw();
        tx_jac_dump(switches[s].name, 96);
        tx_clear();
    }
    poll_pads();
    // The nearest level (MIN 3 and 4): scale 1 + k/32.
    for (uint32_t min = 3; min <= 4; min++) {
        tx_bind_mips(0x02002000u | min << 16, TX_ON);
        for (unsigned k = 0; k < 224; k++) tx_jac(k, 1 + k / 32.0, 0, 0, 1 + k / 32.0, 64, 64, 1.0 / 128, 1.0 / 128);
        tx_draw();
        tx_jac_dump(min == 3 ? "min 3 scale 1+k/32" : "min 4 scale 1+k/32", 224);
        tx_clear();
    }
    out("level of detail, derivatives: written");
    tx_end("tx_lod_b");
}

// ---------------------------------------------------------------- tx_lodbias: the LOD bias as Direct3D writes it
// SET_TEXTURE_FILTER bits 12:0 are the LOD bias, signed, in 1/256. Direct3D writes 02063B01 for a trilinear filter
// with a bias of -5.0 (1B01h = -1279/256) and 02063C01 for -4.0; 02043C01 is the same bias under minify filter 4.
// Each bias gets one row of 33 cells over "mips", the texel footprint running from 1 to 256 texels a pixel (LOD 0 to
// 8 in quarter steps): the green of a cell's read pixel is 16 x the level sampled.
static const uint32_t lb_biases[] = {0x0000, 0x1f01, 0x1e01, 0x1d01, 0x1c01, 0x1b01};
static const char *const lb_names[] = {"0", "-1", "-2", "-3", "-4", "-5"};
#define LB_CELLS 33 // LOD k/4, k = 0..32
static void lb_row(const char *label, uint32_t filter)
{
    const double t = 1.0 / 128;
    tx_bind_mips(filter, TX_ON);
    for (unsigned k = 0; k < LB_CELLS; k++) {
        const double scale = pow(2.0, k / 4.0);
        tx_jac(k, scale, 0, 0, scale, 64, 64, t, t);
    }
    tx_draw();
    tx_jac_dump(label, LB_CELLS);
    // The screen line: the level (green / 16) at LOD 0, 2, 4, 5, 6 and 7.
    static const unsigned at[] = {0, 8, 16, 20, 24, 28};
    char text[96];
    unsigned used = (unsigned)snprintf(text, sizeof text, "%s:", label);
    for (unsigned i = 0; i < sizeof at / sizeof *at; i++) {
        const uint32_t c = tx_jac_px(at[i]);
        used += (unsigned)snprintf(text + used, sizeof text - used, " %u.%02u", (unsigned)((c >> 8) & 0xff) / 16,
                                   (unsigned)((c >> 8) & 0xff) % 16 * 100 / 16);
    }
    out("%s", text);
    tx_clear();
    poll_pads();
}
static void tx_lodbias(void)
{
    if (!tx_begin("tx_lodbias")) return;
    tx_mips_p = 0; // a fresh copy: the pool may have wrapped over the one the earlier sections made
    tx_mips();
    tx_stages(1, 0, 0, 0);
    out("LOD bias: level read at LOD 0 2 4 5 6 7");
    for (unsigned b = 0; b < sizeof lb_biases / sizeof *lb_biases; b++) {
        char label[48];
        snprintf(label, sizeof label, "bias %s (%04X)", lb_names[b], (unsigned)lb_biases[b]);
        lb_row(label, TX_TRILINEAR | lb_biases[b]);
    }
    lb_row("lodbias_c01 02043C01", 0x02043c01u);
    tx_bind_mips(TX_TRILINEAR, TX_ON);
    tx_end("tx_lodbias");
}

// ---------------------------------------------------------------- tx_aniso: anisotropy
static void tx_aniso(void)
{
    if (!tx_begin("tx_aniso")) return;
    tx_mips();
    tx_stages(1, 0, 0, 0);
    const double t = 1.0 / 128;
    static const char *const axes[3] = {"u", "v", "45"};
    // The level: 2 texels a pixel one way, 2r the other, r = 1 + k/4 to 16.
    for (int axis = 0; axis < 3; axis++)
        for (uint32_t level = 0; level < 4; level++) {
            tx_bind_mips(TX_TRILINEAR, TX_ON | level << 4);
            for (unsigned k = 0; k < 61; k++) {
                const double minor = 2, major = 2 * (1 + k / 4.0), d = 0.70710678118654752;
                if (axis == 0) tx_jac(k, major, 0, 0, minor, 64, 64, t, t);
                else if (axis == 1) tx_jac(k, minor, 0, 0, major, 64, 64, t, t);
                else tx_jac(k, major * d, major * d, -minor * d, minor * d, 64, 64, t, t);
            }
            tx_draw();
            char label[48];
            snprintf(label, sizeof label, "level axis %s aniso %u", axes[axis], (unsigned)level);
            tx_jac_dump(label, 61);
            tx_clear();
        }
    poll_pads();
    // The taps: one white column (and, in green, row) of 64; 1 texel a pixel across the other way; sampled n/8 texel
    // from it.
    uint32_t column_p;
    uint32_t *column = (uint32_t *)tx_alloc(64 * 64 * 4, &column_p);
    for (uint32_t y = 0; y < 64; y++)
        for (uint32_t x = 0; x < 64; x++)
            column[tx_swizzle(x, y, 0, 6, 6, 0)] = 0xff000000u | (x == 32 ? 0xff0000u : 0u) | (y == 32 ? 0xff00u : 0u);
    static const float ratios[] = {2, 3, 4, 8};
    for (int axis = 0; axis < 2; axis++)
        for (uint32_t level = 0; level < 4; level++)
            for (unsigned r = 0; r < 4; r++) {
                if (level == 0 && r) continue; // all the same
                tx_bind(0, column_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON | level << 4, 0, TX_SMOOTH, 0);
                for (unsigned k = 0; k < 129; k++) {
                    const double at = 32.5 + ((int)k - 64) / 8.0;
                    if (axis == 0) tx_jac(k, ratios[r], 0, 0, 1, at, 10.5, 1.0 / 64, 1.0 / 64);
                    else tx_jac(k, 1, 0, 0, ratios[r], 10.5, at, 1.0 / 64, 1.0 / 64);
                }
                tx_draw();
                for (unsigned k = 0; k < 129; k++) tx_bytes[k] = (uint8_t)(tx_jac_px(k) >> (axis ? 8 : 16));
                char label[48];
                snprintf(label, sizeof label, "taps axis %s aniso %u ratio %d", axes[axis], (unsigned)level, (int)ratios[r]);
                tx_hex(label, tx_bytes, 129);
                tx_clear();
            }
    out("anisotropy: written");
    tx_end("tx_aniso");
}

// ---------------------------------------------------------------- tx_dxt: DXT palettes
static uint32_t tx_565(uint32_t r, uint32_t g, uint32_t b) { return r << 11 | g << 5 | b; }
// A 128x128 texture of 32x32 blocks, texel n of each row index n, drawn 1:1.
static void tx_dxt_draw(uint32_t offset, uint32_t color)
{
    tx_clear();
    tx_bind(0, offset, tx_format(color, 1, 7, 7), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, down = k >= 2;
        tx_tex(tx_corner(right * 128, down * 128), 0, right, down, 0, 1);
    }
    tx_draw();
}
static void tx_dxt_colors(int set, uint32_t k, uint32_t *c0, uint32_t *c1)
{
    const uint32_t g = k * 37 & 4095, b = k;
    uint32_t r0, r1;
    if (set == 0) { // red 0 over red 1
        uint32_t n = k % 496;
        for (r0 = 1; n >= r0; r0++) n -= r0;
        r1 = n;
    } else if (set == 1) { // red 0 no more than red 1
        uint32_t n = k % 528;
        for (r1 = 0; n > r1; r1++) n -= r1 + 1;
        r0 = n;
    } else { r0 = k * 41 & 31; r1 = (k * 41 & 1023) >> 5; }
    *c0 = tx_565(r0, g & 63, b & 31);
    *c1 = tx_565(r1, g >> 6, b >> 5);
}
static void tx_dxt(void)
{
    if (!tx_begin("tx_dxt")) return;
    tx_stages(1, 0, 0, 0);
    static const struct { const char *name; uint32_t color; int set; } sets[] = {
        {"DXT1 c0 over c1", 0x0c, 0}, {"DXT1 c0 not over c1", 0x0c, 1}, {"DXT3", 0x0e, 2}, {"DXT5", 0x0f, 2},
    };
    static uint8_t first[6144];
    for (int s = 0; s < 4; s++) {
        uint32_t offset;
        const uint32_t block = sets[s].color == 0x0c ? 8 : 16;
        uint8_t *at = tx_alloc(1024 * block, &offset);
        for (uint32_t k = 0; k < 1024; k++, at += block) {
            uint32_t c0, c1;
            tx_dxt_colors(sets[s].set, k, &c0, &c1);
            uint32_t *w = (uint32_t *)at;
            if (block == 16) { w[0] = 0xffffffffu; w[1] = 0xffffffffu; w += 2; }
            w[0] = c1 << 16 | c0;
            w[1] = 0xe4e4e4e4u;
        }
        tx_dxt_draw(offset, sets[s].color);
        uint32_t all_and[4] = {~0u, ~0u, ~0u, ~0u}, all_or[4] = {0, 0, 0, 0};
        unsigned n = 0;
        for (int k = 0; k < 1024; k++)
            for (int index = 0; index < 4; index++) {
                const uint32_t c = tx_px(k % 32 * 4 + index, k / 32 * 4 + 1);
                all_and[index] &= c;
                all_or[index] |= c;
                if (index < 2 || (s == 1 && index == 3)) continue; // three colors: the fourth is one value, in the words above
                for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(c >> (b * 8));
            }
        char label[64];
        snprintf(label, sizeof label, "%s: index 0-3 and, or", sets[s].name);
        uint32_t words[8];
        for (int k = 0; k < 4; k++) { words[k] = all_and[k]; words[4 + k] = all_or[k]; }
        data_words(label, words, 8);
        snprintf(label, sizeof label, "%s: RGB of index 2%s a block", sets[s].name, s == 1 ? "" : ", 3");
        if (s == 3 && !memcmp(first, tx_bytes, n)) data("%s: as DXT3's\r\n", label);
        else tx_hex(label, tx_bytes, n);
        if (s == 2) memcpy(first, tx_bytes, n);
        poll_pads();
    }
    // The endpoints: 64 of them, index 0 (c0 = k) and 1 (c1 = 63 - k), DXT1 and DXT3.
    for (int s = 0; s < 2; s++) {
        uint32_t offset;
        const uint32_t block = s ? 16 : 8;
        uint8_t *at = tx_alloc(1024 * block, &offset);
        for (uint32_t k = 0; k < 64; k++) {
            uint32_t *w = (uint32_t *)(at + k * block);
            if (block == 16) { w[0] = 0x76543210u; w[1] = 0xfedcba98u; w += 2; } // and the 16 alphas
            w[0] = tx_565((63 - k) & 31, 63 - k, (63 - k) >> 1) << 16 | tx_565(k & 31, k, k >> 1);
            w[1] = 0xe4e4e4e4u;
        }
        tx_dxt_draw(offset, s ? 0x0e : 0x0c);
        unsigned n = 0;
        for (int k = 0; k < 64; k++)
            for (int index = 0; index < 2; index++)
                for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(tx_px(k % 32 * 4 + index, k / 32 * 4) >> (b * 8));
        tx_hex(s ? "DXT3 endpoints: RGB c0 = k, c1 = 63-k" : "DXT1 endpoints: RGB c0 = k, c1 = 63-k", tx_bytes, n);
        if (s) {
            for (int k = 0; k < 16; k++) tx_bytes[k] = (uint8_t)(tx_px(k % 4, k / 4) >> 24);
            tx_hex("DXT3 alphas 0-15", tx_bytes, 16);
        }
    }
    poll_pads();
    // DXT5 alphas: two endpoints and the eight codes' alphas.
    uint32_t offset;
    uint8_t *at = tx_alloc(1024 * 16, &offset);
    static uint8_t ends[512][2];
    static const uint8_t special[16][2] = {{255, 0}, {0, 255}, {0, 0}, {255, 255}, {128, 127}, {127, 128}, {1, 0}, {0, 1},
                                           {255, 254}, {254, 255}, {7, 0}, {0, 7}, {5, 0}, {0, 5}, {200, 100}, {100, 200}};
    tx_seed = 0x7f4a7c15u;
    for (int k = 0; k < 512; k++) {
        const uint32_t r = tx_rng();
        ends[k][0] = k < 16 ? special[k][0] : (uint8_t)(r >> 8);
        ends[k][1] = k < 16 ? special[k][1] : (uint8_t)(r >> 20);
        uint8_t *b = at + k * 16;
        uint64_t codes = 0;
        for (int texel = 0; texel < 16; texel++) codes |= (uint64_t)(texel & 7) << (texel * 3);
        b[0] = ends[k][0];
        b[1] = ends[k][1];
        for (int i = 0; i < 6; i++) b[2 + i] = (uint8_t)(codes >> (i * 8));
    }
    tx_dxt_draw(offset, 0x0f);
    unsigned n = 0;
    for (int k = 0; k < 512; k++) {
        tx_bytes[n++] = ends[k][0];
        tx_bytes[n++] = ends[k][1];
        for (int code = 0; code < 8; code++) tx_bytes[n++] = (uint8_t)(tx_px(k % 32 * 4 + code % 4, k / 32 * 4 + code / 4) >> 24);
    }
    tx_hex("DXT5 alphas: a0 a1, codes 0-7", tx_bytes, n);
    out("DXT: written");
    tx_end("tx_dxt");
}

// ---------------------------------------------------------------- tx_kernel: the convolution filters
static void tx_kernel(void)
{
    if (!tx_begin("tx_kernel")) return;
    // One white texel, (32, 32) of 64x64 linear: sampled at (dx, dy)/4 texel from its center, -3 to 3.
    uint32_t dot_p;
    uint32_t *dot = (uint32_t *)tx_alloc(64 * 64 * 4, &dot_p);
    for (int k = 0; k < 64 * 64; k++) dot[k] = 0xff000000u;
    dot[32 * 64 + 32] = 0xffffffffu;
    tx_stages(1, 0, 0, 0);
    static const struct { const char *name; uint32_t filter; float scale; int whole; } cases[] = {
        {"bilinear mag", 0x02022000, 1, 1},       {"quincunx mag", 0x04072000, 1, 1},       {"gaussian mag", 0x04074000, 1, 1},
        {"quincunx min s2", 0x04072000, 2, 1},    {"gaussian min s2", 0x04074000, 2, 1},    {"quincunx s.5", 0x04072000, 0.5f, 0},
        {"gaussian s.5", 0x04074000, 0.5f, 0},    {"quincunx s4", 0x04072000, 4, 0},        {"gaussian s4", 0x04074000, 4, 0},
        {"bilinear min s2", 0x02022000, 2, 0},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        tx_bind(0, dot_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 256, cases[c].filter, 64 << 16 | 64);
        char label[48];
        const double s = cases[c].scale;
        if (cases[c].whole) {
            for (unsigned k = 0; k < 625; k++) tx_jac(k, s, 0, 0, s, 32.5 + (k % 25 - 12.0) / 4, 32.5 + (k / 25 - 12.0) / 4, 1, 1);
            tx_draw();
            for (unsigned k = 0; k < 625; k++) tx_bytes[k] = (uint8_t)(tx_jac_px(k) >> 16);
            snprintf(label, sizeof label, "%s 25x25", cases[c].name);
            tx_hex(label, tx_bytes, 625);
            tx_clear();
        }
        // One row through the texel's center and one half a texel over, in sixteenths.
        for (unsigned k = 0; k < 194; k++)
            tx_jac(k, s, 0, 0, s, 32.5 + (k % 97 - 48.0) / 16, 32.5 + (k / 97) * 0.5, 1, 1);
        tx_draw();
        for (unsigned k = 0; k < 194; k++) tx_bytes[k] = (uint8_t)(tx_jac_px(k) >> 16);
        snprintf(label, sizeof label, "%s rows", cases[c].name);
        tx_hex(label, tx_bytes, 194);
        tx_clear();
        poll_pads();
    }
    // Hashed texels: the weighted sum's rounding, sampled at 64 texel centers and 64 texel corners.
    uint32_t ramp_p;
    uint32_t *ramp = (uint32_t *)tx_alloc(64 * 64 * 4, &ramp_p);
    for (uint32_t k = 0; k < 64 * 64; k++) { const uint32_t h = (k * 2654435761u) >> 8; ramp[k] = 0xff000000u | (h & 0xffffff); }
    static const uint32_t filters[3] = {0x02022000, 0x04072000, 0x04074000};
    static const char *const names[3] = {"noise bilinear: RGB at centers, then corners", "noise quincunx", "noise gaussian"};
    for (int f = 0; f < 3; f++) {
        tx_bind(0, ramp_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 256, filters[f], 64 << 16 | 64);
        for (unsigned k = 0; k < 128; k++) {
            const double half = k < 64 ? 0.5 : 0;
            tx_jac(k, 1, 0, 0, 1, 20 + k % 8 + half, 20 + k / 8 % 8 + half, 1, 1);
        }
        tx_draw();
        unsigned n = 0;
        for (unsigned k = 0; k < 128; k++)
            for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(tx_jac_px(k) >> (b * 8));
        tx_hex(names[f], tx_bytes, n);
        tx_clear();
    }
    out("quincunx, gaussian: written");
    tx_end("tx_kernel");
}

// ---------------------------------------------------------------- tx_shadow: shadow maps
// A 256x64 depth buffer of its own, drawn with bands of depths: rows 0-7 1000, 8-15 large, 16-23 1000
// left of column 32 and 3000 from it, 24-31 a mixed number, 32-39 0, 40-47 the most, 48-55 as 16-23 but
// split again at row 52 (3000 left, 1000 right), 56-63 1000.
static uint32_t tx_depth_p[2];
static uint32_t tx_band(int z16, int band)
{
    static const uint32_t bands[2][4] = {{1000, 16000000, 0x123456, 16777215}, {1000, 60000, 0x1234, 65535}};
    return band == 0 ? bands[z16][0] : band == 1 ? bands[z16][1] : band == 3 ? bands[z16][2] : band == 5 ? bands[z16][3] : band == 4 ? 0 : 1000;
}
static void tx_shadow_source(int z16)
{
    if (!tx_depth_p[z16]) tx_alloc(256 * 64 * 4, &tx_depth_p[z16]);
    raster_setup(z16);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 1);
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, 256 << 16, 64 << 16);
    p = pb_push1(p, NV097_SET_SURFACE_PITCH, z16 ? 512u << 16 | 1280 : 1024u << 16 | 2560);
    p = pb_push1(p, NV097_SET_SURFACE_ZETA_OFFSET, tx_depth_p[z16]);
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, 255 << 16, 63 << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, z16 ? 1000 : 1000 << 8, 0, 0xf3);
    pb_end(p);
    raster_begin();
    for (int band = 0; band < 8; band++) {
        if (band == 2 || band == 6) {
            raster_flat(0, band * 8, 32, band * 8 + 8, 1000, 1.0f);
            raster_flat(32, band * 8, 256, band * 8 + 8, 3000, 1.0f);
        } else raster_flat(0, band * 8, 256, band * 8 + 8, tx_band(z16, band), 1.0f);
    }
    raster_flat(0, 52, 32, 56, 3000, 1.0f);
    raster_flat(32, 52, 256, 56, 1000, 1.0f);
    raster_draw();
}
static void tx_bind_depth(int z16, uint32_t filter, uint32_t address)
{
    tx_bind(0, tx_depth_p[z16], tx_format(z16 ? 0x30 : 0x2e, 1, 0, 0), address, TX_ON, z16 ? 512 : 1024, filter, 256 << 16 | 64);
}
static void tx_shadow_masks(const char *what, int z16, uint32_t mode, double base, double step, double row, double q)
{
    uint32_t masks[16] = {0}, odd = 0;
    for (uint32_t func = 0; func < 8; func++) {
        tx_put1(NV097_SET_SHADOW_COMPARE_FUNC, func);
        tx_stages(mode, 0, 0, 0);
        tx_clear();
        for (unsigned k = 0; k < 64; k++) tx_cell(k, 8.5 * q, row * q, (base + ((int)k - 32) * step) * q, q);
        tx_draw();
        for (unsigned k = 0; k < 64; k++) {
            const uint32_t c = tx_cell_px(k);
            if ((c & 0xff) >= 0x80) masks[func * 2 + (k >> 5)] |= 1u << (k & 31);
            if (c != 0 && c != 0xffffffffu) odd = c;
        }
    }
    char label[96];
    snprintf(label, sizeof label, "Z%d mode %u %s: funcs 0-7, 64 bits each; odd %08X", z16 ? 16 : 24, (unsigned)mode, what, (unsigned)odd);
    data_words(label, masks, 16);
}
static void tx_shadow(void)
{
    if (!tx_begin("tx_shadow")) return;
    for (int z16 = 0; z16 < 2; z16++) {
        tx_shadow_source(z16);
        tx_setup();
        tx_bind_depth(z16, TX_NEAREST, 0x00030303);
        tx_shadow_masks("1000 by 1/16", z16, 2, 1000, 1.0 / 16, 4.5, 1);
        tx_shadow_masks("1000 by 1/16 q 3", z16, 2, 1000, 1.0 / 16, 4.5, 3);
        tx_shadow_masks("large by 1", z16, 2, tx_band(z16, 1), 1, 12.5, 1);
        tx_shadow_masks("mixed by 1/4", z16, 2, tx_band(z16, 3), 0.25, 28.5, 1);
        tx_shadow_masks("0 by 1/16", z16, 2, 0, 1.0 / 16, 36.5, 1);
        tx_shadow_masks("most by 1/4", z16, 2, tx_band(z16, 5), 0.25, 44.5, 1);
        tx_shadow_masks("most by 1000000", z16, 2, tx_band(z16, 5), 1000000, 44.5, 1);
        tx_shadow_masks("1000 by 1/16", z16, 1, 1000, 1.0 / 16, 4.5, 1);
        tx_shadow_masks("1000 q -1", z16, 2, 1000, 1.0 / 16, 4.5, -1);
        poll_pads();
        // The edge between 1000 and 3000 filtered: across n/32 texel (33), references 500, 1500, 2000, 2500, 3500,
        // functions 1 and 3.
        tx_bind_depth(z16, TX_SMOOTH, 0x00030303);
        tx_stages(2, 0, 0, 0);
        static const float references[5] = {500, 1500, 2000, 2500, 3500};
        for (int down = 0; down < 2; down++)
            for (uint32_t func = 1; func <= 3; func += 2) {
                tx_put1(NV097_SET_SHADOW_COMPARE_FUNC, func);
                tx_clear();
                for (unsigned k = 0; k < 165; k++) {
                    const double f = (k % 33) / 32.0;
                    if (down) tx_cell(k, 16.5, 51.5 + f, references[k / 33], 1); // 1000 over 3000
                    else tx_cell(k, 31.5 + f, 20.5, references[k / 33], 1);
                }
                tx_draw();
                char label[64];
                snprintf(label, sizeof label, "Z%d edge %s func %u: red 5 x 33", z16 ? 16 : 24, down ? "down" : "across", (unsigned)func);
                tx_hex_px(label, 0, 165, 0x00010000);
                tx_words_px("ARGB of reference 2000's 33", 66, 33);
            }
        // The four corners of (32, 52): 1000 3000 / 3000 1000, at 9 x 9 places, function 3, reference 2000.
        tx_put1(NV097_SET_SHADOW_COMPARE_FUNC, 3);
        tx_clear();
        for (unsigned k = 0; k < 81; k++) tx_cell(k, 31.5 + (k % 9) / 8.0, 51.5 + (k / 9) / 8.0, 2000, 1);
        tx_draw();
        tx_hex_px(z16 ? "Z16 corner 9x9" : "Z24 corner 9x9", 0, 81, 1);
        // Minified (2 texels a pixel), and only one of the filters smooth.
        static const struct { uint32_t filter; float scale; } mixes[4] = {{TX_SMOOTH, 2}, {0x01022000, 1}, {0x01022000, 2}, {0x02012000, 1}};
        for (int m = 0; m < 4; m++) {
            tx_bind_depth(z16, mixes[m].filter, 0x00030303);
            tx_clear();
            for (unsigned k = 0; k < 33; k++) tx_jac(k, mixes[m].scale, 0, 0, mixes[m].scale, 31.5 + k / 32.0, 20.5, 1, 1);
            for (unsigned k = 0; k < 33 * 4; k++) tx_v[k].t[0][2] = 2000;
            tx_draw();
            for (unsigned k = 0; k < 33; k++) tx_bytes[k] = (uint8_t)tx_jac_px(k);
            char label[48];
            snprintf(label, sizeof label, "Z%d filter %08X scale %d", z16 ? 16 : 24, (unsigned)mixes[m].filter, (int)mixes[m].scale);
            tx_hex(label, tx_bytes, 33);
        }
        poll_pads();
        // Outside the map: border (4) with four colors, then mode 5; references 500, 1500 and the most.
        static const uint32_t borders[4] = {0, 0xffffffff, 0x00ffffff, 0x80000000};
        for (int b = 0; b < 5; b++) {
            tx_bind_depth(z16, TX_NEAREST, b == 4 ? 0x00050505 : 0x00040404);
            tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, b < 4 ? borders[b] : 0);
            tx_clear();
            for (unsigned k = 0; k < 12; k++) {
                static const double outs[4][2] = {{-4.5, 4.5}, {300.5, 4.5}, {8.5, -4.5}, {8.5, 80.5}};
                const double top = tx_band(z16, 5);
                tx_cell(k, outs[k % 4][0], outs[k % 4][1], k / 4 == 0 ? 500 : k / 4 == 1 ? 1500 : top, 1);
            }
            tx_draw();
            char label[48];
            snprintf(label, sizeof label, "Z%d outside %d: ARGB 3 refs x 4 sides", z16 ? 16 : 24, b);
            tx_words_px(label, 0, 12);
        }
        tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0);
        // SET_SHADOW_ZSLOPE_THRESHOLD: 64 pixels across which the reference passes the depth with a slope; function 3.
        tx_bind_depth(z16, TX_NEAREST, 0x00030303);
        static const float thresholds[6] = {0, 1, 8, 64, 1024, 1e30f};
        static const float slopes[4] = {0.25f, 4, 32, 256};
        const double base = tx_band(z16, 3);
        uint32_t rows[48 * 2];
        tx_clear();
        for (unsigned k = 0; k < 24; k++)
            for (int c = 0; c < 4; c++) {
                const int right = c == 1 || c == 2, down = c >= 2;
                tx_tex(tx_corner(8 + right * 64, 8 + k * 8 + down * 4), 0, 100 + right * 64, 28.5, base + (right ? 32 : -32) * slopes[k % 4], 1);
            }
        for (unsigned k = 0; k < 24; k++) {
            tx_putf(NV097_SET_SHADOW_ZSLOPE_THRESHOLD, thresholds[k / 4]);
            tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
        }
        tx_idle();
        tx_n = 0;
        memset(rows, 0, sizeof rows);
        for (unsigned k = 0; k < 24; k++)
            for (int x = 0; x < 64; x++)
                if ((tx_px(8 + x, 9 + (int)k * 8) & 0xff) >= 0x80) rows[k * 2 + (unsigned)(x >> 5)] |= 1u << (x & 31);
        data_words(z16 ? "Z16 zslope: 6 thresholds x 4 slopes x 64 bits" : "Z24 zslope: 6 thresholds x 4 slopes x 64 bits", rows, 48);
        tx_putf(NV097_SET_SHADOW_ZSLOPE_THRESHOLD, as_float(0x7f800000));
    }
    out("shadow maps: written");
    tx_end("tx_shadow");
}

// ---------------------------------------------------------------- tx_bump: bump environment maps
// Stage 1's texture answers with the texel sampled: 256x256, red its column, green its row.
static uint32_t tx_identity_p, tx_identity_linear_p;
static void tx_identity(void)
{
    if (tx_identity_p) return;
    uint32_t *at = (uint32_t *)tx_alloc(256 * 256 * 4, &tx_identity_p), *linear = (uint32_t *)tx_alloc(256 * 256 * 4, &tx_identity_linear_p);
    for (uint32_t y = 0; y < 256; y++)
        for (uint32_t x = 0; x < 256; x++) {
            at[tx_swizzle(x, y, 0, 8, 8, 0)] = 0xff000040u | x << 16 | y << 8;
            linear[y * 256 + x] = 0xff000040u | x << 16 | y << 8;
        }
}
static void tx_bump_matrix(int stage, float a, float b, float c, float d, float scale, float offset)
{
    const float v[6] = {a, b, c, d, scale, offset};
    uint32_t *p = pb_begin();
    p = tx_pushf(p, NV097_SET_TEXTURE_SET_BUMP_ENV_MAT + (uint32_t)stage * 64, v, 6);
    pb_end(p);
}
enum { TX_BUMP_G8B8, TX_BUMP_ARGB, TX_BUMP_R6G5B5 };
// 16x16 texels: texel n holds the byte n as du (and dv and luminance by which).
static uint32_t tx_bump_texture(int kind, int which)
{
    uint32_t offset;
    uint8_t *at = tx_alloc(16 * 16 * 4, &offset);
    for (uint32_t n = 0; n < 256; n++) {
        const uint32_t du = which & 1 ? n : 0, dv = which & 2 ? n : 0, lum = which & 4 ? n : 0;
        const uint32_t texel = tx_swizzle(n & 15, n >> 4, 0, 4, 4, 0);
        if (kind == TX_BUMP_G8B8) ((uint16_t *)at)[texel] = (uint16_t)(dv << 8 | du);
        else if (kind == TX_BUMP_R6G5B5) ((uint16_t *)at)[texel] = (uint16_t)((lum & 63) << 10 | (dv & 31) << 5 | (du & 31));
        else ((uint32_t *)at)[texel] = 0xff000000u | lum << 16 | dv << 8 | du;
    }
    return offset;
}
static void tx_bump_bind(int kind, uint32_t offset, uint32_t sign)
{
    static const uint32_t colors[3] = {0x28, 0x06, 0x27};
    tx_bind(0, offset, tx_format(colors[kind], 1, 4, 4), 0x00010101, TX_ON, 0, TX_NEAREST | sign, 0);
}
static void tx_bump_run(const char *label, unsigned count, double s, double t, double q, uint32_t channels)
{
    tx_clear();
    for (unsigned n = 0; n < count; n++) {
        tx_vertex_t *v = tx_cell(n, ((n & 15) + 0.5) / 16, (n / 16 + 0.5) / 16, 0, 1);
        for (int k = 0; k < 4; k++) tx_tex(v + k, 1, s, t, 0, q);
    }
    tx_draw();
    tx_hex_px(label, 0, count, channels);
}
static void tx_bump(void)
{
    if (!tx_begin("tx_bump")) return;
    tx_identity();
    tx_show(9);
    tx_stages(1, 6, 0, 0);
    tx_bind(1, tx_identity_p, tx_format(0x06, 1, 8, 8), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    const double u = 0.5 / 256;
    static const struct { const char *name; int kind, which; uint32_t sign; unsigned count; } runs[] = {
        {"G8B8 du", TX_BUMP_G8B8, 1, 0, 256},       {"G8B8 dv", TX_BUMP_G8B8, 2, 0, 256},        {"G8B8 du signed", TX_BUMP_G8B8, 1, 0xf0000000, 256},
        {"ARGB du", TX_BUMP_ARGB, 1, 0, 256},       {"ARGB du signed", TX_BUMP_ARGB, 1, 0xf0000000, 256},
        {"ARGB dv signed BG", TX_BUMP_ARGB, 2, 0xc0000000, 256},
        {"R6G5B5 du", TX_BUMP_R6G5B5, 1, 0, 32},    {"R6G5B5 dv", TX_BUMP_R6G5B5, 2, 0, 32},     {"R6G5B5 du signed BG", TX_BUMP_R6G5B5, 1, 0xc0000000, 32},
        {"R6G5B5 dv signed BG", TX_BUMP_R6G5B5, 2, 0xc0000000, 32},
    };
    for (unsigned r = 0; r < sizeof runs / sizeof runs[0]; r++) {
        tx_bump_bind(runs[r].kind, tx_bump_texture(runs[r].kind, runs[r].which), runs[r].sign);
        for (int fine = 0; fine < 2; fine++) {
            const float m = fine ? 1.8f : 0.9f; // the console refuses 14.4 (DATA_ERROR)
            const int dv = runs[r].which == 2;
            tx_bump_matrix(1, dv ? 0 : m, 0, dv ? m : 0, 0, 1, 0);
            char label[64];
            snprintf(label, sizeof label, "%s x %s: red", runs[r].name, fine ? "1.8" : ".9");
            tx_bump_run(label, runs[r].count, u, u, 1, 0x00010000);
        }
        poll_pads();
    }
    // Which entry does what: du = dv = n, one entry at 0.25.
    const uint32_t both = tx_bump_texture(TX_BUMP_G8B8, 3);
    tx_bump_bind(TX_BUMP_G8B8, both, 0);
    for (int k = 0; k < 4; k++) {
        tx_bump_matrix(1, k == 0 ? 0.25f : 0, k == 1 ? 0.25f : 0, k == 2 ? 0.25f : 0, k == 3 ? 0.25f : 0, 1, 0);
        char label[32];
        snprintf(label, sizeof label, "entry %d, n 0-127", k);
        tx_bump_run(label, 128, u, u, 1, 0x00010100);
    }
    // du alone against dv alone for the off-diagonal entries.
    tx_bump_bind(TX_BUMP_G8B8, tx_bump_texture(TX_BUMP_G8B8, 1), 0);
    tx_bump_matrix(1, 0, 0.25f, 0.5f, 0, 1, 0);
    tx_bump_run("du alone, entries 1 .25, 2 .5", 128, u, u, 1, 0x00010100);
    // q: the coordinates (0.5, 0.25) at q 1, 2, 0.5, 4, -1, 0.
    tx_bump_matrix(1, 0.9f, 0, 0, 0, 1, 0);
    static const float qs[6] = {1, 2, 0.5f, 4, -1, 0};
    for (int k = 0; k < 6; k++) {
        char label[32];
        snprintf(label, sizeof label, "q*100 %d", (int)(qs[k] * 100));
        tx_bump_run(label, 64, 0.5 + u, 0.25 + u, qs[k], 0x00010100);
    }
    // A linear stage 1: coordinates in texels, the matrix too?
    tx_bind(1, tx_identity_linear_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 1024, TX_NEAREST, 256 << 16 | 256);
    tx_bump_matrix(1, 1.8f, 0, 0, 0, 1, 0); // the console refuses 100 (DATA_ERROR)
    tx_bump_run("linear, matrix 1.8", 256, 120.5, 4.5, 1, 0x00010100);
    tx_bump_matrix(1, 0.4f, 0, 0, 0, 1, 0);
    tx_bump_run("linear, matrix .4", 256, 120.5, 4.5, 1, 0x00010100);
    tx_bump_run("linear, matrix .4, q 2", 64, 120.5, 4.5, 2, 0x00010100);
    poll_pads();
    // The luminance form: stage 1 one color (A 80, R FF, G 80, B 20), the luminance byte n (red), scale and offset.
    uint32_t solid_p;
    uint32_t *solid = (uint32_t *)tx_alloc(16 * 16 * 4, &solid_p);
    for (int k = 0; k < 256; k++) solid[k] = 0x80ff8020u;
    tx_bind(1, solid_p, tx_format(0x06, 1, 4, 4), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    tx_stages(1, 7, 0, 0);
    static const float lums[8][2] = {{1, 0}, {2, 0}, {0.5f, 0.25f}, {-1, 1}, {4, 0}, {1, 0.5f}, {1, -0.5f}, {0, 2}};
    for (int kind = 0; kind < 3; kind++) {
        const int texture = kind == 2 ? TX_BUMP_R6G5B5 : TX_BUMP_ARGB;
        tx_bump_bind(texture, tx_bump_texture(texture, 4), kind == 1 ? 0xf0000000 : 0); // 1: luminance read signed too
        for (int k = 0; k < (kind == 1 ? 2 : 8); k++) {
            tx_bump_matrix(1, 0, 0, 0, 0, lums[k][0], lums[k][1]);
            tx_clear();
            const unsigned count = kind == 2 ? 64 : 65;
            for (unsigned c = 0; c < count; c++) {
                const unsigned n = kind == 2 ? c : c < 64 ? c * 4 : 255;
                tx_cell(c, ((n & 15) + 0.5) / 16, (n / 16 + 0.5) / 16, 0, 1);
            }
            tx_draw();
            char label[64];
            snprintf(label, sizeof label, "luminance %s scale*100 %d offset*100 %d: ARGB", kind == 0 ? "ARGB" : kind == 1 ? "ARGB signed" : "R6G5B5",
                     (int)(lums[k][0] * 100), (int)(lums[k][1] * 100));
            tx_hex_px(label, 0, count, 0x01010101);
        }
    }
    tx_bump_matrix(1, 0, 0, 0, 0, 0, 0);
    out("bump maps: written");
    tx_end("tx_bump");
}

// ---------------------------------------------------------------- tx_none: a stage with nothing to sample
static void tx_none(void)
{
    if (!tx_begin("tx_none")) return;
    uint32_t solid_p;
    uint32_t *solid = (uint32_t *)tx_alloc(8 * 8 * 4, &solid_p);
    for (int k = 0; k < 64; k++) solid[k] = 0x60a0c040u;
    static const struct { const char *name; uint32_t s0, s1, s2, s3, on; } cases[] = {
        {"none, off", 0, 0, 0, 0, 0},
        {"none, on", 0, 0, 0, 0, 15},
        {"2d, on", 1, 1, 1, 1, 15},
        {"2d on, then none", 1, 0, 0, 0, 15},
        {"none, then 2d on", 0, 1, 1, 1, 14},
        {"pass through", 4, 4, 4, 4, 0},
        {"clip plane", 5, 5, 5, 5, 0},
        {"2d, dot, dot st on", 1, 17, 9, 0, 5},
        {"2d, dependent ar on", 1, 15, 16, 0, 7},
    };
    const unsigned count = sizeof cases / sizeof cases[0];
    for (unsigned c = 0; c < count; c++) {
        tx_stages(cases[c].s0, cases[c].s1, cases[c].s2, cases[c].s3);
        for (int stage = 0; stage < 4; stage++)
            tx_bind(stage, solid_p, tx_format(0x06, 1, 3, 3), 0x00010101, cases[c].on >> stage & 1 ? TX_ON : 0x0003ffc0, 0, TX_NEAREST, 0);
        tx_clear();
        for (unsigned r = 0; r < 4; r++) {
            tx_vertex_t *v = tx_cell(r, 0.25, 0.5, 0.75, 1);
            for (int k = 0; k < 4; k++) {
                tx_tex(v + k, 1, 0.1, 0.2, 0.3, 0.4);
                tx_tex(v + k, 2, 1.5, 0.6, 0.002, 2);
                tx_tex(v + k, 3, 0.9, 0.7, 0.5, 0.3);
            }
        }
        for (unsigned r = 0; r < 4; r++) {
            tx_show(8 + r);
            tx_draw_range(r * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
        }
        tx_idle();
        tx_n = 0;
        tx_words_px(cases[c].name, 0, 4);
    }
    // PASS_THROUGH's rounding and ends: s from -0.1 to 1.1 in 1/1024ths.
    tx_stages(4, 0, 0, 0);
    tx_show(8);
    tx_clear();
    for (unsigned k = 0; k < 1229; k++) tx_cell(k, (k - 102.0) / 1024, (k - 102.0) / 256, -(k / 1024.0), k / 1024.0);
    tx_draw();
    tx_hex_px("pass through s = (k-102)/1024: red", 0, 1229, 0x00010000);
    tx_hex_px("pass through t = (k-102)/256: green", 0, 400, 0x00000100);
    tx_hex_px("pass through r = -k/1024: blue", 0, 64, 1);
    tx_show_negated(8);
    tx_clear();
    for (unsigned k = 0; k < 65; k++) tx_cell(k, -(k / 64.0), (k - 32.0) / 8, 0, -(k / 64.0));
    tx_draw();
    tx_words_px("pass through negated s = -k/64, t = (k-32)/8, q = -k/64", 0, 65);
    out("stages without a texture: written");
    tx_end("tx_none");
}
// ---------------------------------------------------------------- the fixed pipeline
static void tx_matrix(uint32_t method, const float *m)
{
    uint32_t *p = pb_begin();
    p = tx_pushf(p, method, m, 16);
    pb_end(p);
}
static const float tx_unit[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
static const float tx_at_origin[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}; // every vertex at the eye
static void tx_light(uint32_t at, float a, float b, float c) { tx_put3f(0x1000 + at, a, b, c); } // light 0's
// Positions as given (the composite matrix is the identity), no matrix on the eye's side either, one infinite
// light along z with no color, separate specular.
static void tx_fixed_setup(void)
{
    tx_setup();
    tx_arrays(1);
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_EXECUTION_MODE, 4);
    p = pb_push1(p, NV097_SET_LIGHTING_ENABLE, 1);
    p = pb_push1(p, NV097_SET_LIGHT_CONTROL, 1);
    p = pb_push1(p, 0x0298, 0); // no color material
    p = pb_push1(p, NV097_SET_SPECULAR_ENABLE, 1);
    p = pb_push1(p, NV097_SET_LIGHT_ENABLE_MASK, 1);
    p = pb_push1(p, 0x03a4, 0); // no normalization
    p = pb_push1(p, 0x09cc, 0); // texture coordinates generated from a local viewer
    pb_push(p++, NV097_SET_TEXGEN_S, 16);
    for (int k = 0; k < 16; k++) *p++ = 0;
    pb_push(p++, NV097_SET_TEXTURE_MATRIX_ENABLE, 4);
    for (int k = 0; k < 4; k++) *p++ = 0;
    pb_end(p);
    tx_matrix(0x0680, tx_unit); // composite
    tx_matrix(0x0480, tx_unit); // model view, its inverse
    tx_matrix(0x0580, tx_unit);
    tx_put4f(NV097_SET_VIEWPORT_OFFSET, 0, 0, 0, 0);
    tx_put4f(NV097_SET_EYE_POSITION, 0, 0, 0, 1);
    tx_put3f(NV097_SET_SCENE_AMBIENT_COLOR, 0, 0, 0);
    tx_put3f(NV097_SET_MATERIAL_EMISSION, 0, 0, 0);
    tx_putf(NV097_SET_MATERIAL_ALPHA, 1);
    tx_light(0x00, 0, 0, 0);
    tx_light(0x0c, 0, 0, 0);
    tx_light(0x18, 0, 0, 0);
    tx_putf(0x1024, 1e30f);
    tx_light(0x28, 0, 0, 1); // half vector, direction
    tx_light(0x34, 0, 0, 1);
    tx_light(0x40, 0, 0, 1); // spot falloff, direction, position, attenuation
    tx_put4f(0x104c, 0, 0, 0, 1);
    tx_light(0x5c, 0, 0, 1);
    tx_light(0x68, 1, 0, 0);
    const float shine[6] = {0, 0, 1, 0, 0, 1};
    p = pb_begin();
    p = tx_pushf(p, 0x09e0, shine, 6);
    pb_end(p);
}
static void tx_normal(tx_vertex_t *v, float x, float y, float z)
{
    for (int k = 0; k < 4; k++) { v[k].fog[0] = x; v[k].fog[1] = y; v[k].fog[2] = z; }
}

// ---------------------------------------------------------------- tx_spec: the specular and spot curves
static const float tx_curves[18][6] = {
    {0, 0, 1, 0, 0, 1},                      {-0.75f, -1.5f, 1.75f, -0.5f, -1.5f, 2.0f}, {-0.5f, 0, 0, 0, 0, 0},
    {0, 0.5f, 0, 0, 0, 0},                   {0, 0, 0.5f, 0, 0, 0},                      {-0.5f, 0.25f, 0.25f, 0, 0, 1},
    {-0.9f, -3, 3.1f, -0.8f, -3, 3.2f},      {-0.99f, -0.5f, 0.51f, -0.98f, -0.5f, 0.52f}, {-0.9f, -3, 3.1f, 0, 0, 0},
    {0, 0, 0, -0.9f, -3, 3.1f},              {0.5f, 0.5f, 1, 0.5f, 0.5f, 1},             {-0.75f, -1.5f, 1.75f, -0.9f, -3, 3.1f},
    {-0.5f, -1, 1.5f, 0, 0, 1},              {0, 0, 1, -0.5f, -1, 1.5f},                 {0.3f, 0.8f, 0.5f, 0, 0, 1},
    {-0.25f, -0.5f, 1.25f, -0.25f, -0.5f, 1.25f}, {0, -1, 2, 0, -1, 2},                  {-0.5f, 0, 0.5f, 0, 0, 1},
};
static void tx_spec(void)
{
    if (!tx_begin("tx_spec")) return;
    tx_fixed_setup();
    tx_show(5);
    tx_light(0x18, 1, 8, 64);
    poll_pads();
    // One curve with the normal past 1 and below 0, the light behind (N.L < 0, N.H > 0), and not separate: the
    // diffuse color.
    uint32_t *p = pb_begin();
    p = tx_pushf(p, 0x09e0, tx_curves[1], 6);
    pb_end(p);
    tx_clear();
    static const float normals[6][3] = {{0, 0, 1.5f}, {0, 0, -1}, {0, 0, 0}, {0, 0, 2}, {0, 0, 0.9f}, {0, 0, 1}};
    for (unsigned k = 0; k < 6; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), normals[k][0], normals[k][1], normals[k][2]);
    tx_draw_again();
    tx_words_px("normals 1.5 -1 0 2 .9 1", 0, 6);
    tx_light(0x34, 0, 0, -1); // N.L below 0
    tx_draw_again();
    tx_words_px("the same, the light behind", 0, 6);
    tx_light(0x34, 0, 0, 1);
    tx_put1(NV097_SET_LIGHT_CONTROL, 0);
    tx_draw_again();
    tx_words_px("not separate: specular", 0, 6);
    tx_show(4);
    tx_draw_again();
    tx_words_px("not separate: diffuse", 0, 6);
    tx_put1(NV097_SET_LIGHT_CONTROL, 1);
    tx_put1(NV097_SET_SPECULAR_ENABLE, 0);
    tx_draw_again();
    tx_words_px("separate, specular off: diffuse", 0, 6);
    tx_show(5);
    tx_draw_again();
    tx_words_px("separate, specular off: specular", 0, 6);
    tx_put1(NV097_SET_SPECULAR_ENABLE, 1);
    tx_n = 0;
    // The spot's falloff: every vertex at the eye, light at (0,0,1), its cone the constant alone (w = k/32, 0 to 1.25).
    tx_fixed_setup();
    tx_show(4);
    tx_matrix(0x0480, tx_at_origin);
    tx_put1(NV097_SET_LIGHT_ENABLE_MASK, 3);
    tx_light(0x0c, 1, 8, 64);
    for (int set = 0; set < 6; set++) {
        static const uint8_t which[6] = {0, 1, 6, 3, 4, 2};
        tx_light(0x40, tx_curves[which[set]][0], tx_curves[which[set]][1], tx_curves[which[set]][2]);
        tx_clear();
        for (unsigned k = 0; k < 41; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), 0, 0, 1);
        for (unsigned k = 0; k < 41; k++) {
            tx_put4f(0x104c, 0, 0, 0, k / 32.0f);
            tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
        }
        tx_idle();
        tx_n = 0;
        char label[48];
        snprintf(label, sizeof label, "spot curve %d: RGB (x1 x8 x64) of 41", (int)which[set]);
        tx_hex_px(label, 0, 41, 0x00010101);
        poll_pads();
    }
    out("specular curves: written");
    tx_end("tx_spec");
}

// ---------------------------------------------------------------- tx_fog: fog
static void tx_fog_state(uint32_t mode, uint32_t gen, float k0, float k1)
{
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_FOG_MODE, mode);
    p = pb_push1(p, NV097_SET_FOG_GEN_MODE, gen);
    p = pb_push1(p, NV097_SET_FOG_ENABLE, 1);
    p = pb_push1(p, NV097_SET_FOG_COLOR, 0xff4080c0);
    pb_end(p);
    tx_put3f(NV097_SET_FOG_PARAMS, k0, k1, 0);
}
static const struct { const char *name; uint32_t mode; float k0, k1; } tx_fogs[] = {
    {"linear", 0x2601, 1.5f, -0.125f},    {"linear abs", 0x804, 1.5f, -0.125f},  {"exp", 0x800, 1.5f, -0.0625f},
    {"exp abs", 0x802, 1.5f, -0.0625f},   {"exp2", 0x801, 1.5f, 0.17677669f},    {"exp2 abs", 0x803, 1.5f, 0.17677669f},
    {"exp k0 2", 0x800, 2, -0.0625f},     {"exp2 k0 1", 0x801, 1, 0.17677669f},
};
#define TX_FOGS (sizeof tx_fogs / sizeof tx_fogs[0])
static void tx_fog(void)
{
    if (!tx_begin("tx_fog")) return;
    tx_show_fog();
    // Linear, factor = d: 0 to 1 in 1/1024ths and past both ends.
    tx_fog_state(0x2601, 6, 1, 1);
    tx_clear();
    for (unsigned k = 0; k < 1100; k++) {
        tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
        for (int c = 0; c < 4; c++) v[c].fog[0] = ((int)k - 32) / 1024.0f;
    }
    tx_draw();
    tx_hex_px("linear d = (k-32)/1024", 0, 1100, 1);
    // Each mode: d = (k-32)/16.
    for (unsigned f = 0; f < TX_FOGS; f++) {
        tx_fog_state(tx_fogs[f].mode, 6, tx_fogs[f].k0, tx_fogs[f].k1);
        tx_clear();
        for (unsigned k = 0; k < 160; k++) {
            tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
            for (int c = 0; c < 4; c++) v[c].fog[0] = ((int)k - 32) / 16.0f;
        }
        tx_draw();
        char label[48];
        snprintf(label, sizeof label, "%s d = (k-32)/16", tx_fogs[f].name);
        tx_hex_px(label, 0, 160, 1);
    }
    poll_pads();
    // Rows of 64 pixels over which d runs from a to b: where the curve and the clamp are taken. Rows 7 and 8 over w 1
    // to 4.
    static const struct { uint8_t fog; float a, b, w; } rows[] = {
        {4, 0, 4, 1}, {2, 0, 8, 1}, {0, 0, 16, 1}, {0, -8, 8, 1}, {1, -8, 8, 1}, {3, -8, 8, 1}, {5, -4, 4, 1}, {0, 4, 12, 4}, {4, 0, 4, 4}, {6, 0, 8, 1},
    };
    const unsigned count = sizeof rows / sizeof rows[0];
    tx_clear();
    for (unsigned r = 0; r < count; r++)
        for (int c = 0; c < 4; c++) {
            const int right = c == 1 || c == 2, down = c >= 2;
            tx_vertex_t *v = tx_corner(8 + right * 64, 8 + r * 8 + down * 4);
            v->fog[0] = right ? rows[r].b : rows[r].a;
            if (right) v->pos[3] = rows[r].w;
        }
    for (unsigned r = 0; r < count; r++) {
        tx_fog_state(tx_fogs[rows[r].fog].mode, 6, tx_fogs[rows[r].fog].k0, tx_fogs[rows[r].fog].k1);
        tx_draw_range(r * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
    }
    tx_idle();
    tx_n = 0;
    for (unsigned r = 0; r < count; r++) {
        for (int x = 0; x < 64; x++) tx_bytes[x] = (uint8_t)tx_px(8 + x, 10 + (int)r * 8);
        char label[48];
        snprintf(label, sizeof label, "row %u: %s", r, tx_fogs[rows[r].fog].name);
        tx_hex(label, tx_bytes, 64);
    }
    // Odd distances.
    static const uint32_t odd[12] = {0x7fc00000, 0xffc00000, 0x7f800000, 0xff800000, 0x80000000, 0, 0x7f7fffff, 0xff7fffff, 0x00000001, 0x3f800000, 0xbf800000, 0x7f800001};
    for (unsigned f = 0; f < 6; f++) {
        tx_fog_state(tx_fogs[f].mode, 6, tx_fogs[f].k0, tx_fogs[f].k1);
        tx_clear();
        for (unsigned k = 0; k < 12; k++) {
            tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
            for (int c = 0; c < 4; c++) memcpy(&v[c].fog[0], &odd[k], 4);
        }
        tx_draw();
        char label[48];
        snprintf(label, sizeof label, "%s: 12 odd distances", tx_fogs[f].name);
        tx_hex_px(label, 0, 12, 1);
    }
    poll_pads();
    // A program under each generator mode (d = 5, linear), the fog off, then the fog register itself (color and
    // factor): what the register holds.
    tx_show_fog();
    static const uint8_t gens[5] = {0, 1, 2, 3, 6};
    tx_clear();
    for (unsigned k = 0; k < 7; k++) {
        tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
        for (int c = 0; c < 4; c++) { v[c].fog[0] = 5; v[c].fog[1] = 6; v[c].fog[2] = 7; v[c].fog[3] = 8; v[c].d1[3] = 0.75f; }
    }
    for (unsigned k = 0; k < 7; k++) {
        tx_fog_state(0x2601, k < 5 ? gens[k] : 6, 1.5f, -0.125f);
        if (k == 5) tx_put1(NV097_SET_FOG_ENABLE, 0);
        if (k == 6) tx_show(3);
        tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
    }
    tx_idle();
    tx_words_px("program, gen 0 1 2 3 6, off, register 3", 0, 7);
    tx_n = 0;
    tx_put1(NV097_SET_FOG_ENABLE, 0);
    // The fixed pipeline's distance: 64 eye positions on a grid (the model view scales pixels by 1/128, z from x and
    // y), generator modes 1, 2, 3, 6, 0; fog parameters 1 and 1/8.
    tx_fixed_setup();
    tx_put1(NV097_SET_LIGHTING_ENABLE, 0);
    tx_show_fog();
    tx_put4f(NV097_SET_FOG_PLANE, 0.5f, -0.25f, 1, 0.125f);
    static float scaled[16];
    memset(scaled, 0, sizeof scaled);
    scaled[0] = 1.0f / 128; scaled[5] = 1.0f / 128; scaled[10] = 1; scaled[11] = 0; scaled[15] = 1;
    scaled[8] = 1.0f / 256; scaled[9] = -1.0f / 512; // z from x and y
    tx_matrix(0x0480, scaled);
    tx_putf(NV097_SET_FOG_COORD, 5);
    for (int g = 0; g < 5; g++) {
        static const uint8_t modes[5] = {1, 2, 3, 6, 0};
        tx_fog_state(0x2601, modes[g], 1, 0.125f);
        tx_clear();
        for (unsigned k = 0; k < 64; k++) {
            const double x = k % 8 * 64 + 7, y = k / 8 * 48 + 5; // each corner its own distance: the pixel at the first is read
            for (int c = 0; c < 4; c++) {
                tx_vertex_t *v = tx_corner(x + (c == 1 || c == 2 ? 1 : 0), y + (c >= 2 ? 1 : 0));
                v->d1[3] = k / 8.0f;
                tx_normal(v, 0, 0, 1);
            }
        }
        tx_draw();
        for (unsigned k = 0; k < 64; k++) tx_bytes[k] = (uint8_t)tx_px((int)(k % 8 * 64 + 7), (int)(k / 8 * 48 + 5));
        char label[48];
        snprintf(label, sizeof label, "fixed, gen %d, 64 places", (int)modes[g]);
        tx_hex(label, tx_bytes, 64);
    }
    tx_putf(NV097_SET_FOG_COORD, 0);
    out("fog: written");
    tx_end("tx_fog");
}

// ---------------------------------------------------------------- tx_twoside: two-sided colors
static void tx_moves(const uint8_t (*moves)[2], unsigned count, uint32_t mask) // output, input
{
    static vprog_t p;
    p.n = 0;
    for (unsigned k = 0; k < count; k++)
        vs_emit(&p, MAC_MOV, 0, src(MUX_V, moves[k][1], SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, moves[k][0], k ? mask : 15, 0, k + 1 == count);
    upload_program(p.words, p.n);
}
static void tx_turned(tx_vertex_t *v) // a cell's corners the other way around
{
    const tx_vertex_t keep = v[1];
    v[1] = v[3];
    v[3] = keep;
}
static void tx_twoside(void)
{
    if (!tx_begin("tx_twoside")) return;
    static const uint8_t moves[5][2] = {{0, 0}, {3, 3}, {4, 4}, {7, 9}, {8, 10}}; // oB0 and oB1 from v9 and v10
    for (int written = 1; written >= 0; written--) {
        tx_moves(moves, written ? 5 : 3, 15);
        for (uint32_t show = 4; show <= 5; show++) {
            tx_show(show);
            tx_clear();
            for (unsigned k = 0; k < 8; k++) {
                tx_vertex_t *v = tx_cell(k, 0.6, 0.7, 0.8, 0.9);
                for (int c = 0; c < 4; c++) {
                    v[c].d0[0] = 0.1f; v[c].d0[1] = 0.2f; v[c].d0[2] = 0.3f; v[c].d0[3] = 0.4f;
                    v[c].d1[0] = 0.35f; v[c].d1[1] = 0.45f; v[c].d1[2] = 0.55f; v[c].d1[3] = 0.65f;
                    tx_tex(v + c, 1, 0.95, 0.15, 0.25, 0.05);
                }
                if (k & 1) tx_turned(v);
            }
            for (unsigned k = 0; k < 8; k++) { // the winding in bit 0, two-sided in bit 1, the front counterclockwise in bit 2
                tx_put1(NV097_SET_LIGHT_TWO_SIDE_ENABLE, k >> 1 & 1);
                tx_put1(0x03a0, 0x900 + (k >> 2));
                tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
            }
            tx_idle();
            tx_n = 0;
            char label[64];
            snprintf(label, sizeof label, "program, back outputs %s, register %u", written ? "written" : "not", (unsigned)show);
            tx_words_px(label, 0, 8);
        }
    }
    tx_put1(0x03a0, 0x900);
    // The fixed pipeline: front and back materials, normals toward and away.
    tx_fixed_setup();
    tx_light(0x00, 0.125f, 0, 0);
    tx_light(0x0c, 0.5f, 0, 0);
    tx_light(0x18, 0.25f, 0, 0);
    tx_put3f(0x0c00, 0, 0.125f, 0); // light 0's back colors
    tx_put3f(0x0c0c, 0, 0.5f, 0);
    tx_put3f(0x0c18, 0, 0.25f, 0);
    tx_put3f(NV097_SET_SCENE_AMBIENT_COLOR, 0, 0, 0.25f);
    tx_put3f(0x17a0, 0, 0, 0.5f); // back scene ambient, emission, alpha, shininess
    tx_put3f(0x17b0, 0, 0, 0);
    tx_putf(NV097_SET_MATERIAL_ALPHA, 0.75f);
    tx_putf(NV097_SET_BACK_MATERIAL_ALPHA, 0.375f);
    const float shine[6] = {0, 0, 1, 0, 0, 1};
    uint32_t *p = pb_begin();
    p = tx_pushf(p, 0x1e28, shine, 6);
    pb_end(p);
    for (uint32_t show = 4; show <= 5; show++)
        for (int color_material = 0; color_material < 2; color_material++) {
            tx_show(show);
            tx_put1(0x0298, color_material ? 0x1000 | 1 << 4 : 0); // the back diffuse from the vertex, and the front's
            tx_clear();
            for (unsigned k = 0; k < 16; k++) {
                tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
                tx_normal(v, 0, 0, k & 8 ? -0.75f : 0.75f);
                for (int c = 0; c < 4; c++) { v[c].d0[0] = 0.5f; v[c].d0[1] = 0.75f; v[c].d0[2] = 1; v[c].d0[3] = 0.625f; }
                if (k & 1) tx_turned(v);
            }
            for (unsigned k = 0; k < 16; k++) { // winding, two-sided, front counterclockwise, normal away
                tx_put1(NV097_SET_LIGHT_TWO_SIDE_ENABLE, k >> 1 & 1);
                tx_put1(0x03a0, 0x900 + (k >> 2 & 1));
                tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
            }
            tx_idle();
            tx_n = 0;
            char label[64];
            snprintf(label, sizeof label, "fixed, register %u, color material %d", (unsigned)show, color_material);
            tx_words_px(label, 0, 16);
        }
    tx_put1(0x0298, 0);
    tx_put1(0x03a0, 0x900);
    out("two-sided colors: written");
    tx_end("tx_twoside");
}

// ---------------------------------------------------------------- tx_vsinit: what a program starts with and leaves out
static void tx_vsinit(void)
{
    if (!tx_begin("tx_vsinit")) return;
    vp_setup();
    static uint32_t rows[16 * 4];
    for (int k = 0; k < 64; k++) rows[k] = as_word(1000.0f + (float)k);
    upload_constants(0, rows, 16);
    // r0-r11 filled from c0-c11 by another program (40 cells), then r0-r12 read, one component a cell, by a program
    // that has not written them.
    static vprog_t p;
    cells_clear();
    cells_begin();
    for (int k = 0; k < 200; k++) cell_add(zero4, zero4, zero4, 0);
    for (unsigned reg = 0; reg < 13; reg++)
        for (unsigned component = 0; component < 4; component++) {
            p.n = 0;
            for (uint32_t r = 0; r < 12; r++) vs_emit(&p, MAC_MOV, 0, src(MUX_C, r, SWZ_XYZW), NONE, NONE, 0, r, 15, 0, 0, 0, 0, 0, 0);
            vs_emit(&p, MAC_MOV, 0, src(MUX_V, 10, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 0, 15, 0, 1);
            upload_program(p.words, p.n);
            cells_draw(0, 40);
            p.n = 0;
            vs_mac(&p, MAC_MOV, src(MUX_R, reg, SWZ_XYZW), NONE, NONE, 0, 15);
            vs_encode(&p, component);
            upload_program(p.words, p.n);
            cells_draw(40 + reg * 4 + component, 1);
            if (tx_bad()) break;
        }
    static uint32_t got[13 * 4];
    for (unsigned k = 0; k < 13 * 4; k++) got[k] = cell_value(40 + k);
    data_words("r0-r12 (oPos) unwritten, x y z w", got, 13 * 4);
    // The address register before any ARL: c[a0.x + 3].
    for (unsigned component = 0; component < 4; component++) {
        p.n = 0;
        vs_mov_indexed(&p, 0, 3);
        vs_encode(&p, component);
        upload_program(p.words, p.n);
        cells_draw(100 + component, 1);
        got[component] = cell_value(100 + component);
    }
    data_words("c[a0.x + 3], a0 unwritten (1012 on)", got, 4);
    poll_pads();
    // Outputs: a program that writes them all (64 cells), then one that writes the position alone or only some
    // components (eight cells), each output shown.
    tx_setup();
    static const uint32_t shows[7] = {4, 5, 3, 8, 9, 10, 11};
    static const char *const names[7] = {"oD0", "oD1", "oFog (factor)", "oT0", "oT1", "oT2", "oT3"};
    tx_fog_state(0x2601, 6, 1, 1); // factor = d
    for (int partial = 0; partial < 6; partial++)
        for (int s = 0; s < 7; s++) {
            if (partial && s != 0 && s != 2 && s != 3) continue;
            tx_stages(4, 4, 4, 4);
            if (s == 2) tx_show_fog(); else tx_show(shows[s]);
            tx_clear();
            for (unsigned k = 0; k < 72; k++) {
                tx_vertex_t *v = tx_cell(k, 0.1, 0.2, 0.3, 0.4);
                for (int c = 0; c < 4; c++) {
                    for (int i = 0; i < 4; i++) {
                        v[c].d0[i] = 0.15f + 0.1f * (float)i;
                        v[c].d1[i] = 0.55f + 0.1f * (float)i;
                        v[c].fog[i] = 0.2f + 0.2f * (float)i;
                    }
                    tx_tex(v + c, 1, 0.5, 0.6, 0.7, 0.8);
                    tx_tex(v + c, 2, 0.9, 0.8, 0.7, 0.6);
                    tx_tex(v + c, 3, 0.25, 0.35, 0.45, 0.55);
                }
            }
            tx_program(0xff);
            tx_draw_range(0, 64 * 4, NV097_SET_BEGIN_END_OP_QUADS);
            if (partial == 0) tx_program(1);
            else { // one component of the output, or x and w together
                static const uint8_t what[3][2][2] = {{{0, 0}, {3, 3}}, {{0, 0}, {5, 5}}, {{0, 0}, {9, 9}}};
                static const uint32_t masks[6] = {0, 8, 4, 2, 1, 9};
                tx_moves(what[s == 0 ? 0 : s == 2 ? 1 : 2], 2, masks[partial]);
            }
            tx_draw_range(64 * 4, 8 * 4, NV097_SET_BEGIN_END_OP_QUADS);
            tx_idle();
            tx_n = 0;
            static const char *const parts[6] = {"unwritten", "x alone", "y alone", "z alone", "w alone", "x and w"};
            char label[64];
            snprintf(label, sizeof label, "%s %s: written, then first, last", names[s], parts[partial]);
            const uint32_t words[3] = {tx_cell_px(3), tx_cell_px(64), tx_cell_px(71)};
            data_words(label, words, 3);
        }
    // Odd values in oD0 (and oD1), the same in each component.
    static const uint32_t odd[16] = {0x7fc00000, 0xffc00000, 0x7f800000, 0xff800000, 0x80000000, 0x7f7fffff, 0xff7fffff, 0x00000001,
                                     0x3f800001, 0x40000000, 0xbf800000, 0x7f800001, 0xff800001, 0x3f7fffff, 0x3b000000, 0x3b008081};
    tx_program(0xff);
    for (uint32_t show = 4; show <= 5; show++) {
        tx_show(show);
        tx_clear();
        for (unsigned k = 0; k < 16; k++) {
            tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
            for (int c = 0; c < 4; c++)
                for (int i = 0; i < 4; i++) memcpy(show == 4 ? &v[c].d0[i] : &v[c].d1[i], &odd[k], 4);
        }
        tx_draw();
        tx_words_px(show == 4 ? "oD0 odd values" : "oD1 odd values", 0, 16);
    }
    // oD0's rounding: red k/4096, green .5 + k/8192, blue 1 - k/4096 over 512 cells, the same value at all four
    // corners.
    tx_show(4);
    tx_clear();
    for (unsigned k = 0; k < 512; k++) {
        tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
        for (int c = 0; c < 4; c++) { v[c].d0[0] = k / 4096.0f; v[c].d0[1] = 0.5f + k / 8192.0f; v[c].d0[2] = 1 - k / 4096.0f; }
    }
    tx_draw();
    tx_hex_px("oD0 = k/4096, .5 + k/8192, 1 - k/4096", 0, 512, 0x00010101);
    poll_pads();
    // Points sized by the program: oPts = (4, 8, 16, 32) through each component's mask; how wide they come out.
    tx_stages(0, 0, 0, 0);
    tx_show(4);
    for (int way = 0; way < 6; way++) {
        static const uint32_t masks[6] = {15, 8, 4, 2, 1, 0};
        static vprog_t q;
        q.n = 0;
        vs_emit(&q, MAC_MOV, 0, src(MUX_V, 0, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 0, 15, 0, 0);
        if (masks[way]) vs_emit(&q, MAC_MOV, 0, src(MUX_V, 5, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 6, masks[way], 0, 0);
        vs_emit(&q, MAC_MOV, 0, src(MUX_V, 3, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 3, 15, 0, 1);
        upload_program(q.words, q.n);
        uint32_t *w = pb_begin();
        w = pb_push1(w, NV097_SET_POINT_PARAMS_ENABLE, 1);
        w = pb_push1(w, 0x043c, 8);
        pb_end(w);
        tx_clear();
        tx_vertex_t *v = tx_corner(100.5, 100.5);
        v->fog[0] = 4; v->fog[1] = 8; v->fog[2] = 16; v->fog[3] = 32;
        tx_draw_range(0, 1, 1); // a point
        tx_idle();
        tx_n = 0;
        unsigned across = 0, down = 0, all = 0;
        for (int at = 40; at < 160; at++) { across += tx_px(at, 100) != 0; down += tx_px(100, at) != 0; }
        for (int y = 60; y < 140; y++) for (int x = 60; x < 140; x++) all += tx_px(x, y) != 0;
        data("point, oPts mask %X: %u across, %u down, %u pixels\r\n", (unsigned)masks[way], across, down, all);
    }
    tx_put1(NV097_SET_POINT_PARAMS_ENABLE, 0);
    out("program outputs: written");
    tx_end("tx_vsinit");
}

// ---------------------------------------------------------------- tx_current: current attributes
static void tx_attribute(const char *label, uint32_t attribute) // as a program sees it
{
    static vprog_t p;
    uint32_t got[4];
    cells_begin();
    cells_clear();
    for (int k = 0; k < 4; k++) cell_add(zero4, zero4, zero4, 0);
    for (unsigned component = 0; component < 4; component++) {
        p.n = 0;
        vs_mac(&p, MAC_MOV, src(MUX_V, attribute, SWZ_XYZW), NONE, NONE, 0, 15);
        vs_encode(&p, component);
        upload_program(p.words, p.n);
        cells_draw(component, 1);
    }
    for (unsigned k = 0; k < 4; k++) got[k] = cell_value(k);
    data("%s: %08X %08X %08X %08X\r\n", label, (unsigned)got[0], (unsigned)got[1], (unsigned)got[2], (unsigned)got[3]);
}
static void tx_push_words(uint32_t method, const uint32_t *w, int n)
{
    uint32_t *p = pb_begin();
    pb_push(p, method, n);
    memcpy(p + 1, w, (size_t)n * 4);
    pb_end(p + 1 + n);
}
static void tx_current(void)
{
    if (!tx_begin("tx_current")) return;
    vp_setup();
    char label[64];
    static const uint8_t left[8] = {1, 2, 4, 5, 6, 8, 9, 15};
    for (int k = 0; k < 8; k++) { snprintf(label, sizeof label, "as found, v%d", left[k]); tx_attribute(label, left[k]); }
    static const float filler[4] = {11, 12, 13, 14};
    static const uint32_t some[4] = {0x3f800000, 0x40000000, 0x40400000, 0x40800000}; // 1 2 3 4
    static const uint32_t shorts[2] = {0xfffe0003, 0x7fff8000}, bytes[1] = {0x80ff0140};
    // Each form after (11, 12, 13, 14): what it leaves of the old value.
    static const struct { const char *name; uint32_t method, attribute; int kind, words; } forms[] = {
        {"4F_M v8", 0x1a00 + 8 * 16, 8, 0, 4},      {"2F_M v8", 0x1880 + 8 * 8, 8, 0, 2},        {"2S v8", 0x1900 + 8 * 4, 8, 1, 1},
        {"4UB v8", 0x1940 + 8 * 4, 8, 2, 1},        {"4S_M v8", 0x1980 + 8 * 8, 8, 1, 2},        {"normal 3F", 0x1530, 2, 0, 3},
        {"normal 3S", 0x1540, 2, 1, 2},             {"diffuse 4F", 0x1550, 3, 0, 4},             {"diffuse 3F", 0x1560, 3, 0, 3},
        {"diffuse 4UB", 0x156c, 3, 2, 1},           {"specular 3F", 0x1580, 4, 0, 3},            {"specular 4UB", 0x158c, 4, 2, 1},
        {"texture 0 2F", 0x1590, 9, 0, 2},          {"texture 0 2S", 0x1598, 9, 1, 1},           {"texture 0 4F", 0x15a0, 9, 0, 4},
        {"texture 0 4S", 0x15b0, 9, 1, 2},          {"fog 1F", 0x1698, 5, 0, 1},                 {"texture 3 2F", 0x1608, 12, 0, 2},
        {"texture 3 4F", 0x1620, 12, 0, 4},         {"texture 3 4S", 0x1630, 12, 1, 2},          {"4F_M v15", 0x1a00 + 15 * 16, 15, 0, 4},
    };
    // v3 comes from an array in the cells: not for this.
    tx_put1(NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 3 * 4, 2);
    for (unsigned f = 0; f < sizeof forms / sizeof forms[0]; f++) {
        tx_push_words(0x1a00 + forms[f].attribute * 16, (const uint32_t *)filler, 4);
        tx_push_words(forms[f].method, forms[f].kind == 0 ? some : forms[f].kind == 1 ? shorts : bytes, forms[f].words);
        tx_attribute(forms[f].name, forms[f].attribute);
        if (tx_bad()) break;
    }
    poll_pads();
    // Only some of a form's words, and the words of one form in two parts.
    tx_push_words(0x1a00 + 8 * 16, (const uint32_t *)filler, 4);
    tx_push_words(0x1a00 + 8 * 16, some, 2);
    tx_attribute("4F_M v8, two words of it", 8);
    tx_push_words(0x1a00 + 8 * 16 + 8, some + 2, 2);
    tx_attribute("4F_M v8, the other two", 8);
    tx_push_words(0x1a00 + 8 * 16, (const uint32_t *)filler, 4);
    tx_push_words(0x1880 + 8 * 8, some, 1);
    tx_attribute("2F_M v8, one word of it", 8);
    // An array of v8, as each kind, drawn and then switched off: what the current value is then.
    static const uint32_t formats[4] = {4 << 4 | 2, 2 << 4 | 2, 4 << 4 | 0, 2 << 4 | 5};
    static const char *const kinds[4] = {"float4", "float2", "D3D color", "short2"};
    uint32_t stream_p;
    uint32_t *stream = (uint32_t *)tx_alloc(1024, &stream_p);
    for (int k = 0; k < 256; k++) stream[k] = as_word(100.0f + (float)(k / 16 * 4 + k % 4)); // a cell's four vertices alike
    for (int kind = 0; kind < 4; kind++) {
        tx_push_words(0x1a00 + 8 * 16, (const uint32_t *)filler, 4);
        uint32_t *q = pb_begin();
        q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 8 * 4, 16u << 8 | formats[kind]);
        q = pb_push1(q, NV097_SET_VERTEX_DATA_ARRAY_OFFSET + 8 * 4, stream_p);
        pb_end(q);
        snprintf(label, sizeof label, "array %s drawn (4 vertices)", kinds[kind]);
        tx_attribute(label, 8); // draws with it: the four vertices at 100.., each component's cell its own
        tx_put1(NV097_SET_VERTEX_DATA_ARRAY_FORMAT + 8 * 4, 2);
        snprintf(label, sizeof label, "array %s off after it", kinds[kind]);
        tx_attribute(label, 8);
    }
    // Immediate vertices: v8 given before, between and after them.
    tx_push_words(0x1a00 + 8 * 16, (const uint32_t *)filler, 4);
    uint32_t *q = pb_begin();
    q = pb_push1(q, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
    for (int k = 0; k < 3; k++) {
        if (k == 1) q = pb_push4f(q, 0x1a00 + 8 * 16, 21, 22, 23, 24);
        q = pb_push4f(q, 0x1a00 + 10 * 16, 700, 500, 0, 1); // v10: the position, off the surface
        q = pb_push4f(q, 0x1a00, 1, 2, 3, 4);
    }
    q = pb_push4f(q, 0x1a00 + 8 * 16, 31, 32, 33, 34);
    q = pb_push1(q, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(q);
    tx_idle();
    tx_attribute("after immediate vertices v8 (21.., 31.. after the last)", 8);
    for (uint32_t a = 1; a < 16; a++) {
        static const float ones[4] = {1, 1, 1, 1};
        tx_push_words(0x1a00 + a * 16, (const uint32_t *)(a == 3 ? ones : zero4), 4);
    }
    out("current attributes: written");
    tx_end("tx_current");
}

// ---------------------------------------------------------------- tx_yuv: YUY2 and UYVY
// A picture w x h of linear texels drawn 1:1 at the surface's corner.
static void tx_picture(int w, int h, int linear)
{
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, down = k >= 2;
        tx_tex(tx_corner(right * w, down * h), 0, linear ? right * w : right, linear ? down * h : down, 0, 1);
    }
    tx_draw();
}
static void tx_rgb_row(const char *label, int y, int from, int count)
{
    unsigned n = 0;
    for (int x = from; x < from + count; x++)
        for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(tx_px(x, y) >> (b * 8));
    tx_hex(label, tx_bytes, n);
}
static void tx_argb_row(const char *label, int y, int from, int count)
{
    for (int x = 0; x < count; x++) tx_words[x] = tx_px(from + x, y);
    data_words(label, tx_words, (unsigned)count);
}
static void tx_argb_hex(const char *label, int y, int count)
{
    unsigned n = 0;
    for (int x = 0; x < count; x++)
        for (int b = 3; b >= 0; b--) tx_bytes[n++] = (uint8_t)(tx_px(x, y) >> (b * 8));
    tx_hex(label, tx_bytes, n);
}
static void tx_yuv(void)
{
    if (!tx_begin("tx_yuv")) return;
    uint32_t offset;
    uint8_t *at = tx_alloc(512 * 16, &offset);
    tx_seed = 0x6c8e9cf5u;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 128; x++) {
            uint8_t *b = at + y * 512 + x * 4; // Y0 U Y1 V
            const uint32_t r = tx_rng();
            if (y == 0) { b[0] = (uint8_t)(x * 2); b[1] = 128; b[2] = (uint8_t)(x * 2 + 1); b[3] = 128; }
            else if (y == 1) { b[0] = 128; b[1] = (uint8_t)(x * 2); b[2] = 128; b[3] = 128; }
            else if (y == 2) { b[0] = 128; b[1] = 128; b[2] = 128; b[3] = (uint8_t)(x * 2); }
            else if (y == 3) { b[0] = b[2] = 16; b[1] = b[3] = (uint8_t)(x * 2 + 1); }
            else if (y < 12) { b[0] = (uint8_t)r; b[1] = (uint8_t)(r >> 8); b[2] = (uint8_t)(r >> 16); b[3] = (uint8_t)(r >> 24); }
            else { b[0] = b[2] = 128; b[1] = x & 1 ? 255 : 0; b[3] = x & 2 ? 255 : 0; } // chroma steps
        }
    tx_stages(1, 0, 0, 0);
    for (int convert = 1; convert >= 0; convert--) {
        tx_put1(NV097_SET_CONTROL0, convert ? 0x10100001 : 0x00100001);
        for (int uyvy = 0; uyvy < 2; uyvy++) {
            tx_bind(0, offset, tx_format(uyvy ? 0x25 : 0x24, 1, 0, 0), 0x00030303, TX_ON, 512, TX_NEAREST, 256 << 16 | 16);
            tx_clear();
            tx_picture(256, 16, 1);
            char label[64];
            const char *const what = uyvy ? "UYVY" : "YUY2";
            for (int y = 0; y < (uyvy || !convert ? 1 : 6); y++) {
                snprintf(label, sizeof label, "%s convert %d row %d: RGB of %d", what, convert, y, convert ? 256 : 64);
                tx_rgb_row(label, y, 0, convert ? 256 : 64);
            }
            snprintf(label, sizeof label, "%s convert %d row 5: ARGB of 32", what, convert);
            tx_argb_row(label, 5, 0, 32);
        }
    }
    // Chroma between texels: row 13 of the chroma steps, u = 16 + k/8 (12 texels in eighths), nearest and bilinear.
    tx_put1(NV097_SET_CONTROL0, 0x10100001);
    for (int smooth = 0; smooth < 2; smooth++)
        for (int uyvy = 0; uyvy < 2; uyvy++) {
            tx_bind(0, offset, tx_format(uyvy ? 0x25 : 0x24, 1, 0, 0), 0x00030303, TX_ON, 512, smooth ? TX_SMOOTH : TX_NEAREST, 256 << 16 | 16);
            tx_clear();
            for (unsigned k = 0; k < 96; k++) tx_cell(k, 16 + k / 8.0, 13.5, 0, 1);
            tx_draw();
            char label[64];
            snprintf(label, sizeof label, "%s across chroma steps, %s: RGB of 96", uyvy ? "UYVY" : "YUY2", smooth ? "bilinear" : "nearest");
            tx_hex_px(label, 0, 96, 0x00010101);
        }
    tx_put1(NV097_SET_CONTROL0, 0x00100001);
    out("YUV: written");
    tx_end("tx_yuv");
}

// ---------------------------------------------------------------- tx_csc: where COLOR_SPACE_CONVERT turns YUV into RGB
// A YUY2 texture under CONTROL0 10100001h (COLOR_SPACE_CONVERT 1) with combiners that change the color first: if the
// conversion happens at the fetch, the combiners see RGB; if it happens after the combiners, they see Y, Cb and Cr.
// The cases (each with COLOR_SPACE_CONVERT 1, then 0): pass (final = t0), half (r0 = t0 x 0.5, final = r0), and
// five stages that scale green and blue around one half by the diffuse color (the combiner words a game writes to
// adjust its movies' chroma, register values only) under diffuse (1, .8, .647) ("title") and (1, 1, 1) ("title d1").
typedef struct { const char *name; int kind; float d[3]; } csc_case_t;
static const csc_case_t csc_cases[] = {
    {"pass", 0, {1, 1, 1}}, {"half", 1, {1, 1, 1}}, {"title", 2, {1, 0.8f, 0.647059f}}, {"title d1", 2, {1, 1, 1}},
};
static void csc_combiners(int kind)
{
    if (kind == 0) { tx_show(8); return; }
    uint32_t *p = pb_begin();
    if (kind == 1) {
        p = pb_push1(p, 0x0a60, 0x80808080);                    // factor 0, stage 0
        p = pb_push1(p, 0x0ac0, 0x08010000);                    // color: A = t0, B = c0
        p = pb_push1(p, 0x1e40, 0x00000c00);                    // AB -> r0
        p = pb_push1(p, 0x0260, 0);
        p = pb_push1(p, 0x0aa0, 0);
        p = pb_push1(p, 0x1e60, 1);
        pb_end(p);
        p = pb_begin();
        p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x0c, 0x1c00); // final = r0
        pb_end(p);
        return;
    }
    static const uint32_t icw[5] = {0x08042042, 0x48042042, 0xcda020a0, 0xccc1cd21, 0x0c310111};
    static const uint32_t ocw[5] = {0x00000c00, 0x00000d00, 0x00000d00, 0x00000c00, 0x00000c00};
    static const uint32_t factor0[5] = {0, 0, 0, 0x00ff0000, 0x00007f7f};
    for (int s = 0; s < 5; s++) {
        p = pb_push1(p, 0x0ac0 + s * 4, icw[s]);
        p = pb_push1(p, 0x1e40 + s * 4, ocw[s]);
        p = pb_push1(p, 0x0a60 + s * 4, factor0[s]);
        p = pb_push1(p, 0x0260 + s * 4, s == 0 ? 0x18140000u : 0); // alpha: t0.a x v0.a
        p = pb_push1(p, 0x0aa0 + s * 4, s == 0 ? 0xc0u : 0);
    }
    p = pb_push1(p, 0x0a80, 0x007f7f7f); // factor 1, the same for every stage
    p = pb_push1(p, 0x1e60, 0x00001105);
    p = pb_push2(p, NV097_SET_COMBINER_SPECULAR_FOG_CW0, 0x130c0300, 0x00001c80);
    pb_end(p);
}
static void tx_csc(void)
{
    if (!tx_begin("tx_csc")) return;
    uint32_t offset;
    uint8_t *at = tx_alloc(512 * 16, &offset);
    tx_seed = 0x6c8e9cf5u;
    // Rows: 0 Y ramp, 1 Cb ramp, 2 Cr ramp, 3 four colors (near black, white, a blue, a red), 4-7 random.
    static const uint8_t movie[4][3] = {{19, 128, 128}, {235, 128, 128}, {110, 200, 110}, {81, 90, 240}};
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 128; x++) {
            uint8_t *b = at + y * 512 + x * 4; // Y0 U Y1 V
            const uint32_t r = tx_rng();
            if (y == 0) { b[0] = (uint8_t)(x * 2); b[1] = 128; b[2] = (uint8_t)(x * 2 + 1); b[3] = 128; }
            else if (y == 1) { b[0] = 128; b[1] = (uint8_t)(x * 2); b[2] = 128; b[3] = 128; }
            else if (y == 2) { b[0] = 128; b[1] = 128; b[2] = 128; b[3] = (uint8_t)(x * 2); }
            else if (y == 3) { const uint8_t *m = movie[x / 32]; b[0] = b[2] = m[0]; b[1] = m[1]; b[3] = m[2]; }
            else { b[0] = (uint8_t)r; b[1] = (uint8_t)(r >> 8); b[2] = (uint8_t)(r >> 16); b[3] = (uint8_t)(r >> 24); }
        }
    tx_stages(1, 0, 0, 0);
    tx_bind(0, offset, tx_format(0x24, 1, 0, 0), 0x00030303, TX_ON, 512, TX_NEAREST, 256 << 16 | 16);
    for (unsigned c = 0; c < sizeof csc_cases / sizeof *csc_cases; c++)
        for (int convert = 1; convert >= 0; convert--) {
            tx_put1(NV097_SET_CONTROL0, convert ? 0x10100001 : 0x00100001);
            csc_combiners(csc_cases[c].kind);
            tx_clear();
            for (int k = 0; k < 4; k++) {
                const int right = k == 1 || k == 2, down = k >= 2;
                tx_vertex_t *v = tx_corner(right * 256, down * 16);
                v->d0[0] = csc_cases[c].d[0]; v->d0[1] = csc_cases[c].d[1]; v->d0[2] = csc_cases[c].d[2]; v->d0[3] = 1;
                tx_tex(v, 0, right * 256, down * 16, 0, 1);
            }
            tx_draw();
            char label[80];
            for (int y = 0; y < 8; y++) {
                snprintf(label, sizeof label, "%s convert %d row %d: RGB of %d", csc_cases[c].name, convert, y, y == 3 ? 256 : 64);
                tx_rgb_row(label, y, 0, y == 3 ? 256 : 64);
            }
            // The four colors in the screen lines: texel 16 of each quarter of row 3.
            out("%-8s csc %d: %06X %06X %06X %06X", csc_cases[c].name, convert, (unsigned)(tx_px(16, 3) & 0xffffff),
                (unsigned)(tx_px(80, 3) & 0xffffff), (unsigned)(tx_px(144, 3) & 0xffffff), (unsigned)(tx_px(208, 3) & 0xffffff));
        }
    tx_put1(NV097_SET_CONTROL0, 0x00100001);
    tx_show(8);
    out("CSC: written");
    tx_end("tx_csc");
}

// ---------------------------------------------------------------- tx_formats: what each format's texels read as
typedef struct { const char *name; uint32_t color, bytes, sign; int whole; } tx_bump_format_t;
static const tx_bump_format_t tx_bump_formats[] = {
    {"R6G5B5", 0x27, 2, 0, 0},                    {"R6G5B5 signed", 0x27, 2, 0xf0000000, 0}, {"R6G5B5 signed GB", 0x27, 2, 0xc0000000, 0},
    {"G8B8", 0x28, 2, 0, 0},                      {"G8B8 signed", 0x28, 2, 0xf0000000, 1},   {"A8R8G8B8 signed", 0x06, 4, 0xf0000000, 1},
    {"R8B8 signed", 0x29, 2, 0xf0000000, 0},      {"A8B8G8R8 signed A", 0x3a, 4, 0x10000000, 0},
    {"A8Y8 signed", 0x1a, 2, 0xf0000000, 0},      {"R5G6B5 signed", 0x05, 2, 0xf0000000, 0}, // these two are not run
};
// 256 texels holding n in their channels; all of them, or n = 0, 4, 8 ... 252 then 255, 127, 129, 1 (64 for the 5
// and 6 bit ones).
static void tx_bumps(const tx_bump_format_t *list, unsigned lists)
{
    for (unsigned f = 0; f < lists; f++) {
        uint32_t offset;
        uint8_t *at = tx_alloc(256 * 4, &offset);
        for (uint32_t k = 0; k < 256; k++) {
            if (list[f].bytes == 4) ((uint32_t *)at)[k] = (k * 0x01010101u) ^ 0x00004020u;
            else if (list[f].color == 0x27) ((uint16_t *)at)[k] = (uint16_t)((k & 63) << 10 | ((k + 7) & 31) << 5 | (k & 31));
            else if (list[f].color == 0x05) ((uint16_t *)at)[k] = (uint16_t)((k & 31) << 11 | (k & 63) << 5 | ((k + 3) & 31));
            else ((uint16_t *)at)[k] = (uint16_t)(((k ^ 0x55) & 255) << 8 | k);
        }
        tx_bind(0, offset, tx_format(list[f].color, 1, 8, 0), 0x00030303, TX_ON, 0, TX_NEAREST | list[f].sign, 0);
        const int fields = list[f].color == 0x27 || list[f].color == 0x05, count = fields ? 64 : list[f].whole ? 256 : 68;
        for (int negated = 0; negated < 2; negated++) {
            if (negated) tx_show_negated(8); else tx_show(8);
            tx_clear();
            tx_picture(256, 1, 0);
            unsigned n = 0;
            for (int k = 0; k < count; k++) {
                static const uint8_t ends[4] = {255, 127, 129, 1};
                const uint32_t c = tx_px(fields || list[f].whole ? k : k < 64 ? k * 4 : ends[k - 64], 0);
                for (int b = 3; b >= 0; b--) tx_bytes[n++] = (uint8_t)(c >> (b * 8));
            }
            char label[48];
            snprintf(label, sizeof label, "%s %s: ARGB of %d", list[f].name, negated ? "below zero" : "above zero", count);
            tx_hex(label, tx_bytes, n);
        }
        tx_show(8);
    }
}
static void tx_formats(void)
{
    if (!tx_begin("tx_formats")) return;
    tx_stages(1, 0, 0, 0);
    // Each a 64x1 row: linear formats and swizzled ones (64 texels in a 64x64's first row would scatter, so a 64x1).
    static const struct { const char *name; uint32_t color, bytes, linear; } formats[] = {
        {"A1R5G5B5", 0x02, 2, 0}, {"X1R5G5B5", 0x03, 2, 0},  {"A4R4G4B4", 0x04, 2, 0},  {"R5G6B5", 0x05, 2, 0},    {"A8R8G8B8", 0x06, 4, 0},
        {"X8R8G8B8", 0x07, 4, 0}, {"Y8", 0x00, 1, 0},        {"AY8", 0x01, 1, 0},       {"A8", 0x19, 1, 0},        {"A8Y8", 0x1a, 2, 0},
        {"R6G5B5", 0x27, 2, 0},   {"G8B8", 0x28, 2, 0},      {"R8B8", 0x29, 2, 0},      {"A8B8G8R8", 0x3a, 4, 0},  {"B8G8R8A8", 0x3b, 4, 0},
        {"R8G8B8A8", 0x3c, 4, 0}, {"L A1R5G5B5", 0x10, 2, 1}, {"L R5G6B5", 0x11, 2, 1}, {"L A8R8G8B8", 0x12, 4, 1}, {"L Y8", 0x13, 1, 1},
        {"L G8B8", 0x17, 2, 1},   {"L AY8", 0x1b, 1, 1},     {"L X1R5G5B5", 0x1c, 2, 1}, {"L A4R4G4B4", 0x1d, 2, 1}, {"L X8R8G8B8", 0x1e, 4, 1},
        {"L A8", 0x1f, 1, 1},     {"L A8Y8", 0x20, 2, 1},    {"L A8B8G8R8", 0x3f, 4, 1}, {"L B8G8R8A8", 0x40, 4, 1}, {"L R8G8B8A8", 0x41, 4, 1},
    };
    for (unsigned f = 0; f < sizeof formats / sizeof formats[0]; f++) {
        uint32_t offset;
        uint8_t *at = tx_alloc(64 * 4 * 4, &offset);
        tx_seed = 0x8f1bbcdcu + f; // the first 32 texels 16 bits step through every field, the rest are at random
        for (uint32_t k = 0; k < 64; k++) {
            const uint32_t r = tx_rng();
            uint32_t v = k < 32 ? (formats[f].bytes == 2 ? k << 11 | (k * 2 + (k & 1)) << 5 | k | (k & 1) << 15 : k * 0x08080808u + k * 0x10) : r;
            if (formats[f].bytes == 4) ((uint32_t *)at)[k] = v;
            else if (formats[f].bytes == 2) ((uint16_t *)at)[k] = (uint16_t)v;
            else at[k] = (uint8_t)(k < 32 ? k * 8 + (k & 7) : r);
        }
        if (formats[f].linear) tx_bind(0, offset, tx_format(formats[f].color, 1, 0, 0), 0x00030303, TX_ON, 256, TX_NEAREST, 64 << 16 | 1);
        else tx_bind(0, offset, tx_format(formats[f].color, 1, 6, 0), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        tx_picture(64, 1, (int)formats[f].linear);
        char label[48];
        snprintf(label, sizeof label, "%s: ARGB of 64", formats[f].name);
        tx_argb_hex(label, 0, 64);
        if (f % 8 == 7) poll_pads();
    }
    // The bump formats' bytes, plain, with the sign bits of FILTER, and what is below zero (negated in the combiner).
    tx_bumps(tx_bump_formats, sizeof tx_bump_formats / sizeof tx_bump_formats[0] - 2);
    poll_pads();
    // Bilinear between two texels, signed and not: the fraction's and the blend's rounding. Texels alternate 00407F81
    // and FFC1817F (channel pairs 00/FF, 40/C1, 7F/81, 81/7F), sampled at u = 10.5 + k/64 texels.
    uint32_t pairs_p;
    uint32_t *pairs = (uint32_t *)tx_alloc(64 * 4, &pairs_p);
    for (uint32_t k = 0; k < 64; k++) pairs[k] = k & 1 ? 0xffc1817fu : 0x00407f81u;
    for (int sign = 0; sign < 2; sign++)
        for (int negated = 0; negated <= sign; negated++) {
            if (negated) tx_show_negated(8); else tx_show(8);
            tx_bind(0, pairs_p, tx_format(0x06, 1, 6, 0), 0x00030303, TX_ON, 0, TX_SMOOTH | (sign ? 0xf0000000u : 0), 0);
            tx_clear();
            for (unsigned k = 0; k < 65; k++) tx_cell(k, (10.5 + k / 64.0) / 64, 0.5, 0, 1);
            tx_draw();
            char label[48];
            snprintf(label, sizeof label, "bilinear %s%s: ARGB of 65", sign ? "signed" : "plain", negated ? " below zero" : "");
            tx_hex_px(label, 0, 65, 0x01010101);
        }
    tx_show(8);
    out("texture formats: written");
    tx_end("tx_formats");
}

// ---------------------------------------------------------------- tx_wrap: wrapping
static void tx_wrap_run(const char *label, double from, double step, double unit, unsigned count)
{
    tx_clear();
    for (unsigned k = 0; k < count; k++) tx_cell(k, (from + k * step) * unit, 4.5 * unit, 0, 1);
    tx_draw();
    tx_hex_px(label, 0, count, 0x01010000); // alpha, red
}
static void tx_wrap(void)
{
    if (!tx_begin("tx_wrap")) return;
    tx_stages(1, 0, 0, 0);
    uint32_t swizzled_p, linear_p;
    uint32_t *swizzled = (uint32_t *)tx_alloc(8 * 8 * 4, &swizzled_p), *linear = (uint32_t *)tx_alloc(64 * 8, &linear_p);
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++)
            swizzled[tx_swizzle(x, y, 0, 3, 3, 0)] = linear[y * 16 + x] = 0xff000000u | (16 + x * 32) << 16 | (16 + y * 32) << 8;
    for (uint32_t mode = 1; mode <= 5; mode++)
        for (int smooth = 0; smooth < 2; smooth++) {
            char label[64];
            tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0x40ff8020);
            tx_bind(0, swizzled_p, tx_format(0x06, 1, 3, 3), mode * 0x010101, TX_ON, 0, smooth ? TX_SMOOTH : TX_NEAREST, 0);
            snprintf(label, sizeof label, "swizzled mode %u %s u = -12 + k/4: alpha red", (unsigned)mode, smooth ? "bilinear" : "nearest");
            tx_wrap_run(label, -12, 0.25, 1.0 / 8, 130);
            if (mode < 3) continue; // the linear texture under modes 3-5 only
            tx_bind(0, linear_p, tx_format(0x12, 1, 0, 0), mode * 0x010101, TX_ON, 64, smooth ? TX_SMOOTH : TX_NEAREST, 8 << 16 | 8);
            snprintf(label, sizeof label, "linear mode %u %s u = -12 + k/4", (unsigned)mode, smooth ? "bilinear" : "nearest");
            tx_wrap_run(label, -12, 0.25, 1, 130);
        }
    poll_pads();
    // Fine steps at the edges: u = -1 + k/64 and 7 + k/64, border and both clamps, bilinear.
    for (uint32_t mode = 3; mode <= 5; mode++) {
        char label[64];
        tx_bind(0, swizzled_p, tx_format(0x06, 1, 3, 3), mode * 0x010101, TX_ON, 0, TX_SMOOTH, 0);
        snprintf(label, sizeof label, "mode %u fine u = -1 + k/64", (unsigned)mode);
        tx_wrap_run(label, -1, 1.0 / 64, 1.0 / 8, 129);
        snprintf(label, sizeof label, "mode %u fine u = 7 + k/64", (unsigned)mode);
        tx_wrap_run(label, 7, 1.0 / 64, 1.0 / 8, 129);
    }
    // Nearest at an exact texel edge: u = 3 + (k-32)/16384 texels, both layouts; the texel chosen.
    for (int layout = 0; layout < 2; layout++) {
        if (layout) tx_bind(0, linear_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 64, TX_NEAREST, 8 << 16 | 8);
        else tx_bind(0, swizzled_p, tx_format(0x06, 1, 3, 3), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_wrap_run(layout ? "linear nearest u = 3 + (k-32)/16384" : "swizzled nearest u = 3 + (k-32)/16384", 3 - 32.0 / 16384, 1.0 / 16384, layout ? 1 : 1.0 / 8, 65);
    }
    // Cylinder wrap: 64 pixels from .9 to .1, .1 to .9, .7 to .3 and .2 to .6, off then on; the ramp 64 texels.
    uint32_t ramp_p;
    uint32_t *ramp = (uint32_t *)tx_alloc(64 * 4, &ramp_p);
    for (uint32_t x = 0; x < 64; x++) ramp[x] = 0xff000000u | x * 4 << 16;
    tx_clear();
    for (int row = 0; row < 8; row++)
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, down = k >= 2;
            static const float ends[4][2] = {{0.9f, 0.1f}, {0.1f, 0.9f}, {0.7f, 0.3f}, {0.2f, 0.6f}};
            tx_vertex_t *v = tx_corner(8 + right * 64, 8 + row * 8 + down * 4);
            tx_tex(v, 0, ends[row & 3][right], 0.5, 0, 1);
            if (row >= 4 && right) v->pos[3] = 1; // the same w
        }
    for (unsigned row = 0; row < 8; row++) {
        tx_bind(0, ramp_p, tx_format(0x06, 1, 6, 0), row >= 4 ? 0x00010111 : 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_draw_range(row * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
    }
    tx_idle();
    tx_n = 0;
    for (int row = 0; row < 8; row++) {
        for (int x = 0; x < 64; x++) tx_bytes[x] = (uint8_t)(tx_px(8 + x, 10 + row * 8) >> 16);
        char label[48];
        snprintf(label, sizeof label, "cylinder %s ends %d: red of 64", row >= 4 ? "on" : "off", row & 3);
        tx_hex(label, tx_bytes, 64);
    }
    out("wrapping: written");
    tx_end("tx_wrap");
}

// ---------------------------------------------------------------- tx_key: color keys and alpha kill
static void tx_key_clear(void) // to 12345678: what a culled pixel leaves
{
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0, 0x12345678, 0xf0);
    pb_end(p);
}
static void tx_key(void)
{
    if (!tx_begin("tx_key")) return;
    tx_stages(1, 0, 0, 0);
    uint32_t argb_p, x_p, rgb_p;
    uint32_t *argb = (uint32_t *)tx_alloc(8 * 4, &argb_p), *xrgb = (uint32_t *)tx_alloc(8 * 4, &x_p);
    uint16_t *rgb = (uint16_t *)tx_alloc(8 * 2, &rgb_p);
    // Texels: the key, the key with alpha 0, another with alpha 0, another, the key, a near key (blue + 1), alpha 1,
    // white.
    static const uint32_t texels[8] = {0xff4080c0, 0x004080c0, 0x00302010, 0xff302010, 0xff4080c0, 0xff4080c1, 0x01506070, 0xffffffff};
    for (int k = 0; k < 8; k++) {
        argb[k] = xrgb[k] = texels[k];
        rgb[k] = (uint16_t)((texels[k] >> 8 & 0xf800) | (texels[k] >> 5 & 0x7e0) | (texels[k] >> 3 & 31));
    }
    // A8R8G8B8 under every operation (bits 1:0) with and without alpha kill (bit 2), nearest and bilinear; then the
    // other formats and keys under operation 1: what is compared with what.
    static const struct { const char *name; uint32_t color, key; int texels; } keys[] = {
        {"A8R8G8B8 key FF4080C0", 0x06, 0xff4080c0, 0}, {"A8R8G8B8 key 004080C0", 0x06, 0x004080c0, 0}, {"X8R8G8B8 key FF4080C0", 0x07, 0xff4080c0, 1},
        {"X8R8G8B8 key 004080C0", 0x07, 0x004080c0, 1}, {"R5G6B5 key 4418", 0x05, 0x4418, 2},           {"R5G6B5 key FF4080C0", 0x05, 0xff4080c0, 2},
        {"R5G6B5 key FF4282C6", 0x05, 0xff4282c6, 2},   {"R5G6B5 key 004282C6", 0x05, 0x004282c6, 2},   {"R5G6B5 key FFFF4418", 0x05, 0xffff4418, 2},
        {"I8 key FF4080C0", 0x0b, 0xff4080c0, 3},       {"I8 key 3", 0x0b, 3, 3},                       {"I8 key 03030303", 0x0b, 0x03030303, 3},
        {"A1R5G5B5 key C218", 0x02, 0xc218, 4},         {"A1R5G5B5 key FF4284C6", 0x02, 0xff4284c6, 4}, {"Y8 key 80", 0x00, 0x80, 5}, {"Y8 key FF808080", 0x00, 0xff808080, 5},
    };
    uint32_t palette_p, others_p[6];
    uint32_t *palette = (uint32_t *)tx_alloc(1024, &palette_p);
    for (int k = 0; k < 256; k++) palette[k] = 0xff000000u | (uint32_t)k * 0x050301u;
    palette[3] = 0xff4080c0;
    uint8_t *index = tx_alloc(8, &others_p[3]);
    uint16_t *one = (uint16_t *)tx_alloc(16, &others_p[4]);
    uint8_t *grey = tx_alloc(8, &others_p[5]);
    others_p[0] = argb_p; others_p[1] = x_p; others_p[2] = rgb_p;
    for (int k = 0; k < 8; k++) {
        index[k] = (uint8_t)k;
        one[k] = (uint16_t)((texels[k] >> 16 & 0x8000) | (texels[k] >> 9 & 0x7c00) | (texels[k] >> 6 & 0x3e0) | (texels[k] >> 3 & 31));
        grey[k] = (uint8_t)(k * 16 + 64);
    }
    tx_put1(NV097_SET_TEXTURE_PALETTE, palette_p);
    for (unsigned c = 0; c < sizeof keys / sizeof keys[0]; c++)
        for (uint32_t mode = 0; mode < 8; mode++)
            for (int smooth = 0; smooth < 2; smooth++) {
                if (c && (mode != 1 || smooth)) continue;
                tx_put1(NV097_SET_COLOR_KEY_COLOR, keys[c].key);
                tx_bind(0, others_p[keys[c].texels], tx_format(keys[c].color, 1, 3, 0), 0x00030303, TX_ON | mode, 0, smooth ? TX_SMOOTH : TX_NEAREST, 0);
                tx_key_clear();
                const unsigned count = smooth ? 57 : 8;
                for (unsigned k = 0; k < count; k++) tx_cell(k, (smooth ? 0.5 + k / 8.0 : k + 0.5) / 8, 0.5, 0, 1);
                tx_draw();
                char label[64];
                snprintf(label, sizeof label, "%s control %u %s", keys[c].name, (unsigned)mode, smooth ? "bilinear (.5 + k/8)" : "nearest");
                if (smooth) tx_hex_px(label, 0, count, 0x01010101); else tx_words_px(label, 0, count);
            }
    tx_put1(NV097_SET_COLOR_KEY_COLOR, texels[0]);
    poll_pads();
    // The keyed texels through the alpha test (greater than 0), A8R8G8B8 under every control.
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_ALPHA_TEST_ENABLE, 1);
    p = pb_push1(p, NV097_SET_ALPHA_FUNC, 0x0204); // greater than 0
    p = pb_push1(p, NV097_SET_ALPHA_REF, 0);
    pb_end(p);
    for (uint32_t mode = 0; mode < 8; mode++) {
        tx_bind(0, argb_p, tx_format(0x06, 1, 3, 0), 0x00030303, TX_ON | mode, 0, TX_NEAREST, 0);
        tx_key_clear();
        for (unsigned k = 0; k < 8; k++) tx_cell(k, (k + 0.5) / 8, 0.5, 0, 1);
        tx_draw();
        char label[64];
        snprintf(label, sizeof label, "with the alpha test, control %u", (unsigned)mode);
        tx_words_px(label, 0, 8);
    }
    tx_put1(NV097_SET_ALPHA_TEST_ENABLE, 0);
    tx_put1(NV097_SET_COLOR_KEY_COLOR, 0);
    out("color keys: written");
    tx_end("tx_key");
}

// ---------------------------------------------------------------- tx_volume: volumes
static void tx_volume(void)
{
    if (!tx_begin("tx_volume")) return;
    tx_stages(2, 0, 0, 0);
    // The texel order: texel n of memory holds n; every texel read, for 8x8x8, 16x4x8 and 4x8x2.
    static const uint8_t sizes[3][3] = {{3, 3, 3}, {4, 2, 3}, {2, 3, 1}};
    for (int s = 0; s < 3; s++) {
        const int lx = sizes[s][0], ly = sizes[s][1], lz = sizes[s][2];
        const unsigned count = 1u << (lx + ly + lz);
        uint32_t offset;
        uint32_t *at = (uint32_t *)tx_alloc(count * 4, &offset);
        for (uint32_t n = 0; n < count; n++) at[n] = 0xff000000u | n;
        tx_bind(0, offset, (tx_format(0x06, 1, (uint32_t)lx, (uint32_t)ly) & ~0xf0u) | 0x30 | (uint32_t)lz << 28, 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        for (unsigned k = 0; k < count; k++)
            tx_cell(k, ((k & ((1u << lx) - 1)) + 0.5) / (1 << lx), ((k >> lx & ((1u << ly) - 1)) + 0.5) / (1 << ly), ((k >> (lx + ly)) + 0.5) / (1 << lz), 1);
        tx_draw();
        char label[64];
        snprintf(label, sizeof label, "order of %dx%dx%d, x fastest: 16-bit", 1 << lx, 1 << ly, 1 << lz);
        tx_hex_px(label, 0, count, 0x00000101);
    }
    // DXT1 and DXT3 volumes 8x8x8 and 8x8x2: block n of memory is one color, green n; by slice, row, column of blocks.
    for (int kind = 0; kind < 3; kind++) {
        const uint32_t block = kind == 1 ? 16 : 8, deep = kind == 2 ? 2 : 8, color = kind == 1 ? 0x0e : 0x0c;
        uint32_t offset;
        uint8_t *at = tx_alloc(32 * 16, &offset);
        for (uint32_t n = 0; n < 4 * deep; n++) {
            uint32_t *w = (uint32_t *)(at + n * block);
            if (block == 16) { w[0] = w[1] = 0xffffffffu; w += 2; }
            w[0] = (n << 5) * 0x10001u;
            w[1] = 0;
        }
        tx_bind(0, offset, (tx_format(color, 1, 3, 3) & ~0xf0u) | 0x30 | (deep == 2 ? 1u : 3u) << 28, 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        for (unsigned k = 0; k < 4 * deep; k++) tx_cell(k, (k & 1) * 0.5 + 0.2, (k >> 1 & 1) * 0.5 + 0.2, ((k >> 2) + 0.5) / deep, 1);
        tx_draw();
        tx_hex_px(kind == 0 ? "DXT1 8x8x8: green of block" : kind == 1 ? "DXT3 8x8x8: green of block" : "DXT1 8x8x2: green of block", 0, 4 * deep, 0x00000100);
    }
    poll_pads();
    // Filtering across slices: red 255 on odd slices, blue the slice * 32; r = k/64 - .25 (97), nearest and smooth,
    // repeat, clamp, mirror and border; with q 2 and as PROJECT2D.
    uint32_t stack_p;
    uint32_t *stack = (uint32_t *)tx_alloc(512 * 4, &stack_p);
    for (uint32_t z = 0; z < 8; z++)
        for (uint32_t y = 0; y < 8; y++)
            for (uint32_t x = 0; x < 8; x++) stack[tx_swizzle(x, y, z, 3, 3, 3)] = 0xff000000u | (z & 1 ? 0xff0000u : 0) | (x & 1 ? 0xff00u : 0) | z * 32;
    static const struct { const char *name; uint32_t mode, filter, address; float q; } cases[] = {
        {"nearest repeat", 2, TX_NEAREST, 0x00010101, 1}, {"smooth repeat", 2, TX_SMOOTH, 0x00010101, 1}, {"smooth clamp", 2, TX_SMOOTH, 0x00030303, 1},
        {"smooth mirror", 2, TX_SMOOTH, 0x00020202, 1},   {"smooth repeat q 2", 2, TX_SMOOTH, 0x00010101, 2}, {"nearest, project 2d", 1, TX_NEAREST, 0x00010101, 1},
        {"smooth border", 2, TX_SMOOTH, 0x00040404, 1},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        tx_stages(cases[c].mode, 0, 0, 0);
        tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0xff00ff00);
        tx_bind(0, stack_p, (tx_format(0x06, 1, 3, 3) & ~0xf0u) | 0x30 | 3u << 28, cases[c].address, TX_ON, 0, cases[c].filter, 0);
        tx_clear();
        for (unsigned k = 0; k < 97; k++) tx_cell(k, 0.5 / 8 * cases[c].q, 0.5 / 8 * cases[c].q, (k / 64.0 - 0.25) * cases[c].q, cases[c].q);
        tx_draw();
        char label[64];
        snprintf(label, sizeof label, "%s r = k/64 - .25: RGB", cases[c].name);
        tx_hex_px(label, 0, 97, 0x00010101);
    }
    tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0);
    // All three at once: between eight texels of noise, at 125 places.
    uint32_t noise_p;
    uint32_t *noise = (uint32_t *)tx_alloc(64 * 4, &noise_p);
    tx_seed = 0x14057b7eu;
    for (int k = 0; k < 64; k++) noise[k] = tx_rng();
    tx_stages(2, 0, 0, 0);
    tx_bind(0, noise_p, (tx_format(0x06, 1, 2, 2) & ~0xf0u) | 0x30 | 2u << 28, 0x00010101, TX_ON, 0, TX_SMOOTH, 0);
    tx_clear();
    for (unsigned k = 0; k < 125; k++) tx_cell(k, (1.5 + (k % 5) / 4.0) / 4, (1.5 + (k / 5 % 5) / 4.0) / 4, (1.5 + (k / 25) / 4.0) / 4, 1);
    tx_draw();
    tx_words_px("noise 4x4x4 at 1.5 + (x, y, z)/4: ARGB of 125", 0, 125);
    data_words("the noise, as stored", noise, 64);
    out("volumes: written");
    tx_end("tx_volume");
}

// ---------------------------------------------------------------- tx_coords: coordinates far out, and q
static void tx_coords(void)
{
    if (!tx_begin("tx_coords")) return;
    tx_stages(1, 0, 0, 0);
    uint32_t columns_p, linear_p;
    uint32_t *columns = (uint32_t *)tx_alloc(64 * 64 * 4, &columns_p), *linear = (uint32_t *)tx_alloc(64 * 64 * 4, &linear_p);
    for (uint32_t y = 0; y < 64; y++)
        for (uint32_t x = 0; x < 64; x++)
            columns[tx_swizzle(x, y, 0, 6, 6, 0)] = linear[y * 64 + x] = 0xff000000u | (x & 1 ? 0xff0000u : 0) | x * 4 << 8 | y * 4;
    // u = N + (10.5 + k/32)/64 and bilinear: red is the fraction (a step of 8), N from 0 to 2^21; then the same
    // negative.
    for (int sign = 0; sign < 2; sign++)
        for (int power = 0; power < 22; power += power < 6 ? 6 : 1) {
            const double base = power ? (double)(1u << power) : 0;
            tx_bind(0, columns_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON, 0, TX_SMOOTH, 0);
            tx_clear();
            for (unsigned k = 0; k < 64; k++) tx_cell(k, (sign ? -base : base) + (10.5 + k / 32.0) / 64, 0.5 / 64, 0, 1);
            tx_draw();
            char label[48];
            snprintf(label, sizeof label, "N %s2^%d (0 for 2^0) + (10.5 + k/32)/64: red", sign ? "-" : "", power);
            tx_hex_px(label, 0, 64, 0x00010000);
        }
    poll_pads();
    // The same under interpolation: 64 pixels from N to N + 1/16 (4 texels).
    tx_bind(0, columns_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON, 0, TX_SMOOTH, 0);
    tx_clear();
    for (int row = 0; row < 16; row++)
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, down = k >= 2;
            const double n = row ? (double)(1u << (row + 4)) : 0;
            tx_tex(tx_corner(8 + right * 64, 8 + row * 8 + down * 4), 0, n + (8.5 + right * 4) / 64, 0.5 / 64, 0, 1);
        }
    tx_draw();
    for (int row = 0; row < 16; row++) {
        for (int x = 0; x < 64; x++) tx_bytes[x] = (uint8_t)(tx_px(8 + x, 10 + row * 8) >> 16);
        char label[48];
        snprintf(label, sizeof label, "interpolated N 2^%d (0 in the first): red of 64", row + 4);
        tx_hex(label, tx_bytes, 64);
    }
    // q: s = 10.5/64, t = 20.5/64 times q; q = 1, 2, 1e-3, 1e6, 1e-10, -1, -0.5, 0, -0, inf, nan, 1e-39, and then
    // not times q.
    static const uint32_t q_words[12] = {0x3f800000, 0x40000000, 0x3a83126f, 0x49742400, 0x2edbe6ff, 0xbf800000, 0xbf000000, 0, 0x80000000, 0x7f800000, 0x7fc00000, 0x000ae398};
    tx_bind(0, columns_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    tx_clear();
    for (unsigned k = 0; k < 24; k++) {
        const float q = as_float(q_words[k % 12]);
        const double m = k < 12 ? q : 1;
        tx_cell(k, 10.5 / 64 * m, 20.5 / 64 * m, 0, q);
    }
    tx_draw();
    tx_words_px("q cases: 12 with s t times q, 12 without", 0, 24);
    // Odd s: nan, inf, -inf, -0, max, -max, +-(2^23 + 1) (repeat, then clamp, then linear clamp).
    static const uint32_t s_words[8] = {0x7fc00000, 0x7f800000, 0xff800000, 0x80000000, 0x7f7fffff, 0xff7fffff, 0x4b000001, 0xcb000001};
    for (int c = 0; c < 3; c++) {
        if (c == 2) tx_bind(0, linear_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 256, TX_NEAREST, 64 << 16 | 64);
        else tx_bind(0, columns_p, tx_format(0x06, 1, 6, 6), c ? 0x00030303 : 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        for (unsigned k = 0; k < 8; k++) tx_cell(k, as_float(s_words[k]), c == 2 ? 20.5 : 20.5 / 64, 0, 1);
        tx_draw();
        tx_words_px(c == 0 ? "odd s, repeat" : c == 1 ? "odd s, clamp" : "odd s, linear clamp", 0, 8);
    }
    // q across a rectangle, 64 pixels: through zero (-1 to 1), and 1 to 64, s = .5 q + .. : the texel.
    tx_bind(0, columns_p, tx_format(0x06, 1, 6, 6), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    tx_clear();
    for (int row = 0; row < 4; row++)
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, down = k >= 2;
            static const float ends[4][4] = {{0, 1, -1, 1}, {0, 8, 1, 64}, {0, 8, 64, 1}, {0.25f, 0.25f, -1, 1}}; // s0 s1 q0 q1
            tx_tex(tx_corner(8 + right * 64, 8 + row * 8 + down * 4), 0, ends[row][right], 0, 0, ends[row][2 + right]);
        }
    tx_draw();
    for (int row = 0; row < 4; row++) {
        for (int x = 0; x < 64; x++) tx_bytes[x] = (uint8_t)(tx_px(8 + x, 10 + row * 8) >> 8);
        char label[32];
        snprintf(label, sizeof label, "q row %d: column * 4 of 64", row);
        tx_hex(label, tx_bytes, 64);
    }
    out("coordinates: written");
    tx_end("tx_coords");
}

// ---------------------------------------------------------------- tx_cube: cube maps
static void tx_cube(void)
{
    if (!tx_begin("tx_cube")) return;
    uint32_t offset;
    uint32_t *at = (uint32_t *)tx_alloc(6 * 256, &offset);
    for (uint32_t face = 0; face < 6; face++)
        for (uint32_t y = 0; y < 8; y++)
            for (uint32_t x = 0; x < 8; x++) at[face * 64 + tx_swizzle(x, y, 0, 3, 3, 0)] = 0xff000000u | (face * 40 + 10) << 16 | (16 + x * 32) << 8 | (16 + y * 32);
    tx_stages(3, 0, 0, 0);
    for (int smooth = 0; smooth < 2; smooth++) {
        tx_bind(0, offset, tx_format(0x06, 1, 3, 3) | 4, 0x00030303, TX_ON, 0, smooth ? TX_SMOOTH : TX_NEAREST, 0);
        tx_clear();
        for (unsigned k = 0; k < 27; k++) tx_cell(k, (int)(k % 3) - 1, (int)(k / 3 % 3) - 1, (int)(k / 9) - 1, 1); // the ties among them
        for (unsigned k = 27; k < 27 + 64 * 3; k++) { // across the edges +x/+y, +x/+z, -z/-y: 64 steps
            const double t = 0.75 + ((k - 27) % 64) / 128.0;
            if (k < 27 + 64) tx_cell(k, 1, t, 0.3, 1);
            else if (k < 27 + 128) tx_cell(k, 1, -0.2, t, 1);
            else tx_cell(k, 0.1, -t, -1, 1);
        }
        tx_draw();
        tx_hex_px(smooth ? "smooth: 27 directions, 3 edges of 64: RGB" : "nearest: 27 directions, 3 edges of 64: RGB", 0, 27 + 192, 0x00010101);
    }
    out("cube maps: written");
    tx_end("tx_cube");
}

// ---------------------------------------------------------------- tx_dot: dot products' mappings
static void tx_dot(void)
{
    if (!tx_begin("tx_dot")) return;
    tx_identity();
    // Stage 0 the byte n (16x16 texels), stages 1 and 2 take dot products with (m, 0, 0) and (0, m, 0), whose results
    // address the identity picture: red the first (the mapped red, or HI), green the second (green, or LO). m .9 and
    // 14.4; mappings 0-4 and 7.
    uint32_t bytes_p, hilo_p;
    uint32_t *bytes = (uint32_t *)tx_alloc(256 * 4, &bytes_p), *hilo = (uint32_t *)tx_alloc(256 * 4, &hilo_p);
    tx_seed = 0x3c6ef372u;
    for (uint32_t n = 0; n < 256; n++) {
        const uint32_t t = tx_swizzle(n & 15, n >> 4, 0, 4, 4, 0), r = tx_rng();
        bytes[t] = 0xff000000u | n << 16 | (255 - n) << 8 | (n ^ 0x80);
        // HILO: the word's halves; edges first, then at random.
        static const uint16_t edges[16] = {0, 1, 0x7fff, 0x8000, 0x8001, 0xffff, 0xfffe, 0x4000, 0xc000, 0x00ff, 0xff00, 0x0100, 0x7f00, 0x80ff, 0x5a82, 0xa57e};
        hilo[t] = n < 16 ? (uint32_t)edges[n] << 16 : n < 32 ? edges[n - 16] : r;
    }
    tx_stages(1, 17, 9, 0);
    tx_show(10);
    tx_bind(2, tx_identity_p, tx_format(0x06, 1, 8, 8), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    for (uint32_t mapping = 0; mapping < 8; mapping++)
        for (int fine = 0; fine < 2 && mapping != 5 && mapping != 6; fine++) {
            const double m = fine ? 14.4 : 0.9;
            tx_bind(0, mapping < 4 ? bytes_p : hilo_p, tx_format(0x06, 1, 4, 4), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
            tx_put1(NV097_SET_DOT_RGBMAPPING, mapping | mapping << 4);
            const unsigned count = mapping < 4 ? 256 : 128;
            tx_clear();
            for (unsigned n = 0; n < count; n++) {
                tx_vertex_t *v = tx_cell(n, ((n & 15) + 0.5) / 16, (n / 16 + 0.5) / 16, 0, 1);
                for (int k = 0; k < 4; k++) { tx_tex(v + k, 1, m, 0, 0, 1); tx_tex(v + k, 2, 0, m, 0, 1); }
            }
            tx_draw();
            char label[48];
            snprintf(label, sizeof label, "mapping %u x %s: red green of %u", (unsigned)mapping, fine ? "14.4" : ".9", count);
            tx_hex_px(label, 0, count, 0x00010100);
        }
    // HILO's third component: (0, 0, m) in stage 1 and 2 alike.
    for (uint32_t mapping = 4; mapping < 8; mapping++) {
        if (mapping == 5 || mapping == 6) continue;
        tx_bind(0, hilo_p, tx_format(0x06, 1, 4, 4), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_put1(NV097_SET_DOT_RGBMAPPING, mapping | mapping << 4);
        tx_clear();
        for (unsigned n = 0; n < 128; n++) {
            tx_vertex_t *v = tx_cell(n, ((n & 15) + 0.5) / 16, (n / 16 + 0.5) / 16, 0, 1);
            for (int k = 0; k < 4; k++) { tx_tex(v + k, 1, 0, 0, 0.9, 1); tx_tex(v + k, 2, 0, 0, 14.4, 1); }
        }
        tx_draw();
        char label[48];
        snprintf(label, sizeof label, "mapping %u third x .9, x 14.4: of 128", (unsigned)mapping);
        tx_hex_px(label, 0, 128, 0x00010100);
    }
    tx_put1(NV097_SET_DOT_RGBMAPPING, 0);
    out("dot mappings: written");
    tx_end("tx_dot");
}

// ---------------------------------------------------------------- tx_lights: lights
static void tx_lights(void)
{
    if (!tx_begin("tx_lights")) return;
    tx_fixed_setup();
    tx_show(4);
    tx_put1(NV097_SET_SPECULAR_ENABLE, 1);
    // N.L: the normal (0, 0, k/256), the light color (1, 8, 64), one infinite light.
    tx_light(0x0c, 1, 8, 64);
    tx_clear();
    for (unsigned k = 0; k < 257; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), 0, 0, k / 256.0f);
    tx_draw();
    tx_hex_px("N.L = k/256, RGB x1 x8 x64", 0, 257, 0x00010101);
    // Normals made unit: directions (x, y, z), then zero and tiny ones, with normalization off and on; the light
    // (.6, 0, .8).
    static const float normals[10][3] = {{0, 0, 1}, {0, 0, 4}, {0.3f, 0.2f, 0.1f}, {3, 4, 12}, {0, 0, 0}, {1e-20f, 0, 1e-20f}, {1e-10f, 0, 1e-10f}, {1e20f, 0, 1e20f}, {0, 0, -1}, {0.01f, 0, 0.5f}};
    tx_light(0x0c, 1, 0.5f, 0.25f);
    tx_light(0x34, 0.6f, 0, 0.8f);
    for (uint32_t normalize = 0; normalize < 2; normalize++) {
        tx_put1(0x03a4, normalize);
        tx_clear();
        for (unsigned k = 0; k < 10; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), normals[k][0], normals[k][1], normals[k][2]);
        tx_draw();
        tx_words_px(normalize ? "normals, normalized" : "normals, as given", 0, 10);
    }
    tx_put1(0x03a4, 0);
    // An infinite light's direction not of unit length.
    for (int k = 0; k < 3; k++) {
        static const float lengths[3] = {0.5f, 2, 0};
        tx_light(0x34, 0, 0, lengths[k]);
        tx_clear();
        tx_normal(tx_cell(0, 0, 0, 0, 1), 0, 0, 0.5f);
        tx_draw();
        data("direction length*10 %d: %08X\r\n", (int)(lengths[k] * 10), (unsigned)tx_cell_px(0));
    }
    tx_light(0x34, 0, 0, 1);
    poll_pads();
    // A local light at (0, 0, d), every vertex at the eye: attenuation 1 / (a0 + a1 d + a2 d d), and the range.
    tx_matrix(0x0480, tx_at_origin);
    tx_put1(NV097_SET_LIGHT_ENABLE_MASK, 2);
    tx_light(0x0c, 1, 8, 64);
    static const struct { float a[3], range; } locals[] = {
        {{1, 0, 0}, 4}, {{0, 1, 0}, 1e30f}, {{0, 0, 1}, 1e30f}, {{1, 0.5f, 0.25f}, 1e30f}, {{0, 0, 0}, 1e30f}, {{1, 0, 0}, 0}, {{0.25f, 0, 0}, 1e30f}, {{-1, 0, 0}, 1e30f},
    };
    for (unsigned l = 0; l < sizeof locals / sizeof locals[0]; l++) {
        tx_light(0x68, locals[l].a[0], locals[l].a[1], locals[l].a[2]);
        tx_putf(0x1024, locals[l].range);
        tx_clear();
        for (unsigned k = 0; k < 40; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), 0, 0, 1);
        for (unsigned k = 0; k < 40; k++) {
            tx_light(0x5c, 0, 0, k < 32 ? k / 4.0f : 4 + ((int)k - 36) * 1.0f / 1048576);
            tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
        }
        tx_idle();
        tx_n = 0;
        char label[64];
        snprintf(label, sizeof label, "local %u: d = k/4 (32), then 4 + (k-36)/2^20: RGB x1 x8 x64", l);
        tx_hex_px(label, 0, 40, 0x00010101);
    }
    poll_pads();
    // The viewer: LIGHT_CONTROL values; a position to the side (the model view puts every vertex at (3, 0, -4)),
    // specular with power 1.
    tx_fixed_setup();
    tx_show(5);
    static const float aside[16] = {0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, -4, 0, 0, 0, 1};
    tx_matrix(0x0480, aside);
    tx_light(0x18, 1, 8, 64);
    static const uint32_t controls[6] = {0x00001, 0x10001, 0x20001, 0x30001, 0x10000, 0x30000};
    for (int eye = 0; eye < 2; eye++) {
        tx_put4f(NV097_SET_EYE_POSITION, eye ? 1 : 0, 0, eye ? 2 : 0, 1);
        for (int light = 1; light <= 2; light++) {
            tx_put1(NV097_SET_LIGHT_ENABLE_MASK, (uint32_t)light);
            tx_light(0x5c, 3, 0, 6);
            tx_clear();
            for (unsigned k = 0; k < 6; k++) tx_normal(tx_cell(k, 0, 0, 0, 1), 0, 0, 1);
            for (unsigned k = 0; k < 6; k++) {
                tx_put1(NV097_SET_LIGHT_CONTROL, controls[k]);
                tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
            }
            tx_idle();
            tx_n = 0;
            char label[64];
            snprintf(label, sizeof label, "eye %d light type %d: control 1, 10001, 20001, 30001, 10000, 30000", eye, light);
            tx_words_px(label, 0, 6);
        }
    }
    tx_put1(NV097_SET_LIGHT_CONTROL, 1);
    tx_put4f(NV097_SET_EYE_POSITION, 0, 0, 0, 1);
    // Alpha: the material's, the vertex's (color material), and the specular's alpha.
    for (uint32_t show = 4; show <= 5; show++) {
        static const uint32_t materials[4] = {0, 1 << 4, 2 << 4, 1 << 2 | 1 << 4 | 1 << 6};
        tx_show(show);
        tx_clear();
        for (unsigned k = 0; k < 4; k++) {
            tx_vertex_t *v = tx_cell(k, 0, 0, 0, 1);
            tx_normal(v, 0, 0, 1);
            for (int c = 0; c < 4; c++) { v[c].d0[3] = 0.25f; v[c].d1[0] = 0.75f; v[c].d1[3] = 0.375f; }
        }
        tx_putf(NV097_SET_MATERIAL_ALPHA, 0.625f);
        for (unsigned k = 0; k < 4; k++) {
            tx_put1(0x0298, materials[k]);
            tx_draw_range(k * 4, 4, NV097_SET_BEGIN_END_OP_QUADS);
        }
        tx_idle();
        tx_n = 0;
        tx_words_px(show == 4 ? "diffuse under color material 0, 10, 20, 54" : "specular under the same", 0, 4);
    }
    tx_put1(0x0298, 0);
    out("lights: written");
    tx_end("tx_lights");
}


// ---------------------------------------------------------------- tx_points: point sizes
static void tx_points(void)
{
    if (!tx_begin("tx_points")) return;
    tx_fixed_setup();
    tx_put1(NV097_SET_LIGHTING_ENABLE, 0);
    tx_show(4);
    // The eye position (0, 0, d); parameters a b c, scale, bias, minimum: how many pixels across, down, in all.
    static const struct { float p[8], d; } cases[] = {
        {{1, 0, 0, 8, 8, 8, 0, 1}, 1},        {{1, 0, 0, 8, 8, 8, 0, 4}, 1},       {{0, 1, 0, 32, 32, 32, 0, 1}, 4},    {{0, 0, 1, 32, 32, 32, 0, 1}, 4},
        {{1, 0, 0, 16, 16, 16, 0.5f, 2}, 1},  {{0.25f, 0, 0, 8, 8, 8, 0, 1}, 1},   {{1, 0, 0, 63, 63, 63, 0, 1}, 1},    {{1, 1, 1, 60, 60, 60, 0, 2}, 2},
        {{1, 0, 0, 16, 8, 4, 0, 1}, 1},       {{1, 0, 0, 100, 100, 100, 0, 1}, 1}, {{4, 0, 0, 16, 16, 16, -0.25f, 1}, 1},
    };
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        float view[16];
        memcpy(view, tx_at_origin, sizeof view);
        view[11] = cases[c].d;
        tx_matrix(0x0480, view);
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_POINT_PARAMS_ENABLE, 1);
        p = tx_pushf(p, 0x0a30, cases[c].p, 8);
        pb_end(p);
        tx_clear();
        tx_corner(200.5, 200.5);
        tx_draw_range(0, 1, 1);
        tx_idle();
        tx_n = 0;
        unsigned across = 0, down = 0, all = 0;
        int left = -1, top = -1;
        for (int at = 120; at < 280; at++) {
            if (tx_px(at, 200)) { if (left < 0) left = at; across++; }
            if (tx_px(200, at)) { if (top < 0) top = at; down++; }
        }
        for (int y = 130; y < 270; y++) for (int x = 130; x < 270; x++) all += tx_px(x, y) != 0;
        data("point case %u: %u across from %d, %u down from %d, %u pixels\r\n", c, across, left, down, top, all);
    }
    tx_put1(NV097_SET_POINT_PARAMS_ENABLE, 0);
    out("point sizes: written");
    tx_end("tx_points");
}

// ---------------------------------------------------------------- pts_size: point sizes a vertex program writes
// A program's oPts against tx_points' fixed-function limit (sizes there stop at 63 pixels across): one point at
// (320.5, 240.5) whose program writes oPts = 4, 32, 63, 64, 100, 300, under SET_POINT_SIZE (043Ch, in eighths of a
// pixel) 8, 1 and 64, the methods Direct3D sends for point sprites.
static void pts_size(void)
{
    if (!tx_begin("pts_size")) return;
    tx_setup();
    tx_stages(0, 0, 0, 0);
    tx_show(4);
    static vprog_t q;
    q.n = 0;
    vs_emit(&q, MAC_MOV, 0, src(MUX_V, 0, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 0, 15, 0, 0);
    vs_emit(&q, MAC_MOV, 0, src(MUX_V, 5, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 6, 15, 0, 0);
    vs_emit(&q, MAC_MOV, 0, src(MUX_V, 3, SWZ_XYZW), NONE, NONE, 0, 0, 0, 0, 1, 3, 15, 0, 1);
    upload_program(q.words, q.n);
    static const unsigned sizes[] = {4, 32, 63, 64, 100, 300};
    static const uint32_t set_sizes[] = {8, 1, 64};
    for (unsigned s = 0; s < sizeof set_sizes / sizeof set_sizes[0]; s++)
        for (unsigned k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
            uint32_t *w = pb_begin();
            w = pb_push1(w, NV097_SET_POINT_PARAMS_ENABLE, 1);
            w = pb_push1(w, 0x043c, set_sizes[s]); // SET_POINT_SIZE
            pb_end(w);
            tx_clear();
            tx_vertex_t *v = tx_corner(320.5, 240.5);
            v->fog[0] = v->fog[1] = v->fog[2] = v->fog[3] = (float)sizes[k];
            tx_draw_range(0, 1, 1); // a point
            tx_idle();
            tx_n = 0;
            unsigned across = 0, down = 0, all = 0;
            int left = -1, top = -1;
            for (int at = 0; at < 480; at++) {
                if (tx_px(80 + at, 240)) { if (left < 0) left = 80 + at; across++; }
                if (tx_px(320, at)) { if (top < 0) top = at; down++; }
            }
            for (int y = 60; y < 420; y++) for (int x = 140; x < 500; x++) all += tx_px(x, y) != 0;
            data("point, SET_POINT_SIZE %u, oPts %u: %u across from %d, %u down from %d, %u pixels\r\n",
                 (unsigned)set_sizes[s], sizes[k], across, left, down, top, all);
        }
    tx_put1(NV097_SET_POINT_PARAMS_ENABLE, 0);
    tx_put1(0x043c, 8);
    out("program point sizes: written");
    tx_end("pts_size");
}

// ---------------------------------------------------------------- tx_palette: past a palette's end, filtered indices
static void tx_palette(void)
{
    if (!tx_begin("tx_palette")) return;
    tx_stages(1, 0, 0, 0);
    uint32_t palette_p, index_p;
    uint32_t *palette = (uint32_t *)tx_alloc(1024, &palette_p);
    uint8_t *index = tx_alloc(256, &index_p);
    for (uint32_t k = 0; k < 256; k++) { palette[k] = k << 24 | k << 16 | (255 - k) << 8 | (k ^ 0x55); index[k] = (uint8_t)k; }
    for (uint32_t length = 0; length < 4; length++) {
        tx_put1(NV097_SET_TEXTURE_PALETTE, palette_p | length << 2);
        tx_bind(0, index_p, tx_format(0x0b, 1, 8, 0), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        tx_picture(256, 1, 0);
        char label[48];
        snprintf(label, sizeof label, "palette length code %u: alpha red of 256", (unsigned)length);
        unsigned n = 0;
        for (int x = 0; x < 256; x++) { tx_bytes[n++] = (uint8_t)(tx_px(x, 0) >> 24); tx_bytes[n++] = (uint8_t)(tx_px(x, 0) >> 16); }
        tx_hex(label, tx_bytes, n);
    }
    // Bilinear: between index 16 and 17, 100 and 101: whether the colors are blended or the indices.
    tx_put1(NV097_SET_TEXTURE_PALETTE, palette_p);
    tx_bind(0, index_p, tx_format(0x0b, 1, 8, 0), 0x00030303, TX_ON, 0, TX_SMOOTH, 0);
    tx_clear();
    for (unsigned k = 0; k < 34; k++) tx_cell(k, ((k < 17 ? 16.5 : 100.5) + (k % 17) / 16.0) / 256, 0.5, 0, 1);
    tx_draw();
    tx_words_px("bilinear 16.5 and 100.5 + k/16: ARGB of 34", 0, 34);
    out("palettes: written");
    tx_end("tx_palette");
}


static void tx_fixed_tests(void)
{
    tx_spec();
    tx_fog();
    tx_twoside();
    tx_vsinit();
    tx_current();
}
static void tx_more_tests(void)
{
    tx_yuv();
    tx_formats();
    tx_wrap();
    tx_key();
    tx_volume();
    tx_coords();
    tx_cube();
    tx_dot();
    tx_lights();
    tx_points();
    tx_palette();
}

static void tx_tests_first(void)
{
    tx_v = raster_alloc(TX_VERTS * sizeof(tx_vertex_t), &tx_v_p);
    tx_pool = raster_alloc(TX_POOL, &tx_pool_p);
    if (!cell_vertices) cell_vertices = raster_alloc(CELLS_MAX * 4 * sizeof(cell_vertex_t), &cell_vertices_p);
    if (!tx_v || !tx_pool || !cell_vertices) { out("textures: no memory"); return; }
    group();
    out("-- Textures and the fixed pipeline: see the data file --");
    gpu_mask(); // the GPU's errors are taken here, not by pbkit's handler (which halts the machine)
    tx_lod_b();
    tx_aniso();
    tx_dxt();
    tx_kernel();
    tx_shadow();
    tx_bump();
    tx_none();
    tx_fixed_tests();
    tx_more_tests();
    gpu_unmask();
    data("textures: %u bytes of memory used\r\n", (unsigned)tx_pool_used);
}


// ---------------------------------------------------------------- tx_spec2, tx_dxt_dither, tx_bump_entries, tx_wrap_v
// tx_spec2: the specular curve with a local viewer, where the highlight follows N.H. Every vertex at (0, 0, -4) with
// the eye at the origin and light 0 infinite along +z: H = (0, 0, 1), N = (0, 0, n), N.H = n (no normalization), n in
// 129 steps. The 18 curves of tx_curves and six that change one set of three alone. Then the infinite viewer with the
// half vector (1028h) at (0, 0, 1) and (0, 0, -1), normals +n and -n, curves 0 and 10.
static const float t21_curves[6][6] = {
    {0, 0, 1, 0, 0, 0.5f}, {0, 0, 1, 0, 0, 2}, {0, 0, 1, -0.5f, 0, 0.5f}, {0, 0, 1, -0.9f, -3, 3.1f},
    {-0.5f, 0, 0.5f, 0, 0, 1}, {-0.9f, -3, 3.1f, 0, 0, 1},
};
static void t21_spec_sweep(const char *what, int curve, const float *k, float sign)
{
    static float nh[129];
    for (int n = 0; n < 129; n++) nh[n] = n < 65 ? n / 64.0f : 1 - (128 - n) / 512.0f;
    uint32_t *p = pb_begin();
    p = tx_pushf(p, 0x09e0, k, 6);
    pb_end(p);
    tx_clear();
    for (unsigned n = 0; n < 129; n++) tx_normal(tx_cell(n, 0, 0, 0, 1), 0, 0, sign * nh[n]);
    tx_draw();
    char label[64];
    snprintf(label, sizeof label, "%s curve %d: RGB (x1 x8 x64) of 129", what, curve);
    tx_hex_px(label, 0, 129, 0x00010101);
}
static void tx_spec2(void)
{
    if (!tx_begin("tx_spec2")) return;
    tx_fixed_setup();
    tx_show(5);
    tx_light(0x18, 1, 8, 64);
    static const float ahead[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -4, 0, 0, 0, 1};
    tx_matrix(0x0480, ahead);
    tx_put1(NV097_SET_LIGHT_CONTROL, 0x10001); // local viewer, separate specular
    for (int c = 0; c < 18; c++) t21_spec_sweep("local viewer", c, tx_curves[c], 1);
    poll_pads();
    for (int c = 0; c < 6; c++) t21_spec_sweep("local viewer extra", c, t21_curves[c], 1);
    poll_pads();
    tx_matrix(0x0480, tx_unit);
    tx_put1(NV097_SET_LIGHT_CONTROL, 1);
    for (int h = 0; h < 2; h++) {
        tx_light(0x28, 0, 0, h ? -1.0f : 1.0f);
        for (int s = 0; s < 2; s++)
            for (int c = 0; c < 2; c++) {
                char what[48];
                snprintf(what, sizeof what, "infinite H %s N %s", h ? "-z" : "+z", s ? "-n" : "+n");
                t21_spec_sweep(what, c ? 10 : 0, tx_curves[c ? 10 : 0], s ? -1.0f : 1.0f);
            }
    }
    tx_light(0x28, 0, 0, 1);
    out("specular, local viewer: written");
    tx_end("tx_spec2");
}

// tx_dxt_dither: DXT1's decoded colors at all 16 texel positions, and whether a dither follows the texel or the
// screen. Blocks k = 0-127 of tx_dxt's colors (set 0: four colors; set 1: three), every index the same: index 2 and
// index 3 (four colors), index 2 (three colors); per block its 16 texels RGB, row by row. Then index 2 (four colors)
// drawn one pixel right and two down, and magnified 2x (nearest): texels whose value moved, and whose 2x2 pixels
// differ.
static void t21_dxt_texture(uint32_t offset_bytes, uint8_t *at, int set, uint32_t indices)
{
    (void)offset_bytes;
    for (uint32_t k = 0; k < 1024; k++, at += 8) {
        uint32_t c0, c1;
        tx_dxt_colors(set, k, &c0, &c1);
        uint32_t *w = (uint32_t *)at;
        w[0] = c1 << 16 | c0;
        w[1] = indices;
    }
}
static void t21_dxt_at(uint32_t offset, double x0, double y0, double size)
{
    tx_clear();
    tx_bind(0, offset, tx_format(0x0c, 1, 7, 7), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, down = k >= 2;
        tx_tex(tx_corner(x0 + right * size, y0 + down * size), 0, right, down, 0, 1);
    }
    tx_draw();
}
static uint32_t t21_base[128 * 16];
static void tx_dxt_dither(void)
{
    if (!tx_begin("tx_dxt_dither")) return;
    tx_stages(1, 0, 0, 0);
    static const struct { const char *name; int set; uint32_t indices; } runs[] = {
        {"DXT1 four colors, index 2", 0, 0xaaaaaaaau}, {"DXT1 four colors, index 3", 0, 0xffffffffu},
        {"DXT1 three colors, index 2", 1, 0xaaaaaaaau},
    };
    for (int r = 0; r < 3; r++) {
        uint32_t offset;
        uint8_t *at = tx_alloc(1024 * 8, &offset);
        t21_dxt_texture(offset, at, runs[r].set, runs[r].indices);
        t21_dxt_at(offset, 0, 0, 128);
        unsigned n = 0;
        for (int k = 0; k < 128; k++)
            for (int texel = 0; texel < 16; texel++) {
                const uint32_t c = tx_px(k % 32 * 4 + texel % 4, k / 32 * 4 + texel / 4);
                if (r == 0) t21_base[k * 16 + texel] = c;
                for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(c >> (b * 8));
            }
        char label[80];
        snprintf(label, sizeof label, "%s: blocks 0-127, 16 texels RGB", runs[r].name);
        tx_hex(label, tx_bytes, n);
        if (r) continue;
        // The same texture one pixel right and two down, then 2x.
        t21_dxt_at(offset, 1, 2, 128);
        int moved = 0;
        for (int k = 0; k < 128; k++)
            for (int texel = 0; texel < 16; texel++)
                moved += (tx_px(1 + k % 32 * 4 + texel % 4, 2 + k / 32 * 4 + texel / 4) & 0xffffff) !=
                         (t21_base[k * 16 + texel] & 0xffffff);
        data("%s, drawn at (1, 2): %d of 2048 texels changed\r\n", runs[r].name, moved);
        t21_dxt_at(offset, 0, 0, 256);
        int changed = 0, split = 0;
        for (int k = 0; k < 128; k++)
            for (int texel = 0; texel < 16; texel++) {
                const int x = (k % 32 * 4 + texel % 4) * 2, y = (k / 32 * 4 + texel / 4) * 2;
                const uint32_t c = tx_px(x, y) & 0xffffff;
                changed += c != (t21_base[k * 16 + texel] & 0xffffff);
                split += (tx_px(x + 1, y) & 0xffffff) != c || (tx_px(x, y + 1) & 0xffffff) != c || (tx_px(x + 1, y + 1) & 0xffffff) != c;
            }
        data("%s, magnified 2x: %d of 2048 texels changed, %d with their 2x2 pixels not alike\r\n", runs[r].name, changed, split);
        n = 0;
        for (int texel = 0; texel < 64; texel++) // block 0-3's top rows at 2x: 2x2 pixels each
            for (int q = 0; q < 4; q++) {
                const uint32_t c = tx_px(texel * 2 + (q & 1), q >> 1);
                for (int b = 2; b >= 0; b--) tx_bytes[n++] = (uint8_t)(c >> (b * 8));
            }
        snprintf(label, sizeof label, "%s, magnified 2x: row 0 texels 0-63, 2x2 pixels RGB", runs[r].name);
        tx_hex(label, tx_bytes, n);
        poll_pads();
    }
    out("DXT1 dither: written");
    tx_end("tx_dxt_dither");
}

// tx_bump_entries: which bump-matrix entry takes du and which dv. A du-only and a dv-only texture (byte n), each
// entry alone at 0.25, then each pair of one row; stage 1 the identity picture (red its column, green its row).
static void tx_bump_entries(void)
{
    if (!tx_begin("tx_bump_entries")) return;
    tx_identity();
    tx_show(9);
    tx_stages(1, 6, 0, 0);
    tx_bind(1, tx_identity_p, tx_format(0x06, 1, 8, 8), 0x00010101, TX_ON, 0, TX_NEAREST, 0);
    const double u = 0.5 / 256;
    for (int which = 1; which <= 2; which++) {
        tx_bump_bind(TX_BUMP_G8B8, tx_bump_texture(TX_BUMP_G8B8, which), 0);
        for (int k = 0; k < 4; k++) {
            tx_bump_matrix(1, k == 0 ? 0.25f : 0, k == 1 ? 0.25f : 0, k == 2 ? 0.25f : 0, k == 3 ? 0.25f : 0, 1, 0);
            char label[48];
            snprintf(label, sizeof label, "%s only, entry %d .25, n 0-127: red green", which == 1 ? "du" : "dv", k);
            tx_bump_run(label, 128, u, u, 1, 0x00010100);
        }
        tx_bump_matrix(1, 0.25f, 0.5f, 0, 0, 1, 0);
        tx_bump_run(which == 1 ? "du only, entries 0 .25 1 .5: red green" : "dv only, entries 0 .25 1 .5: red green", 128, u, u, 1, 0x00010100);
        tx_bump_matrix(1, 0, 0, 0.25f, 0.5f, 1, 0);
        tx_bump_run(which == 1 ? "du only, entries 2 .25 3 .5: red green" : "dv only, entries 2 .25 3 .5: red green", 128, u, u, 1, 0x00010100);
        poll_pads();
    }
    tx_bump_matrix(1, 0, 0, 0, 0, 0, 0);
    out("bump matrix entries: written");
    tx_end("tx_bump_entries");
}

// tx_wrap_v: tx_wrap's swizzled runs down the texture (v) instead of across: modes 1-5, nearest and bilinear, v =
// -12 + k/4 texels at u = 4.5; and the edges in fine steps, v = -1 + k/64 and 7 + k/64, modes 3-5 bilinear. Alpha,
// green.
static void t21_wrap_run(const char *label, double from, double step, unsigned count)
{
    tx_clear();
    for (unsigned k = 0; k < count; k++) tx_cell(k, 4.5 / 8, (from + k * step) / 8, 0, 1);
    tx_draw();
    tx_hex_px(label, 0, count, 0x01000100);
}
static void tx_wrap_v(void)
{
    if (!tx_begin("tx_wrap_v")) return;
    tx_stages(1, 0, 0, 0);
    uint32_t swizzled_p;
    uint32_t *swizzled = (uint32_t *)tx_alloc(8 * 8 * 4, &swizzled_p);
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++) swizzled[tx_swizzle(x, y, 0, 3, 3, 0)] = 0xff000000u | (16 + x * 32) << 16 | (16 + y * 32) << 8;
    tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0x40ff8020);
    for (uint32_t mode = 1; mode <= 5; mode++)
        for (int smooth = 0; smooth < 2; smooth++) {
            char label[64];
            tx_bind(0, swizzled_p, tx_format(0x06, 1, 3, 3), mode * 0x010101, TX_ON, 0, smooth ? TX_SMOOTH : TX_NEAREST, 0);
            snprintf(label, sizeof label, "swizzled mode %u %s v = -12 + k/4: alpha green", (unsigned)mode, smooth ? "bilinear" : "nearest");
            t21_wrap_run(label, -12, 0.25, 130);
        }
    poll_pads();
    for (uint32_t mode = 3; mode <= 5; mode++) {
        char label[64];
        tx_bind(0, swizzled_p, tx_format(0x06, 1, 3, 3), mode * 0x010101, TX_ON, 0, TX_SMOOTH, 0);
        snprintf(label, sizeof label, "mode %u fine v = -1 + k/64", (unsigned)mode);
        t21_wrap_run(label, -1, 1.0 / 64, 129);
        snprintf(label, sizeof label, "mode %u fine v = 7 + k/64", (unsigned)mode);
        t21_wrap_run(label, 7, 1.0 / 64, 129);
    }
    tx_put1(NV097_SET_TEXTURE_BORDER_COLOR, 0);
    out("wrapping down: written");
    tx_end("tx_wrap_v");
}
static void tx_v21_tests(void) // after tx_tests_first, which allocates this file's memory
{
    if (!tx_v || !tx_pool || !cell_vertices) return;
    gpu_mask();
    tx_spec2();
    tx_dxt_dither();
    tx_bump_entries();
    tx_wrap_v();
    gpu_unmask();
}


// ---------------------------------------------------------------- tx_edge, tx_edge_sw: texel edges under the nearest filter
// Which texel the nearest filter picks where a pixel's coordinate lands exactly on the edge between two texels. A
// float interpolation that lands a hair either side of the edge picks different texels for neighboring pixels.
// tx_edge: a 256x1 linear A8R8G8B8 texture, texel i's red = i (green 255 - i, blue 40h), nearest, clamped; quads 4
// pixels tall, the row read is the second:
//   centers   u = x + 1/2 at pixel x's center (no edge: texel x)
//   edges     u = x at pixel x's center (every pixel on an edge)
//   2/5       u = 2/5 (x + 1/2): every fifth pixel on an edge (x = 2, 7, 12, ...)
//   edges v   the same as edges, on a 1x256 texture read down a column
// tx_edge_sw: the same reads on swizzled textures (normalized coordinates, the sampler's other path), A8R8G8B8 06h,
// nearest, clamped; "sw centers / edges / 2/5" a 256x1 texture, "sw edges v" a 1x256 one, and "sw 2d edges" a
// 16x16 texture (texel (x, y)'s red = 16x, green = 16y) where every pixel is on an edge in u and in v.
static void tx_edge(void)
{
    if (!tx_begin("tx_edge")) return;
    uint32_t across_p, down_p;
    uint32_t *across = (uint32_t *)tx_alloc(256 * 4, &across_p), *down = (uint32_t *)tx_alloc(256 * 64, &down_p);
    for (uint32_t i = 0; i < 256; i++) {
        across[i] = 0xff000040u | i << 16 | (255 - i) << 8;
        down[i * 16] = across[i]; // pitch 64 bytes
    }
    __asm__ __volatile__("sfence");
    tx_stages(1, 0, 0, 0);
    tx_bind(0, across_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 1024, TX_NEAREST, 256 << 16 | 1);
    static const struct { const char *name; double x1, u0, u1; } cases[] = {
        {"centers", 256, 0, 256}, {"edges", 256, -0.5, 255.5}, {"2/5", 640, 0, 256},
    };
    for (int c = 0; c < 3; c++) {
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, below = k >= 2;
            tx_tex(tx_corner(right ? cases[c].x1 : 0, below * 4 + 8 * c), 0, right ? cases[c].u1 : cases[c].u0, 0.5, 0, 1);
        }
    }
    tx_draw();
    for (int c = 0; c < 3; c++) {
        const int width = (int)cases[c].x1, y = 8 * c + 1;
        unsigned n = 0, exact = 0, below = 0, other = 0;
        for (int x = 0; x < width; x++) {
            const uint32_t texel = tx_px(x, y) >> 16 & 0xff;
            const double u = cases[c].u0 + (cases[c].u1 - cases[c].u0) * (x + 0.5) / cases[c].x1;
            const int want = u < 0 ? 0 : (int)u;
            if ((int)texel == want) exact++; else if ((int)texel == want - 1) below++; else other++;
            tx_bytes[n++] = (uint8_t)texel;
        }
        char label[48];
        snprintf(label, sizeof label, "%s: texel red by x", cases[c].name);
        tx_hex(label, tx_bytes, n);
        out("edge %-8s floor(u) %u, one below %u, other %u", cases[c].name, exact, below, other);
    }
    tx_clear();
    // Down a column: 1x256, the same edges in v.
    tx_bind(0, down_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 64, TX_NEAREST, 1 << 16 | 256);
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, below = k >= 2;
        tx_tex(tx_corner(right * 4, below ? 256 : 0), 0, 0.5, below ? 255.5 : -0.5, 0, 1);
    }
    tx_draw();
    unsigned n = 0, exact = 0, below = 0, other = 0;
    for (int y = 0; y < 256; y++) {
        const uint32_t texel = tx_px(1, y) >> 16 & 0xff;
        if ((int)texel == y) exact++; else if ((int)texel == y - 1) below++; else other++;
        tx_bytes[n++] = (uint8_t)texel;
    }
    tx_hex("edges v: texel red by y", tx_bytes, n);
    out("edge %-8s floor(v) %u, one below %u, other %u", "edges v", exact, below, other);
    tx_clear();
    tx_end("tx_edge");
}
static void tx_edge_sw(void)
{
    if (!tx_begin("tx_edge_sw")) return;
    uint32_t row_p, col_p, sq_p;
    uint32_t *row = (uint32_t *)tx_alloc(256 * 4, &row_p), *col = (uint32_t *)tx_alloc(256 * 4, &col_p),
             *sq = (uint32_t *)tx_alloc(16 * 16 * 4, &sq_p);
    for (uint32_t i = 0; i < 256; i++) row[i] = col[i] = 0xff000040u | i << 16 | (255 - i) << 8;
    for (uint32_t y = 0; y < 16; y++)
        for (uint32_t x = 0; x < 16; x++) {
            uint32_t at = 0;
            for (int b = 0; b < 4; b++) at |= ((x >> b) & 1u) << (2 * b) | ((y >> b) & 1u) << (2 * b + 1);
            sq[at] = 0xff000000u | x << 20 | y << 12; // red = 16x, green = 16y
        }
    __asm__ __volatile__("sfence");
    tx_stages(1, 0, 0, 0);
    // A row: 256x1, coordinates normalized (u / 256).
    tx_bind(0, row_p, tx_format(0x06, 1, 8, 0), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    static const struct { const char *name; double x1, u0, u1; } cases[] = {
        {"centers", 256, 0, 256}, {"edges", 256, -0.5, 255.5}, {"2/5", 640, 0, 256},
    };
    for (int c = 0; c < 3; c++)
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, below = k >= 2;
            tx_tex(tx_corner(right ? cases[c].x1 : 0, below * 4 + 8 * c), 0,
                   (right ? cases[c].u1 : cases[c].u0) / 256.0, 0.5, 0, 1);
        }
    tx_draw();
    for (int c = 0; c < 3; c++) {
        const int width = (int)cases[c].x1, y = 8 * c + 1;
        unsigned n = 0, exact = 0, below = 0, other = 0;
        for (int x = 0; x < width; x++) {
            const uint32_t texel = tx_px(x, y) >> 16 & 0xff;
            const double u = cases[c].u0 + (cases[c].u1 - cases[c].u0) * (x + 0.5) / cases[c].x1;
            const int want = u < 0 ? 0 : (int)u;
            if ((int)texel == want) exact++; else if ((int)texel == want - 1) below++; else other++;
            tx_bytes[n++] = (uint8_t)texel;
        }
        char label[48];
        snprintf(label, sizeof label, "sw %s: texel red by x", cases[c].name);
        tx_hex(label, tx_bytes, n);
        out("edge sw %-8s floor(u) %u, one below %u, other %u", cases[c].name, exact, below, other);
    }
    tx_clear();
    // A column: 1x256.
    tx_bind(0, col_p, tx_format(0x06, 1, 0, 8), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, below = k >= 2;
        tx_tex(tx_corner(right * 4, below ? 256 : 0), 0, 0.5, (below ? 255.5 : -0.5) / 256.0, 0, 1);
    }
    tx_draw();
    {
        unsigned n = 0, exact = 0, below = 0, other = 0;
        for (int y = 0; y < 256; y++) {
            const uint32_t texel = tx_px(1, y) >> 16 & 0xff;
            if ((int)texel == y) exact++; else if ((int)texel == y - 1) below++; else other++;
            tx_bytes[n++] = (uint8_t)texel;
        }
        tx_hex("sw edges v: texel red by y", tx_bytes, n);
        out("edge sw %-8s floor(v) %u, one below %u, other %u", "edges v", exact, below, other);
    }
    tx_clear();
    // 16x16: pixel (x, y) at texel coordinate (x, y) exactly, x and y 0..15 (a 16x16 quad at (32, 32)).
    tx_bind(0, sq_p, tx_format(0x06, 1, 4, 4), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, below = k >= 2;
        tx_tex(tx_corner(32 + right * 16, 32 + below * 16), 0, (right ? 15.5 : -0.5) / 16.0, (below ? 15.5 : -0.5) / 16.0, 0, 1);
    }
    tx_draw();
    {
        unsigned n = 0, exact = 0, off_u = 0, off_v = 0, other = 0;
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                const uint32_t c = tx_px(32 + x, 32 + y);
                const int tu = (int)((c >> 16 & 0xff) / 16), tv = (int)((c >> 8 & 0xff) / 16);
                if (tu == x && tv == y) exact++; else if (tu != x && tv == y) off_u++; else if (tu == x) off_v++; else other++;
                tx_bytes[n++] = (uint8_t)(tu << 4 | tv);
            }
        tx_hex("sw 2d edges: texel u<<4|v by pixel", tx_bytes, n);
        out("edge sw 2d       floor both %u, u off %u, v off %u, both off %u", exact, off_u, off_v, other);
    }
    tx_clear();
    tx_end("tx_edge_sw");
}

// ---------------------------------------------------------------- tx_under: just under and just over a texel edge
// Which texel the nearest filter picks for a coordinate a little under or over the edge between two texels (tx_edge
// puts every pixel exactly on one). Each row: 256 pixels, pixel x's coordinate k + d/256 texel, k its edge (x, or
// 255 - x where the coordinate runs the other way), d one of
//     0, and -+ each of 1/64 1/32 1/16 0.13 0.25 0.4 0.5 0.6 0.9 1 1.5 2 3 4
// in 1/256-texel steps (1/64 of a step is 1/16384 texel; the whole steps and more tell a 1/256 grid from a coarser
// one). The lines give d in ten-thousandths of a step, r or f for a rising or falling coordinate. Texel i's red is i.
// Counted over the pixels whose k is 1..254: how many pick k, k - 1, k + 1, anything else ("o"); a row without one
// answer for every pixel adds its texels by pixel.
//   lin u / lin v   a 256x1 / 1x256 linear (rectangle) A8R8G8B8 texture, coordinates in texels
//   sw u / sw v     the same swizzled (normalized coordinates, the sampler's other path)
//   each with the coordinate rising and falling along the row
//   n512 u / v      a 512x1 / 1x512 swizzled texture, coordinate k/512 - 1e-6 (normalized), rising and falling;
//                   texel i's red is i & 255, green 255 from 256 up (the column reads 480 of its 512)
#define UNDER_N 29
static const double under_d[UNDER_N] = {-4, -3, -2, -1.5, -1, -0.9, -0.6, -0.5, -0.4, -0.25, -0.13, -1.0 / 16, -1.0 / 32,
                                        -1.0 / 64, 0, 1.0 / 64, 1.0 / 32, 1.0 / 16, 0.13, 0.25, 0.4, 0.5, 0.6, 0.9,
                                        1, 1.5, 2, 3, 4};

// One draw: 29 strips, 4 pixels thick, 8 apart; along a strip the coordinate goes edge + d/256 at each pixel.
// across: strips are rows (the coordinate is u); else columns (v). scale: 1 for texel coordinates, 1/256 normalized.
static void under_run(const char *name, int across, int falling, double scale)
{
    for (int o = 0; o < UNDER_N; o++) {
        const double d = under_d[o] / 256.0;
        const double first = (falling ? 255.5 : -0.5) + d, last = (falling ? -0.5 : 255.5) + d;
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, below = k >= 2;
            const int tail = across ? right : below; // the strip's other end
            const double along = (tail ? last : first) * scale;
            if (across) tx_tex(tx_corner(right ? 256 : 0, o * 8 + below * 4), 0, along, 0.5, 0, 1);
            else tx_tex(tx_corner(o * 8 + right * 4, below ? 256 : 0), 0, 0.5, along, 0, 1);
        }
    }
    tx_draw();
    for (int o = 0; o < UNDER_N; o++) {
        unsigned n = 0, at = 0, under = 0, over = 0, other = 0;
        for (int i = 0; i < 256; i++) {
            const uint32_t texel = (across ? tx_px(i, o * 8 + 1) : tx_px(o * 8 + 1, i)) >> 16 & 0xff;
            const int k = falling ? 255 - i : i;
            tx_bytes[n++] = (uint8_t)texel;
            if (k < 1 || k > 254) continue;
            if ((int)texel == k) at++; else if ((int)texel == k - 1) under++; else if ((int)texel == k + 1) over++; else other++;
        }
        // d in ten-thousandths of a step (no %f here): -9000 is 0.9 of a step under the edge.
        const int d10k = (int)(under_d[o] * 10000.0 + (under_d[o] < 0 ? -0.5 : 0.5));
        out("under %-5s %c d%+06d: k %u, k-1 %u, k+1 %u, o %u", name, falling ? 'f' : 'r', d10k, at, under, over,
            other);
        if ((at && under) || over || other) { // not one answer for the whole row: every pixel
            char label[64];
            snprintf(label, sizeof label, "under %s %c d%+06d: texel red by pixel", name, falling ? 'f' : 'r', d10k);
            tx_hex(label, tx_bytes, n);
        }
    }
    tx_clear();
}

// 512 texels, coordinate k/512 - 1e-6 (normalized) at pixel k (rising) or 511 - k (falling): 0.13 of a 1/256 step under each edge.
static void under_nudge(const char *name, int across, int falling)
{
    const double nudge = -1e-6;
    const double first = (falling ? 511.5 : -0.5) / 512.0 + nudge, last = (falling ? -0.5 : 511.5) / 512.0 + nudge;
    // Across: one row 512 wide. Down: one column, 480 of the 512 (the surface's height), from the first texel.
    const int length = across ? 512 : 480;
    const double end = first + (last - first) * length / 512.0;
    for (int k = 0; k < 4; k++) {
        const int right = k == 1 || k == 2, below = k >= 2;
        const int tail = across ? right : below;
        if (across) tx_tex(tx_corner(right ? length : 0, below * 4), 0, tail ? end : first, 0.5, 0, 1);
        else tx_tex(tx_corner(right * 4, below ? length : 0), 0, 0.5, tail ? end : first, 0, 1);
    }
    tx_draw();
    unsigned n = 0, at = 0, under = 0, over = 0, other = 0;
    for (int i = 0; i < length; i++) {
        const uint32_t c = across ? tx_px(i, 1) : tx_px(1, i);
        const int texel = (int)(c >> 16 & 0xff) | ((c >> 8 & 0xff) >= 128 ? 256 : 0);
        const int k = falling ? 511 - i : i;
        tx_bytes[n++] = (uint8_t)texel;
        if (k < 1 || k > 510) continue;
        if (texel == k) at++; else if (texel == k - 1) under++; else if (texel == k + 1) over++; else other++;
    }
    out("under %-7s %c: k %u, k-1 %u, k+1 %u, o %u", name, falling ? 'f' : 'r', at, under, over, other);
    if ((at && under) || over || other) {
        char label[64];
        snprintf(label, sizeof label, "under %s %s: texel low byte by pixel", name, falling ? "falling" : "rising");
        tx_hex(label, tx_bytes, n);
    }
    tx_clear();
}

static void tx_under(void)
{
    if (!tx_begin("tx_under")) return;
    uint32_t row_p, col_p, sw_row_p, sw_col_p, k_row_p, k_col_p;
    uint32_t *row = (uint32_t *)tx_alloc(256 * 4, &row_p), *col = (uint32_t *)tx_alloc(256 * 64, &col_p);
    uint32_t *sw_row = (uint32_t *)tx_alloc(256 * 4, &sw_row_p), *sw_col = (uint32_t *)tx_alloc(256 * 4, &sw_col_p);
    uint32_t *k_row = (uint32_t *)tx_alloc(512 * 4, &k_row_p), *k_col = (uint32_t *)tx_alloc(512 * 4, &k_col_p);
    for (uint32_t i = 0; i < 256; i++) {
        row[i] = sw_row[i] = sw_col[i] = 0xff000040u | i << 16 | (255 - i) << 8;
        col[i * 16] = row[i]; // pitch 64 bytes
    }
    for (uint32_t i = 0; i < 512; i++) k_row[i] = k_col[i] = 0xff000040u | (i & 0xff) << 16 | (i >= 256 ? 0xff00u : 0);
    __asm__ __volatile__("sfence");
    tx_stages(1, 0, 0, 0);
    // Linear (rectangle) textures: coordinates in texels.
    tx_bind(0, row_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 1024, TX_NEAREST, 256 << 16 | 1);
    under_run("lin u", 1, 0, 1.0);
    under_run("lin u", 1, 1, 1.0);
    tx_bind(0, col_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 64, TX_NEAREST, 1 << 16 | 256);
    under_run("lin v", 0, 0, 1.0);
    under_run("lin v", 0, 1, 1.0);
    // Swizzled textures: normalized coordinates.
    tx_bind(0, sw_row_p, tx_format(0x06, 1, 8, 0), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    under_run("sw u", 1, 0, 1.0 / 256.0);
    under_run("sw u", 1, 1, 1.0 / 256.0);
    tx_bind(0, sw_col_p, tx_format(0x06, 1, 0, 8), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    under_run("sw v", 0, 0, 1.0 / 256.0);
    under_run("sw v", 0, 1, 1.0 / 256.0);
    // 512 texels, minus 1e-6 normalized.
    tx_bind(0, k_row_p, tx_format(0x06, 1, 9, 0), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    under_nudge("n512 u", 1, 0);
    under_nudge("n512 u", 1, 1);
    tx_bind(0, k_col_p, tx_format(0x06, 1, 0, 9), 0x00030303, TX_ON, 0, TX_NEAREST, 0);
    under_nudge("n512 v", 0, 0);
    under_nudge("n512 v", 0, 1);
    tx_end("tx_under");
}

// ---------------------------------------------------------------- tx_place: a corner's fraction under 1/16 pixel
// Coverage drops what a corner has under 1/16 pixel (r15_depths). Do the texture coordinates across the shape start
// from the corner as given, or as cut to 1/16? Each row: a quad 16 pixels long and 4 thick (rows 8 apart) whose first
// corner is at 64 + f, f in 64ths of a pixel (0 1 2 3 4 31 32 33 34 35 36 48), its coordinate rising g texels a pixel
// (1, 2, 8) from 20.25 at that corner. The texture is 256x1 (1x256 for v) linear A8R8G8B8, texels alternating 0 and
// FFh, bilinear: a pixel's red is the coordinate's fraction in 255ths of a texel, or one minus it.
// "place x|y gG fFF: R R R R R R R R": the red of pixels 66 to 73 along the row, in hex; x along a row (u), y down a
// column (v). The screen line per direction counts the 288 pixels within 2 of what the corner cut to 1/16 gives, and
// within 2 of what the corner as given gives (the two agree where f is a whole 16th).
#define PLACE_N 12
static const int place_64ths[PLACE_N] = {0, 1, 2, 3, 4, 31, 32, 33, 34, 35, 36, 48};
static const int place_g[3] = {1, 2, 8};
// The red a pixel center at `along` reads with the first corner at `corner`: bilinear between alternating 0 and 255.
static int place_expect(double along, double corner, double g)
{
    const double t = 20.25 + g * (along - corner) - 0.5, w = t - floor(t);
    return (int)floor(t) & 1 ? (int)(255 * (1 - w) + 0.5) : (int)(255 * w + 0.5);
}
static void place_run(int across)
{
    tx_clear();
    for (int n = 0; n < PLACE_N * 3; n++) {
        const double f = place_64ths[n % PLACE_N] / 64.0, g = place_g[n / PLACE_N], side = 8 + n * 8;
        for (int k = 0; k < 4; k++) {
            const int right = k == 1 || k == 2, below = k >= 2, tail = across ? right : below;
            const double along = 64 + f + tail * 16, u = 20.25 + g * 16 * tail;
            if (across) tx_tex(tx_corner(along, side + below * 4), 0, u, 0.5, 0, 1);
            else tx_tex(tx_corner(side + right * 4, along), 0, 0.5, u, 0, 1);
        }
    }
    tx_draw();
    unsigned cut = 0, given = 0;
    for (int n = 0; n < PLACE_N * 3; n++) {
        const double f = place_64ths[n % PLACE_N] / 64.0, g = place_g[n / PLACE_N];
        char line[40];
        for (int i = 0; i < 8; i++) {
            const uint32_t c = across ? tx_px(66 + i, 9 + n * 8) : tx_px(9 + n * 8, 66 + i);
            const int red = (int)(c >> 16 & 0xff), center = 66 + i;
            snprintf(line + i * 3, 4, "%02x ", (unsigned)red);
            cut += abs(red - place_expect(center + 0.5, 64 + floor(f * 16) / 16, g)) <= 2;
            given += abs(red - place_expect(center + 0.5, 64 + f, g)) <= 2;
        }
        line[23] = 0; // no space after the last
        data("place %c g%d f%02d: %s\r\n", across ? 'x' : 'y', place_g[n / PLACE_N], place_64ths[n % PLACE_N], line);
    }
    out("place %c: as the corner cut to 1/16 %u, as given %u of 288", across ? 'x' : 'y', cut, given);
}
static void tx_place(void)
{
    if (!tx_begin("tx_place")) return;
    uint32_t row_p, col_p;
    uint32_t *row = (uint32_t *)tx_alloc(256 * 4, &row_p), *col = (uint32_t *)tx_alloc(256 * 64, &col_p);
    for (uint32_t i = 0; i < 256; i++) row[i] = col[i * 16] = i & 1 ? 0xffffffffu : 0xff000000u; // pitch 64 bytes
    __asm__ __volatile__("sfence");
    tx_stages(1, 0, 0, 0);
    tx_bind(0, row_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 1024, TX_SMOOTH, 256 << 16 | 1);
    place_run(1);
    tx_bind(0, col_p, tx_format(0x12, 1, 0, 0), 0x00030303, TX_ON, 64, TX_SMOOTH, 1 << 16 | 256);
    place_run(0);
    tx_clear();
    tx_end("tx_place");
}

// After every other graphics section (main.c), so the sections above keep the state they were measured in.
static void tx_late_tests(void)
{
    if (!tx_v || !tx_pool || !cell_vertices) return;
    gpu_mask();
    tx_csc();
    tx_lodbias();
    tx_edge();
    tx_edge_sw();
    tx_under();
    pts_size();
    tx_place();
    gpu_unmask();
}

static void tx_tests(void)
{
    tx_tests_first();
    tx_v21_tests();
}
