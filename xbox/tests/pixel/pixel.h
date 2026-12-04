// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// Pixels: the combiners' arithmetic, the alpha test, blending, the 16-bit targets, the multisample control, reports,
// textures read from their own target, clears, depth and stencil writes, flat shading, points, lines, logic ops,
// stipple, smoothing, polygon modes and window clips. Each section draws small pictures whose inputs are exact
// (texels read 1:1, constants, one color a cell), reads them back and writes the raw numbers.
// Each section's lines are in probe-data.txt between "#### NAME" and "#### end NAME".
//
// Common lines. "ms M bytes B" ends every section but bl_x8 (its time, its data). "gpu error ..." (gpu.h) means the GPU refused
// a method (address bits 12:0 = the method) and the picture after it may be the one before; "errors N" then counts
// them before "ms". "| text" lines are the screen lines. Formats:
//   "LABEL n" then n hex bytes, a byte 4 or more times in a row as VV(count) (px_bytes); bits (px_bits): "LABEL n"
//   then hex digits, the first value in the top bit of the first digit; words (data_words): "LABEL n" then 8-digit
//   hex words, 8 a line.
//   Grids: 256x256 cells, cell (x, y) is pixel (x, y), taken in the order y * 256 + x. "grid NAME crc C k K best R
//   differ D", then 34 counts (each rule's mismatches over every 5th row and column, 2704 cells), then the cells that
//   differ from rule R, three a character: 'A'-'Z','a' = 9 (d0+1) + 3 (d1+1) + (d2+1) for differences -1..1 ('N' one
//   triple without any), 'b'-'z' 2 to 26 such triples, '!' and six hex digits = three cells as they are; "cut at cell
//   N" where a dump stops. D = 0: the grid is rule R exactly. "grid NAME crc C k K same as OTHER": the bytes of an
//   earlier grid. A rule (px_rule) takes a cell as up to two products s*f or s*(255-f) of 8-bit numbers, summed or
//   subtracted, plus an addend, then the output scale and bias: 0/1 exact, rounded/cut; 2/3 each product /255
//   rounded/cut; 4-15 shifts by 8 with a factor grown to 256 (grow(v) = v + (v >> 7)): 4/5 by product, cut/+128,
//   complement 256 - grow(f); 6/7 the same with complement grow(255 - f); 8/9 and 10/11 as 4/5 and 6/7 shifted after
//   the sum; 12/13 both numbers grown, the sum shifted; 14/15 as 12/13, then 1 taken off values past 128; 16-31
//   registers where 1.0 = 256, 512, 1024, 4096, 510, 511, 1023, 4095, each product rounded (even) or cut (odd) into
//   one, then to 8 bits rounded; 32/33 s * (f + 1) >> 8 by product / after the sum.
//   Sums: "NAME of x+y, broken B: 511" (or of x-y+255) then 511 bytes, the grid's value for each x + y (x - y + 255);
//   B cells break that, and then "  x8k+3 y8k+3 1024" follows, raw cells every 8th row and column from 3.
//   Changes: "LABEL" (or "LABEL: as the one before") then "@KKKVV" = from place KKK (3 hex digits) on the value is VV,
//   and for each later step up by one the distance from the place before in two hex digits, DD(n) repeated.
//   Bitmaps: rows of hex bits, leftmost pixel in the top bit, '/' ends a row, '.' an empty row, a space ends a cell.
// Textures: T0 = x and T1 = y mean texel x (or y) in every channel at pixel (x, y); random ones are xorshift32 from
// 2545F491 (px_rand), two words a cell in order (T0's then T1's), 7-bit ones masked by 7F7F7F7F. "Red" grids are
// the red byte of each pixel, ".a" ones the alpha byte. Surface formats 1-8: 1 X1R5G5B5 (X bit written 0), 2 the same
// (X written 1), 3 R5G6B5, 4 X8R8G8B8 (X 0), 5 (X 1), 6 X1A7R8G8B8 (X 0), 7 (X 1), 8 A8R8G8B8.
//
// px_c1_product: the general combiner's product, lerp and sums. Grids prod (x*y by the AB output), prod.a (its alpha),
//   prod.sum (by the sum output), lerp.K (x*K + (1-x)*y with K 255 128 51 in red, green, blue; lerp.a.0 the alpha,
//   K 0), mad.K (x*K + y; mad.a.64), sums "add" (x + y) and "sub.a" (alpha x - y). "channels differ N": pixels whose
//   red, green and blue are not equal.
// px_c1_scale: the output scale and bias. Grids prod.OP and prod.a.OP, sums add.OP, for OP bias (-1/2), x2, x2bias,
//   x4, d2 (/2). "prod16 x0-63 y0-63" raw x*y times 16 and "prod16 crc C alpha C"; "prod64 x0-31 y0-31" x*y times
//   64: the step between neighbors shows a register's fraction bits. "halvesN rgb a 512": texel x halved N times
//   then doubled N times (N 1-4), row 5's 256 red then 256 alpha bytes.
// px_c1_map: the input mappings. "mapM[ x16] pos|neg[ rgb a]": mapping M (0 identity, 1 invert, 2 expand, 3 expand
//   negated, 4 half bias, 5 its negative, 6 signed, 7 signed negated) of texel 0-255, its positive or its negated
//   negative part, plain or times 16; 256 red bytes, 512 (red then alpha) when alpha differs. Grids expand.pos and
//   expand.neg: (2x-1)(2y-1). "dot plain|expand.pos|expand.neg crc C": T0.rgb . T1.rgb of 7-bit random texels, then
//   of expanded full ones; then 13 counts (0 exact rounded; then rounded/cut with 1.0 = 255 256 511 512 1024 4096)
//   and "dot ... row0-3 1024" raw.
// px_c1_chain: x*y times y again in each further stage: "chain N crc C" for N 2 3 6 8 stages, then 15 counts (rounded
//   /cut each stage in registers where 1.0 = 255 256 510 511 512 1024 4096; the last: exact, rounded once); N 2 and 8
//   also raw every 4th cell ("chain N x4k+3 y4k+3 4096").
// px_c1_input: how many fraction bits reach the combiner, as changes over 4096 cells: a diffuse (specular) vertex
//   color of k/16 of a 255th plain, then k/256 times 16 (steps of 1 at 10h places = 4 bits or more past 8), the same
//   straight to the final combiner, a gradient across 512 pixels (to 1, and to 16/255 times 16), and a filtered texel
//   n + k/256 times 16.
// px_c1_final: the final combiner. Grids f.ab (x*y), f.1-a ((1-x)y), f.lerp.K, f.mad.128, f.ef (E*F); "f.alpha off N"
//   cells whose alpha is not texel x; "f.ef*128 x4k+3 y8k+3" raw; sums f.sum.FL and f.sum/2.FL of R0 = x and V1 = y
//   (FL 00, 80 clamp, 20 R0 inverted, 40 V1 inverted; /2 shows whether a sum past 1 is kept).
// px_c2: the alpha test. "func F ref R 49": pass bits of 49 cells of alpha (R + k/16)/255, k -24..24, for ALPHA_FUNC
//   200h+F (F 0 never .. 7 always) and R 0 1 2 63 64 127 128 129 191 254 255; "alpha written ref R 49" the alphas
//   stored. "product alpha >=|== R: passed P, not as written D" for a texel product's alpha, R 1 64 128 200 254 255,
//   with up to 12 "x X y Y written W" cells (D > 0: the test sees other bits than are written).
// px_c3, px_c4: words. px_c3 "final words (...) 20": the pixel for final combiner words (CW0, CW1) 0,0; 0,1C00; C,0;
//   C,1C00; C,0C00; 0,80; 0,20; 0,40; 4,1400; 20,2000 with R0 = 40C08020, first with no texture, then texel 37112233.
//   px_c4 "R0 R1 T0 at the start: ... 18": R0, R1, T0 shown with no combiner output for 6 settings (stage 0 off, a 2D
//   texture, pass-through coordinates, off with the texture enabled, stage 1 only, 2D with two combiner stages).
// px_c5: the multiplexer (MUX_SELECT lsb or msb of R0.a). "mux lsb|msb rgb|alpha texel: AB taken 256": per texel
//   alpha 0-255 whether AB (not CD) was taken in the color or alpha part; "... B + k/16: AB 64" for vertex alphas
//   (B + k/16)/255, B 126 4 254; "... -texel: AB taken 256" for R0.a = -x. "product lsb|msb: bit 0 CD n AB n, bit 1
//   CD n AB n": a texel product's alpha as the selector, counted by the written alpha's bit 0 (or bit 7).
// px_c6: negative values and registers past 1. "R0=-x mapM pos|neg[ rgb a]" as px_c1_map with R0 = -x;
//   "(x+x)/2 rgb a" and "(-x-x)/2 negated rgb a" 512 bytes (does a register hold more than 1); "final A=-x: A+(1-A)"
//   and "final A=-x: 1-A" 256 red bytes (a final combiner input below 0).
// px_c7: outputs to one register. Words "one register: all, AB CD, AB sum, CD sum" (AB 40, CD 80, sum C0 into R0);
//   "dot and blue to alpha, 11 cases" (C0 60302010, C1 white): product, dot, dot + blue to alpha, product + blue to
//   alpha, the same with the alpha part writing R0, CD product + blue to alpha, CD dot, CD dot + blue to alpha, AB dot
//   to R0 and CD dot to R1 (two words, R0 then R1), dot x2 + blue to alpha. A case that writes no alpha shows R0.a as
//   it starts (px_c4).
// px_c8: registers 0-15 read in a general stage (into R0) and as the final combiner's D and G: words "registers 0-15:
//   fog off general, final; fog on general, final 64", then "registers 0-15, alpha to color and blue to alpha:
//   general, final 32". C0 40C08020, C1 = R1 11335577, final constants 21436587 12345678, D1 (.1 .2 .3 .4), texel
//   37112233, linear fog of color 80706050 and distance .5.
// px_r1: blending over a target of y in every channel. Grids "NAME.c" (c = b g r a) with the factors in the name: sa
//   isa = SRC_ALPHA, ONE_MINUS_SRC_ALPHA; one, zero; dc idc = DST_COLOR and its inverse; sc = SRC_COLOR; cc icc ca
//   ica = the constant color and alpha; sas = SRC_ALPHA_SATURATE; da ida = DST_ALPHA; sub, rsub the subtract
//   equations; the source alpha is x and its color a constant (00FF8033, 000001FE) or x. Some channels give their
//   counts alone, no differences. Sums "one one 8006|800A|800B". "source 100 + f/4: same S, one more U, other O, crc
//   C", f 0-4: a vertex color a quarter step finer each time, alpha x, over y: the cells that change show whether the
//   blend sees more than 8 bits of the source.
// px_r1_drift: "alpha A, T times, source S 256": a target of x blended T times (64; 8 for alpha 64 and 128) by
//   SRC_ALPHA, ONE_MINUS with alpha 1 16 127 254 64 128 and source (255, 0, 128), the channel of source S for x 0-255.
// px_r11: MIN, MAX and the signed equations F005 and F006: "NAME crc C"; MIN/MAX also "off min/max of the colors P, of
//   the products Q" and 16x16 raw cells (from 7, every 16th); F005/F006 one one a sum (x + y, x - y + 255), the
//   others "NAME x8k+3 y8k+3 1024" raw.
// px_r2 (16-bit color and depth): "format F plain words 512": texel 0-255 undithered on formats 1-3, each word high
//   byte first; "format F plain, vertex k/4096, red|green" changes; "format F dithered: off a 4x4 pattern N, a 2x2
//   pattern M"; "format F dithered red|green|blue, P places, broken B": per place of the pattern (y*4 + x, or 8x8
//   for red when it is not 4x4) the smallest input at which the output reaches 1, 2, ... (31 or 63 bytes a place, FF
//   never). On R5G6B5 also red over 10 summed over 16 places for (100 + k/8)/255 (64 bytes), the same added to black
//   and twice it at half alpha over black (is the blend's result dithered?); "565 target d + x, red|green: first,
//   then steps; broken B": per target d (in every channel) the result at x = 0, then the x at which each next value
//   is reached; "565 red D|green 63 under black alpha x" 256 bytes.
// px_r2_32: "8888 dither on, (100 + k/16)/255: red|alpha, 16 places a step 512": 32 steps, 16 pattern places each.
// px_r3: formats 1-8 whose memory the CPU seeded (32-bit: alpha bytes 00 01 20 3F 40 41 60 7E 7F 80 81 A0 C0 E0 FE FF
//   over 202020; 16-bit: top bit k & 1). "format F written alpha a third: W"; "format F row R 16" words: row 0 white
//   times the target's alpha, row 1 times one minus it, row 2 the target kept by its alpha (source black), row 3 (2
//   words) a third written as alpha first, then white times it.
// px_r9: formats 1, 2, 4-8: "format F top byte, alpha x 256": the stored word's top byte for alpha 0-255; "format F
//   masks rgb, a, r, untouched 4": draws under color masks rgb, alpha, red, and a pixel left alone, over 5A5A5A5A.
// bl_x8: destination alpha on a target that stores none, screen lines only (run after every other graphics section).
//   "format F byte B dstA|1-dstA: P (outside Q)": a 40h gray square blended as src x srcA + dst x dstA (or 1 - dstA)
//   over 80h gray whose top byte the CPU set to B; P a pixel inside the square, Q one outside it. F 4 X8R8G8B8 (Z8),
//   F 8 A8R8G8B8, the control whose alpha is real. A target without alpha reads its destination alpha as one: P is
//   then C0C0C0 for dstA and 404040 for 1-dstA, whatever byte B is.
// px_r4: the multisample control (1D7Ch) for modes 0 1 2 (1, 2, 4 samples). "mode M on O masks ... 24": 12 sample
//   masks, multisampling off/on, two bytes a mask (high first): bit k*4 + s = sample s of pixel k of (10,10) (11,10)
//   (10,11) (11,11). "mode M on O alpha to coverage: first alpha, broken B": per pixel of a 4x4 cell and sample the
//   first alpha 0-255 that covers it (FF never; B: uncovered again later); "... covered of N by alpha 256" samples
//   covered per alpha. "mode M alpha to one: 0, 100, 101, 111, 110, 001 12": words {alpha .25 written, white times
//   SRC_ALPHA} for those control values (low half).
// px_r5: "zpass counts of 1000 pixels, 33 cases 33": ZPASS_PIXEL_COUNT reports for a 100x10 quad: 0 plain; 1 2 samples;
//   2 4 samples; 3, 4 the same, multisampling off; 5 alpha test NEVER; 6 alpha below 50; 7 stencil NEVER; 8 stencil
//   passes; 9 depth NEVER; 10 depth test off; 11 the same with stencil; 12 color mask 0; 13 color and depth masks 0;
//   14-16 4 samples, sample masks 1, 5, 0; 17 a color key that kills a column; 18 alpha kill; 19 a window of 50
//   columns; 20 stipple half; 21 a clip of 50 columns; 22 two draws; 23 alpha to coverage, 4 samples, alpha 0-99;
//   24 LESS fails; 25 blend ZERO, ONE; 26 not drawn (EEEEEEEE); 27 stencil NEVER, depth off; 28 past the far clip;
//   29 ten points; 30 a line 40 long; 31 counted, not counted, counted; 32 a clear.
// px_r6: reports. Tests 0-2 a small draw, 3-4 a large one, 5 large with WAIT_FOR_IDLE before the reports: "test T
//   clocks: pushed P first F second S last L idle I" (CPU clocks from the start of the push; 0 = not seen in 500 ms),
//   "ptimer HI:LO to HI:LO" before and after, and the four words of each report ("report 0 4", "report 1 4").
// px_r7: a texture read from its own target, 16 regions of 128x96. "self K dx DX dy DY: passes 0-9+ (10 counts),
//   wrong place W" (blue counts the passes a value went through; W: red, green not from the predicted place), then
//   192 hex digits in two lines: the most passes in each 8x8 block (16 across, 12 down). Cases 0-8 one quad reading
//   at offsets (0,0) (1,0) (-1,0) (0,1) (0,-1) (4,0) (-4,0) (0,4) (-16,-16); 9 two quads in one draw; 10-12 two
//   draws with nothing, WAIT_FOR_IDLE, the texture sent again between; 13-15 eight 16-wide strips each reading the
//   one before (one draw, separate draws, separate draws with a wait and the texture again).
// px_r8: clears. "clears 10 20 40 80 70 5": the pixel after clearing AABBCCDD over 11223344 with those CLEAR_SURFACE
//   bits; "clear under state S: N pixels, x X0-X1 y Y0-Y1" for 0 color mask, 1 window, 2 stipple 0, 3 alpha test
//   NEVER, 4 blend, 5 logic op, 6 stencil and depth NEVER, 7 a surface clip; "pixel (20,20) after each 8"; "rect ...:
//   N pixels, x .. y .." for clear rectangles under a 320x240 clip; "stencil after clears ... 8" bytes and "depth
//   after the same ... 8" words for depth/stencil clears under: depth only, stencil only, DEPTH_MASK 0, stencil write
//   mask 0F, CONTROL0 0, depth test off, both masks 0, neither cleared.
// px_r8_formats: "9ABCDEF7 cleared into formats 1-8: F0 70 10 80 32" (four words a format); "mode M rect 10-20 12-15:
//   N pixels, x .. y .." the box a clear rectangle covers on 2- and 4-sample targets.
// px_r10: 18 draws at depth 64h over 800000 with stencil 40: "stencil after 18 draws (40 before) 18" bytes and "depth
//   after them ... 18" words. 0 plain; 1 depth test off; 2 depth mask 0; 3 NEVER; 4 test off + stencil incr; 5 off,
//   mask 0 + stencil incr; 6 stencil fails (fail op incr); 7 depth fails (zfail incr); 8 CONTROL0 without stencil
//   writes; 9 write mask 0F, replace by FF; 10 stencil off; 11 test off + NEVER (zfail decr, zpass incr); 12 invert;
//   13 zero; 14 decrement wrapping; 15 decrement stopping; 16 increment wrapping; 17 alpha test NEVER.
// px_r14: the provoking vertex. "flat op O KIND n" words for FLAT_SHADE_OP (09FCh) 0 and 1 and triangles, strip, fan,
//   quads, quadstrip, polygon, lines, linestrip, lineloop: vertex k is red (k+1)*10h, green FF - k*10h; the pixel at
//   the middle of each triangle, two per quad, the middle of each line.
// px_r15: point sprites. "sprite S stage T: row 20 x 12-27, column 20 y 12-27, ARGB 128": sprites off/on (031Ch),
//   stage T passing its coordinates (.25, .75) through, 16 pixels of a row and a column of a 16-pixel point at
//   (20,20); for stage 3 also "  of 5: ... 64" (a 5-pixel point at 60.5,20.5) and the sprites' box.
// px_points: "points of S eighths, ...: 12x12" for sizes 4-32 eighths, then 34 bitmaps of 12x12 cells, the point near
//   (5,5): x offsets 0-15 sixteenths (y .5), both .53125, both .5, y offsets 0-15 sixteenths (x .5).
// px_r16: logic ops. Words "logic ops 1500-150F, off, copy: source 33CCCCCC target 0FAAAAAA 18" (each result nibble
//   is the op's truth table), "with blending on 18", "R5G6B5 target A514 18".
// px_r17: stipple. "pattern 1480h-14FCh 32" (random words), "rows 0-63, pixel x in bit x 64" (a quad's coverage),
//   "columns 32-63 differ N", "lines 8" (eight horizontal lines under the pattern).
// px_r18: smoothing. "smooth line|polygon K alpha 16x16 256": the alpha bytes of 16x16 pixels for smoothed lines 0-5
//   (5 of width 3) and polygons 6-8 (a triangle, a rectangle off the grid, two rectangles sharing an edge), then
//   "pixels written N".
// px_r19: polygon modes. "front F back B kind K: 32x32" then a bitmap, modes 1B00 point, 1B01 line, 1B02 fill and
//   kinds 0 triangle, 1 quad, 2 strip, 3 polygon; "polygon offset 1000: ... 18" depths at the corner and middle of a
//   quad drawn at 64h for modes point, line, fill by the point, line, fill enables; "edge flags 0-7 of a triangle,
//   0-F of a quad: edges drawn (bit 4 the middle) 24": bit v = edge v drawn, bit 4 a quad's diagonal.
// px_lines: "line by DX,DY from 24 + OX/32,OY/32" then the covered pixels as "xxyy" from the 48x48 cell's corner (12
//   directions, 4 starts); "width W eighths: across, down, (12,5)" then three 32x32 bitmaps (widths 4 10 12 16 20
//   24); "strip added up, 16x16", "loop added up", "two lines added up" 256 red bytes of lines of 40h added (80h =
//   a pixel drawn twice).
// px_aa2: sample positions. "2 samples, top|bottom|left|right edge at 20 + k/32, sample S 36": bits, k 0-35, whether
//   sample S is covered; "mode M x|y ramp at (20,30) (27,35) (34,40): colors n" and "  depths n" words: the samples
//   of three pixels on ramps of 1024 depth units (and 2 color steps) a pixel; a sample's depth less the pixel
//   center's, over 1024, is its offset in pixels.
// px_r20: window clipping. "type T set S: N pixels, x X0-X1 y Y0-Y1" for clip type 0/1 (02B4h) and 6 sets of
//   rectangles (0 alone, 0 and 1-7 apart or overlapping, a reversed one, one of zero size, one to 4095), then
//   "corner 0,0 B, 10,20 B, 20,30 B, 21,31 B" (1 = drawn).

// ---------------------------------------------------------------- the GPU, its errors noted
// pbkit stops the machine on a PGRAPH error. This part masks the GPU's interrupts, notes an error while
// it waits for the GPU and lets the engine go on, through the shared trap in gpu.h (gpu_poll).
#define px_errors_seen gpu_errors_seen
static int px_dead(void) { return raster_timeouts >= 3; }
static void px_errors(void) { gpu_poll(); }
static void px_idle(void)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_WAIT_FOR_IDLE, 0);
    pb_end(p);
    const DWORD start = GetTickCount();
    while (pb_busy()) {
        px_errors();
        if (GetTickCount() - start > 3000) {
            gpu_stopped_now(); // the rest of the section is skipped
            break;
        }
    }
    px_errors();
}
static void px_m(uint32_t method, uint32_t value)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, method, value);
    pb_end(p);
}
static void px_mf(uint32_t method, float value)
{
    uint32_t word;
    memcpy(&word, &value, 4);
    px_m(method, word);
}

// ---------------------------------------------------------------- textures, program, combiners
enum { PXT_X, PXT_Y, PXT_R0, PXT_R1, PXT_L0, PXT_L1, PXT_C, PXT_N };
static uint32_t *px_tex[PXT_N], px_tex_p[PXT_N];
static uint32_t *px_report_page, px_report_p;
static struct s_CtxDma px_report_dma;
static uint32_t px_rng;
static uint32_t px_rand(void) { px_rng ^= px_rng << 13; px_rng ^= px_rng >> 17; px_rng ^= px_rng << 5; return px_rng; }
#define PX_CONST_TEXEL 0x37112233u
static int px_alloc(void)
{
    static int done;
    if (done) return 1;
    for (int k = 0; k < PXT_N; k++)
        if (!px_tex[k] && !(px_tex[k] = raster_alloc(256 * 256 * 4, &px_tex_p[k]))) return 0;
    if (!px_report_page && !(px_report_page = raster_alloc(4096, &px_report_p))) return 0;
    px_rng = 0x2545f491;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            const int at = y * 256 + x;
            px_tex[PXT_X][at] = (uint32_t)x * 0x01010101u;
            px_tex[PXT_Y][at] = (uint32_t)y * 0x01010101u;
            const uint32_t r0 = px_rand(), r1 = px_rand();
            px_tex[PXT_R0][at] = r0;
            px_tex[PXT_R1][at] = r1;
            px_tex[PXT_L0][at] = r0 & 0x7f7f7f7f;
            px_tex[PXT_L1][at] = r1 & 0x7f7f7f7f;
            px_tex[PXT_C][at] = PX_CONST_TEXEL;
        }
    __asm__ __volatile__("sfence");
    done = 1;
    return 1;
}
// A linear A8R8G8B8 texture on a stage, nearest, clamped: texel (x, y) at x + 1/2, y + 1/2.
static void px_tex_at(int stage, uint32_t physical, uint32_t pitch, uint32_t w, uint32_t h, int smooth)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    const uint32_t at = (uint32_t)stage * 64;
    p = pb_push2(p, 0x1b00 + at, physical, 0x00011229);
    p = pb_push1(p, 0x1b08 + at, 0x00030303);
    p = pb_push1(p, 0x1b0c + at, 0x4003ffc0);
    p = pb_push1(p, 0x1b10 + at, pitch << 16);
    p = pb_push1(p, 0x1b14 + at, smooth ? 0x02022000 : 0x01012000);
    p = pb_push1(p, 0x1b1c + at, w << 16 | h);
    pb_end(p);
}
static void px_tex_on(int stage, int which) { px_tex_at(stage, px_tex_p[which], 256 * 4, 256, 256, 0); }
static void px_tex_off(int stage) { px_m(0x1b0c + (uint32_t)stage * 64, 0x0003ffc0); }
static void px_textures(int t0, int t1) // which, or -1
{
    uint32_t program = 0;
    if (t0 >= 0) { px_tex_on(0, t0); program |= 1; } else px_tex_off(0);
    if (t1 >= 0) { px_tex_on(1, t1); program |= 1 << 5; } else px_tex_off(1);
    px_tex_off(2);
    px_tex_off(3);
    px_m(NV097_SET_SHADER_STAGE_PROGRAM, program);
}
// oPos = v0, oD0 = v3, oT0 = v9, the rest from v9 or the constants c0-c3 (T3's last two bits: also D1 = v3).
enum { PXP_T1C = 1, PXP_T2C = 2, PXP_T3C = 4, PXP_D1V = 8 };
static void px_program(int flags)
{
    if (px_dead()) return;
    uint32_t w[8 * 4];
    unsigned n = 0;
#define PX_MOV_V(v, out) do { w[n * 4] = 0; w[n * 4 + 1] = 0x0020001bu | (v) << 9; w[n * 4 + 2] = 0x0836106c; \
                              w[n * 4 + 3] = 0x2070f800u | (uint32_t)(out) << 3; n++; } while (0)
#define PX_MOV_C(c, out) do { w[n * 4] = 0; w[n * 4 + 1] = 0x0020001bu | (c) << 13; w[n * 4 + 2] = 0x0c36106c; \
                              w[n * 4 + 3] = 0x2070f800u | (uint32_t)(out) << 3; n++; } while (0)
    PX_MOV_V(0u, 0);
    PX_MOV_V(3u, 3);
    if (flags & PXP_D1V) PX_MOV_V(3u, 4); else PX_MOV_C(0u, 4);
    PX_MOV_V(9u, 9);
    if (flags & PXP_T1C) PX_MOV_C(1u, 10); else PX_MOV_V(9u, 10);
    if (flags & PXP_T2C) PX_MOV_C(2u, 11); else PX_MOV_V(9u, 11);
    if (flags & PXP_T3C) PX_MOV_C(3u, 12); else PX_MOV_V(9u, 12);
    PX_MOV_C(4u, 5);
    w[(n - 1) * 4 + 3] |= 1;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
    for (unsigned k = 0; k < n; k++)
        p = pb_push4(p, NV097_SET_TRANSFORM_PROGRAM, w[k * 4], w[k * 4 + 1], w[k * 4 + 2], w[k * 4 + 3]);
    p = pb_push1(p, NV097_SET_TRANSFORM_CONSTANT_LOAD, 0);
    for (int k = 0; k < 5; k++) p = pb_push4(p, NV097_SET_TRANSFORM_CONSTANT, 0, 0, 0, 0);
    pb_end(p);
}
static void px_const(unsigned row, float x, float y, float z, float w)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_TRANSFORM_CONSTANT_LOAD, row);
    p = pb_push4f(p, NV097_SET_TRANSFORM_CONSTANT, x, y, z, w);
    pb_end(p);
}
// Combiner inputs: a register, its alpha (PXA), a mapping.
enum { PX0 = 0, PXC0 = 1, PXC1 = 2, PXFOG = 3, PXV0 = 4, PXV1 = 5, PXT0 = 8, PXT1 = 9, PXT2 = 10, PXT3 = 11, PXR0 = 12, PXR1 = 13,
       PXSUM = 14, PXEF = 15, PXA = 0x10, PXINV = 0x20, PXEXP = 0x40, PXEXPN = 0x60, PXHB = 0x80, PXHBN = 0xa0, PXSGN = 0xc0,
       PXSGNN = 0xe0, PX1 = 0x20, PX1A = 0x30 };
static uint32_t px_in(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a << 24 | b << 16 | c << 8 | d; }
static uint32_t px_out(uint32_t ab, uint32_t cd, uint32_t sum, uint32_t op) { return cd | ab << 4 | sum << 8 | op << 15; }
static void px_rgb(int stage, uint32_t in, uint32_t to)
{
    px_m(NV097_SET_COMBINER_COLOR_ICW + (uint32_t)stage * 4, in);
    px_m(NV097_SET_COMBINER_COLOR_OCW + (uint32_t)stage * 4, to);
}
static void px_alpha(int stage, uint32_t in, uint32_t to)
{
    px_m(NV097_SET_COMBINER_ALPHA_ICW + (uint32_t)stage * 4, in);
    px_m(NV097_SET_COMBINER_ALPHA_OCW + (uint32_t)stage * 4, to);
}
static void px_c01(uint32_t c0, uint32_t c1)
{
    px_m(NV097_SET_COMBINER_FACTOR0, c0);
    px_m(NV097_SET_COMBINER_FACTOR1, c1);
}
static void px_final(uint32_t f0, uint32_t f1) { px_m(NV097_SET_COMBINER_SPECULAR_FOG_CW0, f0); px_m(NV097_SET_COMBINER_SPECULAR_FOG_CW1, f1); }
static void px_stages(uint32_t control) { px_m(NV097_SET_COMBINER_CONTROL, control); }
#define PX_OUT_R0 px_final(PXR0, (uint32_t)(PXR0 | PXA) << 8) // color and alpha of R0
// n stages whose output is R0, shown; the stages are the caller's.
static void px_show_r0(uint32_t stages) { px_stages(stages); PX_OUT_R0; }
// Stages `from`.. on multiply R0 (both parts) by one with an output operation.
static void px_again(int stage, uint32_t map, uint32_t op)
{
    px_rgb(stage, px_in(PXR0 | map, PX1, 0, 0), px_out(PXR0, 0, 0, op));
    px_alpha(stage, px_in(PXR0 | PXA | map, PX1A, 0, 0), px_out(PXR0, 0, 0, op));
}

// ---------------------------------------------------------------- drawing
static void px_v(float x, float y, float z, const float *rgba, float u, float v)
{
    if (raster_vertex_count >= VERTEX_MAX) return;
    vertex_t *at = &raster_vertices[raster_vertex_count++];
    at->pos[0] = x; at->pos[1] = y; at->pos[2] = z; at->pos[3] = 1.0f;
    for (int k = 0; k < 4; k++) at->color[k] = rgba[k];
    at->tex[0] = u; at->tex[1] = v; at->tex[2] = 0.0f; at->tex[3] = 1.0f;
}
static const float px_white[4] = {1, 1, 1, 1};
static void px_rect(float x0, float y0, float x1, float y1, float z, const float *rgba, float u0, float v0, float u1, float v1)
{
    px_v(x0, y0, z, rgba, u0, v0);
    px_v(x1, y0, z, rgba, u1, v0);
    px_v(x1, y1, z, rgba, u1, v1);
    px_v(x0, y1, z, rgba, u0, v1);
}
static void px_push_draw(uint32_t primitive)
{
    if (!raster_vertex_count || px_dead()) return;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    p = pb_push1(p, NV097_SET_BEGIN_END, primitive);
    for (int at = 0; at < raster_vertex_count; at += 240) {
        const int count = raster_vertex_count - at < 240 ? raster_vertex_count - at : 240;
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (uint32_t)(count - 1) << 24 | (uint32_t)at);
    }
    p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
    pb_end(p);
}
static void px_draw(uint32_t primitive)
{
    px_push_draw(primitive);
    px_idle();
    if (!px_dead()) pb_reset();
}
#define PX_QUADS NV097_SET_BEGIN_END_OP_QUADS
// The 256x256 grid at the surface's corner, its textures 1:1.
static void px_grid_rect(void) { raster_begin(); px_rect(0, 0, 256, 256, 1, px_white, 0, 0, 256, 256); px_draw(PX_QUADS); }
static void px_clear(uint32_t color, uint32_t zstencil, uint32_t what) // what: CLEAR_SURFACE's bits, the whole surface
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (SURFACE_W - 1) << 16, (SURFACE_H - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, zstencil, color, what);
    pb_end(p);
}
static void px_blend(uint32_t sfactor, uint32_t dfactor, uint32_t equation, uint32_t color)
{
    px_m(NV097_SET_BLEND_FUNC_SFACTOR, sfactor);
    px_m(NV097_SET_BLEND_FUNC_DFACTOR, dfactor);
    px_m(NV097_SET_BLEND_EQUATION, equation);
    px_m(NV097_SET_BLEND_COLOR, color);
    px_m(NV097_SET_BLEND_ENABLE, 1);
}
static uint32_t px_pix[256 * 256];
static uint8_t px_got[256 * 256], px_want[256 * 256];
static uint32_t px_at(int x, int y) { return ((volatile uint32_t *)raster_color)[y * SURFACE_W + x]; }
static uint32_t px_at16(int x, int y) { return ((volatile uint16_t *)raster_color)[y * SURFACE_W + x]; }
static void px_read(void)
{
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) px_pix[y * 256 + x] = px_at(x, y);
    poll_pads();
}
static void px_channel(int shift)
{
    for (int k = 0; k < 65536; k++) px_got[k] = (uint8_t)(px_pix[k] >> shift);
}
static unsigned px_channels_differ(void) // red against green and blue
{
    unsigned n = 0;
    for (int k = 0; k < 65536; k++) n += ((px_pix[k] >> 16 & 255) != (px_pix[k] >> 8 & 255)) | ((px_pix[k] >> 16 & 255) != (px_pix[k] & 255));
    return n;
}

// ---------------------------------------------------------------- writing
static char px_line[160];
static int px_used;
static void px_flush(void) { if (px_used) { px_line[px_used] = 0; data("%s\r\n", px_line); } px_used = 0; }
static void px_put(char c) { px_line[px_used++] = c; if (px_used >= 120) px_flush(); }
static void px_text(const char *text) { while (*text) px_put(*text++); }
static const char px_digits[] = "0123456789ABCDEF";
static void px_hex(uint32_t v, int digits) { for (int k = digits - 1; k >= 0; k--) px_put(px_digits[v >> (k * 4) & 15]); }
static void px_bytes(const char *label, const uint8_t *b, int n) // hex, a value 4 or more times in a row as VV(n)
{
    data("%s %d\r\n", label, n);
    for (int k = 0; k < n;) {
        int run = 1;
        while (k + run < n && b[k + run] == b[k]) run++;
        if (run >= 4) {
            char text[16];
            snprintf(text, sizeof text, "%02X(%d)", b[k], run);
            if (px_used + (int)strlen(text) > 120) px_flush();
            px_text(text);
            k += run;
        } else {
            if (px_used > 118) px_flush();
            px_hex(b[k], 2);
            k++;
        }
    }
    px_flush();
}
static void px_bits(const char *label, const uint8_t *bit, int n) // the first in the top bit of the first digit
{
    data("%s %d\r\n", label, n);
    for (int k = 0; k < n; k += 4) {
        uint32_t v = 0;
        for (int j = 0; j < 4; j++) v = v << 1 | (k + j < n && bit[k + j] ? 1u : 0u);
        px_put(px_digits[v]);
    }
    px_flush();
}
static uint32_t px_crc_table[256];
static uint32_t px_crc(const uint8_t *b, unsigned n)
{
    if (!px_crc_table[1])
        for (uint32_t k = 0; k < 256; k++) {
            uint32_t c = k;
            for (int j = 0; j < 8; j++) c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
            px_crc_table[k] = c;
        }
    uint32_t c = 0xffffffffu;
    while (n--) c = px_crc_table[(c ^ *b++) & 255] ^ c >> 8;
    return ~c;
}

// ---------------------------------------------------------------- a grid against rules
// A cell is up to two products of 8-bit numbers (a factor possibly one minus the number), a difference
// or a sum of them and an 8-bit addend; then an output scale and bias (in halves).
typedef struct { int s1, f1, n1, s2, f2, n2, add, sub; } px_terms; // sub: 0 sum, 1 first - second, 2 second - first
typedef struct { int num, den, half; } px_op;                      // value * num / den + half / 2
typedef void (*px_form)(int x, int y, int k, px_terms *t);
static const px_op px_plain = {1, 1, 0};
#define PX_RULES 34
static int px_clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int px_div(int n, int d, int round) // to nearest, or toward 0; n either sign
{
    return n >= 0 ? (n + (round ? d / 2 : 0)) / d : -((-n + (round ? d / 2 : 0)) / d);
}
static int px_grow(int v) { return v + (v >> 7); }
static int px_rule(int rule, const px_terms *t, const px_op *op)
{
    const int c1 = t->n1 ? 255 - t->f1 : t->f1, c2 = t->n2 ? 255 - t->f2 : t->f2;
    const int sgn1 = t->sub == 2 ? -1 : 1, sgn2 = t->sub == 1 ? -1 : 1;
    if (rule < 2) { // the exact value: 0 rounded, 1 cut
        const int v = (sgn1 * t->s1 * c1 + sgn2 * t->s2 * c2 + t->add * 255) * op->num * 2 + op->half * 65025 * op->den;
        return v <= 0 ? 0 : px_clamp(px_div(v, 255 * 2 * op->den, rule == 0));
    }
    if (rule < 16) { // 8-bit terms, or an 8-bit sum: shifts by 8 with a factor grown to 256
        int a, b, v;
        const int g1 = t->n1 ? 256 - px_grow(t->f1) : px_grow(t->f1), g2 = t->n2 ? 256 - px_grow(t->f2) : px_grow(t->f2);
        const int h1 = px_grow(c1), h2 = px_grow(c2);
        switch (rule) {
            case 2: case 3: a = px_div(t->s1 * c1, 255, rule == 2); b = px_div(t->s2 * c2, 255, rule == 2); v = sgn1 * a + sgn2 * b; break;
            case 4: case 5: a = t->s1 * g1; b = t->s2 * g2; v = sgn1 * ((a + (rule == 5 ? 128 : 0)) >> 8) + sgn2 * ((b + (rule == 5 ? 128 : 0)) >> 8); break;
            case 6: case 7: a = t->s1 * h1; b = t->s2 * h2; v = sgn1 * ((a + (rule == 7 ? 128 : 0)) >> 8) + sgn2 * ((b + (rule == 7 ? 128 : 0)) >> 8); break;
            case 8: case 9: v = (sgn1 * t->s1 * g1 + sgn2 * t->s2 * g2 + (rule == 9 ? 128 : 0)) >> 8; break;
            case 10: case 11: v = (sgn1 * t->s1 * h1 + sgn2 * t->s2 * h2 + (rule == 11 ? 128 : 0)) >> 8; break;
            case 12: case 13: v = (sgn1 * px_grow(t->s1) * g1 + sgn2 * px_grow(t->s2) * g2 + (rule == 13 ? 128 : 0)) >> 8; break;
            default: // 14, 15: 9-bit numbers where 1 is 256, back to 8 bits by taking 1 from those past 128
                v = (sgn1 * px_grow(t->s1) * g1 + sgn2 * px_grow(t->s2) * g2 + (rule == 15 ? 128 : 0)) >> 8;
                if (v > 128) v--;
                break;
        }
        v += t->add;
        return px_clamp((v * op->num * 2 / op->den + op->half * 255) >> 1);
    }
    if (rule < 32) { // registers where 1 is M (below): even rules round each product into one, odd cut it
        static const int ones[8] = {256, 512, 1024, 4096, 510, 511, 1023, 4095};
        const int m = ones[(rule - 16) >> 1], round = !(rule & 1);
        int v = sgn1 * px_div(t->s1 * c1 * m, 65025, round) + sgn2 * px_div(t->s2 * c2 * m, 65025, round) + px_div(t->add * m, 255, round);
        v = v * op->num * 2 / op->den + op->half * m;
        return v <= 0 ? 0 : v >= 2 * m ? 255 : px_div(v * 255, 2 * m, 1);
    }
    { // 32, 33: factors plus one, cut by term or after the sum
        const int g1 = t->n1 ? 255 - t->f1 : t->f1 + 1, g2 = t->n2 ? 255 - t->f2 : t->f2 + 1;
        int v = rule == 32 ? sgn1 * (t->s1 * g1 >> 8) + sgn2 * (t->s2 * g2 >> 8) : (sgn1 * t->s1 * g1 + sgn2 * t->s2 * g2) >> 8;
        v += t->add;
        return px_clamp((v * op->num * 2 / op->den + op->half * 255) >> 1);
    }
}
static int px_chars_left; // what the sections' difference dumps may still take
// The cells of px_got that differ from px_want (at most `most` characters), three cells a character: 'A'-'Z', 'a' for differences
// -1, 0, 1 (9 (d0+1) + 3 (d1+1) + (d2+1)), 'b'-'z' for 2 to 26 triples without a difference, '!' and
// six digits for three cells with a larger one.
static void px_differences(int most)
{
    int used = 0, zeros = 0;
    if (most > px_chars_left) most = px_chars_left;
    for (int k = 0; k < 65536; k += 3) {
        int d[3], big = 0;
        for (int j = 0; j < 3; j++) {
            d[j] = k + j < 65536 ? px_got[k + j] - px_want[k + j] : 0;
            big |= d[j] < -1 || d[j] > 1;
        }
        const int none = !d[0] && !d[1] && !d[2];
        if (none && ++zeros < 26 && k + 3 < 65536) continue;
        if (zeros) {
            px_put(zeros == 1 ? 'N' : (char)('b' + zeros - 2));
            used++;
            zeros = 0;
            if (none) continue;
        }
        if (used >= most) { px_flush(); data("cut at cell %d\r\n", k); break; }
        if (big) {
            px_put('!');
            for (int j = 0; j < 3; j++) px_hex(k + j < 65536 ? px_got[k + j] : 0, 2);
            used += 7;
        } else {
            px_put("ABCDEFGHIJKLMNOPQRSTUVWXYZa"[(d[0] + 1) * 9 + (d[1] + 1) * 3 + d[2] + 1]);
            used++;
        }
    }
    px_flush();
    px_chars_left -= used;
}
static uint32_t px_seen[160];
static char px_seen_name[160][20];
static int px_seen_count;
#ifndef PX_FORCE_RULE // a rule to take as the closest, to test the dump with an emulator
#define PX_FORCE_RULE -1
#endif
// Cells that differ from each rule over a fifth of the rows and columns (px_got against the form's
// values), the closest rule with its count over the whole grid, the CRC, and up to `most` characters of
// the differences from that rule. A grid with the bytes of an earlier one is named instead.
static int px_report_grid(const char *label, px_form form, int k, const px_op *op, int most)
{
    static int counts[PX_RULES];
    const uint32_t crc = px_crc(px_got, 65536);
    for (int n = 0; n < px_seen_count; n++)
        if (px_seen[n] == crc) { data("grid %s crc %08X k %d same as %s\r\n", label, (unsigned)crc, k, px_seen_name[n]); return 0; }
    if (px_seen_count < 160) {
        px_seen[px_seen_count] = crc;
        snprintf(px_seen_name[px_seen_count++], 20, "%s", label);
    }
    memset(counts, 0, sizeof counts);
    for (int y = 0; y < 256; y += 5)
        for (int x = 0; x < 256; x += 5) {
            px_terms t = {0, 0, 0, 0, 0, 0, 0, 0};
            form(x, y, k, &t);
            const int got = px_got[y * 256 + x];
            for (int r = 0; r < PX_RULES; r++) counts[r] += px_rule(r, &t, op) != got;
        }
    int best = 0, left = 0;
    for (int r = 1; r < PX_RULES; r++) if (counts[r] < counts[best]) best = r;
    if (PX_FORCE_RULE >= 0) best = PX_FORCE_RULE;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            px_terms t = {0, 0, 0, 0, 0, 0, 0, 0};
            form(x, y, k, &t);
            px_want[y * 256 + x] = (uint8_t)px_rule(best, &t, op);
            left += px_want[y * 256 + x] != px_got[y * 256 + x];
        }
    data("grid %s crc %08X k %d best %d differ %d\r\n", label, (unsigned)crc, k, best, left);
    for (int r = 0; r < PX_RULES; r++) { char text[12]; snprintf(text, sizeof text, "%d ", counts[r]); px_text(text); }
    px_flush();
    poll_pads();
    if (left && most) px_differences(most);
    return left;
}
// A part of a grid, raw.
static void px_raw_part(const char *label, int x0, int y0, int step, int w, int h)
{
    static uint8_t part[4096];
    int n = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) if (n < 4096) part[n++] = px_got[(y0 + y * step) * 256 + x0 + x * step];
    px_bytes(label, part, n);
}
// A grid that depends on x + y (or x - y) alone: its 511 values, and the cells that break that.
static void px_report_sum(const char *label, int difference)
{
    static uint8_t value[511], known[511];
    memset(known, 0, sizeof known);
    unsigned broken = 0;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            const int at = difference ? x - y + 255 : x + y;
            if (!known[at]) { known[at] = 1; value[at] = px_got[y * 256 + x]; }
            else broken += value[at] != px_got[y * 256 + x];
        }
    char name[48];
    snprintf(name, sizeof name, "%s of %s, broken %u:", label, difference ? "x-y+255" : "x+y", broken);
    px_bytes(name, value, 511);
    if (broken) px_raw_part("  x8k+3 y8k+3", 3, 3, 8, 32, 32);
}
// ---------------------------------------------------------------- a section
static const char *px_section;
static unsigned px_errors_before, px_data_before;
static DWORD px_started;
static int px_open(const char *name, int z16)
{
    if (!px_alloc()) return 0;
    if (!section_begin(name)) return 0;
    if (!gpu_ready(name)) { section_end(name); return 0; }
    px_section = name;
    px_started = GetTickCount();
    px_data_before = data_used;
    px_errors_before = px_errors_seen;
    px_used = 0;
    raster_setup(z16);
    px_program(0);
    px_final(PXR0, (uint32_t)(PXR0 | PXA) << 8);
    return 1;
}
static void px_close(void)
{
    px_idle();
    if (px_errors_seen != px_errors_before) data("errors %u\r\n", px_errors_seen - px_errors_before);
    // What gpu_base leaves alone.
    px_m(0x09fc, 1);
    px_m(NV097_SET_CONTEXT_DMA_REPORT, 8);
    px_m(0x1e74, 0);
    px_m(0x1e20, 0);
    px_m(0x1e24, 0);
    for (int k = 0; k < 4; k++) px_m(0x0ae0 + (uint32_t)k * 4, 0);
    for (int k = 1; k < 8; k++) { px_m(0x02c0 + (uint32_t)k * 4, 0); px_m(0x02e0 + (uint32_t)k * 4, 0); }
    px_idle();
    raster_setup(0);
    data("ms %u bytes %u\r\n", (unsigned)(GetTickCount() - px_started), data_used - px_data_before);
    section_end(px_section);
}

// ---------------------------------------------------------------- C1: the general combiner
static void px_f_xy(int x, int y, int k, px_terms *t) { (void)k; t->s1 = x; t->f1 = y; }
static void px_f_lerp(int x, int y, int k, px_terms *t) { t->s1 = k; t->f1 = x; t->s2 = y; t->f2 = x; t->n2 = 1; }
static void px_f_mad(int x, int y, int k, px_terms *t) { t->s1 = k; t->f1 = x; t->add = y; }
static void px_product_stage(uint32_t op)
{
    px_rgb(0, px_in(PXT0, PXT1, 0, 0), px_out(PXR0, 0, 0, op));
    px_alpha(0, px_in(PXT0 | PXA, PXT1 | PXA, 0, 0), px_out(PXR0, 0, 0, op));
}
static void px_grid_go(void) { px_grid_rect(); px_read(); }
static void px_c1_product(void)
{
    if (!px_open("px_c1_product", 0)) return;
    px_textures(PXT_X, PXT_Y);
    // x*y by the AB output
    px_product_stage(0);
    px_show_r0(1);
    px_grid_go();
    data("channels differ %u\r\n", px_channels_differ());
    px_channel(16);
    const int left = px_report_grid("prod", px_f_xy, 0, &px_plain, 24000);
    px_channel(24);
    px_report_grid("prod.a", px_f_xy, 0, &px_plain, 6000);
    out("px C1 x*y: %d of 65536 off the closest rule", left);
    // by the sum
    px_rgb(0, px_in(PXT0, PXT1, 0, 0), px_out(0, 0, PXR0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PXT1 | PXA, 0, 0), px_out(0, 0, PXR0, 0));
    px_grid_go();
    px_channel(16);
    px_report_grid("prod.sum", px_f_xy, 0, &px_plain, 6000);
    // x*k + (1-x)*y
    px_rgb(0, px_in(PXT0, PXC0, PXT0 | PXINV, PXT1), px_out(0, 0, PXR0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PXC0 | PXA, PXT0 | PXA | PXINV, PXT1 | PXA), px_out(0, 0, PXR0, 0));
    px_c01(0x00ff8033, 0);
    px_grid_go();
    px_channel(16); px_report_grid("lerp.255", px_f_lerp, 255, &px_plain, 6000);
    px_channel(8); px_report_grid("lerp.128", px_f_lerp, 128, &px_plain, 12000);
    px_channel(0); px_report_grid("lerp.51", px_f_lerp, 51, &px_plain, 6000);
    px_channel(24); px_report_grid("lerp.a.0", px_f_lerp, 0, &px_plain, 6000);
    // x*k + y
    px_rgb(0, px_in(PXT0, PXC0, PXT1, PX1), px_out(0, 0, PXR0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PXC0 | PXA, PXT1 | PXA, PX1A), px_out(0, 0, PXR0, 0));
    px_c01(0x40ff8033, 0);
    px_grid_go();
    px_channel(16); px_report_grid("mad.255", px_f_mad, 255, &px_plain, 4000);
    px_channel(8); px_report_grid("mad.128", px_f_mad, 128, &px_plain, 6000);
    px_channel(0); px_report_grid("mad.51", px_f_mad, 51, &px_plain, 0);
    px_channel(24); px_report_grid("mad.a.64", px_f_mad, 64, &px_plain, 0);
    // x + y and x - y
    px_rgb(0, px_in(PXT0, PX1, PXT1, PX1), px_out(0, 0, PXR0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, PXT1 | PXA | PXSGNN, PX1A), px_out(0, 0, PXR0, 0));
    px_grid_go();
    px_channel(16); px_report_sum("add", 0);
    px_channel(24); px_report_sum("sub.a", 1);
    px_close();
}
static const struct { const char *name; uint32_t code; px_op op; } px_ops[5] = {
    {"bias", 1, {1, 1, -1}}, {"x2", 2, {2, 1, 0}}, {"x2bias", 3, {2, 1, -2}}, {"x4", 4, {4, 1, 0}}, {"d2", 6, {1, 2, 0}}};
static void px_c1_scale(void)
{
    char name[24];
    if (!px_open("px_c1_scale", 0)) return;
    px_textures(PXT_X, PXT_Y);
    px_show_r0(1);
    for (int k = 0; k < 5; k++) {
        px_product_stage(px_ops[k].code);
        px_grid_go();
        px_channel(16);
        snprintf(name, sizeof name, "prod.%s", px_ops[k].name);
        px_report_grid(name, px_f_xy, 0, &px_ops[k].op, px_ops[k].code == 4 ? 12000 : 6000);
        px_channel(24);
        snprintf(name, sizeof name, "prod.a.%s", px_ops[k].name);
        px_report_grid(name, px_f_xy, 0, &px_ops[k].op, 0);
    }
    for (int k = 0; k < 5; k++) {
        px_rgb(0, px_in(PXT0, PX1, PXT1, PX1), px_out(0, 0, PXR0, px_ops[k].code));
        px_grid_go();
        px_channel(16);
        snprintf(name, sizeof name, "add.%s", px_ops[k].name);
        px_report_sum(name, 0);
    }
    // The register's bits below an 8-bit step: x*y, then times four twice and three times.
    px_product_stage(0);
    px_again(1, PXSGN, 4);
    px_again(2, PXSGN, 4);
    px_again(3, PXSGN, 4);
    px_show_r0(3);
    px_grid_go();
    px_channel(16);
    px_raw_part("prod16 x0-63 y0-63", 0, 0, 1, 64, 64);
    const uint32_t crc = px_crc(px_got, 65536);
    px_channel(24);
    data("prod16 crc %08X alpha %08X\r\n", (unsigned)crc, (unsigned)px_crc(px_got, 65536));
    px_show_r0(4);
    px_grid_go();
    px_channel(16);
    px_raw_part("prod64 x0-31 y0-31", 0, 0, 1, 32, 32);
    // Halved n times, then doubled n times: the bits a register keeps.
    for (int n = 1; n <= 4; n++) {
        static uint8_t row[512];
        for (int k = 0; k < n; k++) px_again(k + 1, PXSGN, 6);
        for (int k = 0; k < n; k++) px_again(n + k, PXSGN, 2);
        px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 6));
        px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 6));
        px_show_r0((uint32_t)n * 2);
        px_grid_rect();
        for (int x = 0; x < 256; x++) { row[x] = (uint8_t)(px_at(x, 5) >> 16); row[256 + x] = (uint8_t)(px_at(x, 5) >> 24); }
        snprintf(name, sizeof name, "halves%d rgb a", n);
        px_bytes(name, row, 512);
    }
    px_close();
}
// The mappings over a register's values, each output shown as its positive and its negative part, plain
// and times 16; then products and dot products of expanded inputs.
static void px_f_expand(int x, int y, int k, px_terms *t)
{
    t->s1 = k ? -(2 * x - 255) : 2 * x - 255;
    t->f1 = 2 * y - 255;
}
static int px_dot_rule(int rule, const int *a, const int *b, int negate) // a, b in 255ths, signed
{
    static const int ones[6] = {255, 256, 511, 512, 1024, 4096};
    int v = 0;
    if (rule == 0) {
        for (int k = 0; k < 3; k++) v += a[k] * b[k];
        v = px_div((negate ? -v : v), 255, 1);
        return px_clamp(v);
    }
    const int m = ones[(rule - 1) >> 1], round = (rule - 1) & 1 ? 0 : 1;
    for (int k = 0; k < 3; k++) {
        const int n = a[k] * b[k];
        v += px_div(n * m, 65025, round);
    }
    if (negate) v = -v;
    return v <= 0 ? 0 : v >= m ? 255 : px_div(v * 255, m, 1);
}
static void px_dot_report(const char *label, int t0, int t1, int expand, int negate)
{
    int counts[13];
    memset(counts, 0, sizeof counts);
    for (int k = 0; k < 65536; k++) {
        int a[3], b[3];
        const uint32_t ta = px_tex[t0][k], tb = px_tex[t1][k];
        for (int j = 0; j < 3; j++) {
            a[j] = (int)(ta >> (j * 8) & 255);
            b[j] = (int)(tb >> (j * 8) & 255);
            if (expand) { a[j] = 2 * a[j] - 255; b[j] = 2 * b[j] - 255; }
        }
        for (int r = 0; r < 13; r++) counts[r] += px_dot_rule(r, a, b, negate) != px_got[k];
        if (k % 8192 == 0) poll_pads();
    }
    data("dot %s crc %08X\r\n", label, (unsigned)px_crc(px_got, 65536));
    for (int r = 0; r < 13; r++) { char text[12]; snprintf(text, sizeof text, "%d ", counts[r]); px_text(text); }
    px_flush();
    char name[40];
    snprintf(name, sizeof name, "dot %s row0-3", label);
    px_bytes(name, px_got, 1024);
}
static void px_c1_map(void)
{
    static const uint32_t maps[8] = {0, PXINV, PXEXP, PXEXPN, PXHB, PXHBN, PXSGN, PXSGNN};
    static uint8_t row[512];
    char name[32];
    if (!px_open("px_c1_map", 0)) return;
    px_textures(PXT_X, -1);
    for (int m = 0; m < 8; m++)
        for (int times = 0; times < 2; times++)
            for (int negative = 0; negative < 2; negative++) {
                px_rgb(0, px_in(PXT0 | maps[m], PX1, 0, 0), px_out(PXR0, 0, 0, 0));
                px_alpha(0, px_in(PXT0 | PXA | maps[m], PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
                px_again(1, negative ? PXSGNN : PXSGN, times ? 4 : 0);
                px_again(2, PXSGN, 4);
                px_show_r0(times ? 3 : 2);
                px_grid_rect();
                for (int x = 0; x < 256; x++) { row[x] = (uint8_t)(px_at(x, 3) >> 16); row[256 + x] = (uint8_t)(px_at(x, 3) >> 24); }
                const int same = !memcmp(row, row + 256, 256);
                snprintf(name, sizeof name, "map%d%s%s%s", m, times ? " x16" : "", negative ? " neg" : " pos", same ? "" : " rgb a");
                px_bytes(name, row, same ? 256 : 512);
            }
    // (2x-1)(2y-1), positive and negative
    px_textures(PXT_X, PXT_Y);
    for (int negative = 0; negative < 2; negative++) {
        px_rgb(0, px_in(PXT0 | PXEXP, PXT1 | PXEXP, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(0, px_in(PXT0 | PXA | PXEXP, PXT1 | PXA | PXEXP, 0, 0), px_out(PXR0, 0, 0, 0));
        px_again(1, negative ? PXSGNN : PXSGN, 0);
        px_show_r0(2);
        px_grid_go();
        px_channel(16);
        px_report_grid(negative ? "expand.neg" : "expand.pos", px_f_expand, negative, &px_plain, negative ? 6000 : 12000);
    }
    // The dot product of two textures, plain numbers up to a half, then expanded ones.
    for (int kind = 0; kind < 3; kind++) {
        const int expand = kind > 0, negative = kind == 2;
        px_textures(expand ? PXT_R0 : PXT_L0, expand ? PXT_R1 : PXT_L1);
        px_rgb(0, px_in(PXT0 | (expand ? PXEXP : 0), PXT1 | (expand ? PXEXP : 0), 0, 0), px_out(PXR0, 0, 0, 0) | 1 << 13);
        px_alpha(0, 0, 0);
        px_again(1, negative ? PXSGNN : PXSGN, 0);
        px_show_r0(2);
        px_grid_go();
        data("channels differ %u\r\n", px_channels_differ());
        px_channel(16);
        px_dot_report(kind == 0 ? "plain" : kind == 1 ? "expand.pos" : "expand.neg", expand ? PXT_R0 : PXT_L0, expand ? PXT_R1 : PXT_L1,
                      expand, negative);
    }
    px_close();
}
// x*y, times y again in each further stage: what rounding each stage adds.
static void px_c1_chain(void)
{
    static const int ones[7] = {255, 256, 510, 511, 512, 1024, 4096};
    if (!px_open("px_c1_chain", 0)) return;
    px_textures(PXT_X, PXT_Y);
    px_product_stage(0);
    for (int k = 1; k < 8; k++) {
        px_rgb(k, px_in(PXR0, PXT1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(k, px_in(PXR0 | PXA, PXT1 | PXA, 0, 0), px_out(PXR0, 0, 0, 0));
    }
    for (int n = 2; n <= 8; n++) {
        if (n == 4 || n == 5 || n == 7) continue;
        px_show_r0((uint32_t)n);
        px_grid_go();
        px_channel(16);
        int counts[15];
        memset(counts, 0, sizeof counts);
        for (int at = 0; at < 65536; at++) {
            const int x = at & 255, y = at >> 8;
            for (int r = 0; r < 14; r++) {
                const int m = ones[r >> 1], round = !(r & 1);
                int v = px_div(x * m, 255, 1);
                for (int s = 0; s < n; s++) v = (v * y + (round ? 127 : 0)) / 255;
                const int eight = m == 255 ? v : px_div(v * 255, m, 1);
                counts[r] += px_clamp(eight) != px_got[at];
            }
            double exact = x;
            for (int s = 0; s < n; s++) exact = exact * y / 255.0;
            counts[14] += (int)(exact + 0.5) != px_got[at];
            if (at % 8192 == 0) poll_pads();
        }
        data("chain %d crc %08X\r\n", n, (unsigned)px_crc(px_got, 65536));
        for (int r = 0; r < 15; r++) { char text[12]; snprintf(text, sizeof text, "%d ", counts[r]); px_text(text); }
        px_flush();
        if (n == 2 || n == 8) {
            char name[40];
            snprintf(name, sizeof name, "chain %d x4k+3 y4k+3", n);
            px_raw_part(name, 3, 3, 4, 64, 64);
        }
    }
    px_close();
}
// How fine a number reaches the combiner: one color a cell from the vertices, a fraction of a 255th
// apart, and a filtered texel; plain and times 16. Written as the places where the result changes.
static uint8_t px_row4k[4096];
// "@KKKVV" the value from place KKK on; then, for each step up by one, how far it is from the place
// before in two digits, the same distance 4 or more times in a row as DD(n).
static void px_changes(const char *label, const uint8_t *v, int n)
{
    static uint32_t last_crc;
    const uint32_t crc = px_crc(v, (unsigned)n);
    if (crc == last_crc) { data("%s: as the one before\r\n", label); return; }
    last_crc = crc;
    data("%s\r\n", label);
    int place = 0, run = 0, distance = 0;
    char text[16];
    for (int k = 0; k <= n; k++) {
        if (k && k < n && v[k] == v[k - 1]) continue;
        const int step = k && k < n && v[k] == v[k - 1] + 1 && k - place < 256 ? k - place : 0;
        if (run && step != distance) {
            for (int j = 0; run < 4 && j < run; j++) px_hex((uint32_t)distance, 2);
            if (run >= 4) { snprintf(text, sizeof text, "%02X(%d)", distance, run); px_text(text); }
            if (px_used > 100) px_flush();
            run = 0;
        }
        if (k == n) break;
        if (step) { distance = step; run++; }
        else {
            px_put('@');
            px_hex((uint32_t)k, 3);
            px_hex(v[k], 2);
            if (px_used > 100) px_flush();
        }
        place = k;
    }
    px_flush();
}
// 4096 cells of 2x2 pixels, 128 a row, each its own color (the value in every channel).
static void px_fine_cells(double first, double step)
{
    for (int from = 0; from < 4096; from += 1024) {
        raster_begin();
        for (int k = from; k < from + 1024; k++) {
            const float value = (float)(first + step * k);
            const float rgba[4] = {value, value, value, value};
            const float x = (float)(k % 128 * 2), y = (float)(k / 128 * 2);
            px_rect(x, y, x + 2, y + 2, 1, rgba, 0, 0, 0, 0);
        }
        px_draw(PX_QUADS);
    }
}
static void px_fine_read(int shift)
{
    for (int k = 0; k < 4096; k++) px_row4k[k] = (uint8_t)(px_at(k % 128 * 2 + 1, k / 128 * 2 + 1) >> shift);
    poll_pads();
}
static void px_c1_input(void)
{
    if (!px_open("px_c1_input", 0)) return;
    px_textures(-1, -1);
    // The diffuse color: k/16 of a 255th, plain; k/256 of a 255th times 16.
    for (int secondary = 0; secondary < 2; secondary++) {
        px_program(secondary ? PXP_D1V : 0);
        const uint32_t in = secondary ? PXV1 : PXV0;
        px_rgb(0, px_in(in, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(0, px_in(in | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
        px_again(1, PXSGN, 4);
        px_again(2, PXSGN, 4);
        px_show_r0(1);
        px_fine_cells(0.0, 1.0 / (16.0 * 255.0));
        px_fine_read(16);
        px_changes(secondary ? "specular k/16: rgb" : "diffuse k/16: rgb", px_row4k, 4096);
        if (!secondary) { px_fine_read(24); px_changes("diffuse k/16: a", px_row4k, 4096); }
        px_show_r0(3);
        px_fine_cells(0.0, 1.0 / (256.0 * 255.0));
        px_fine_read(16);
        px_changes(secondary ? "specular k/256 x16: rgb" : "diffuse k/256 x16: rgb", px_row4k, 4096);
        if (!secondary) { px_fine_read(24); px_changes("diffuse k/256 x16: a", px_row4k, 4096); }
        // Straight to the final combiner, as raster tests draw it.
        if (!secondary) {
            px_stages(1);
            px_final(PXV0, (uint32_t)(PXV0 | PXA) << 8);
            px_fine_cells(0.0, 1.0 / (16.0 * 255.0));
            px_fine_read(16);
            px_changes("diffuse k/16, final combiner: rgb", px_row4k, 4096);
        }
    }
    // A color interpolated across a quad: 0 to 1 in 512 pixels, and 0 to 16/255 times 16.
    px_program(0);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    for (int fine = 0; fine < 2; fine++) {
        static uint8_t row[512];
        const float a[4] = {0, 0, 0, 0}, b[4] = {fine ? 16.0f / 255.0f : 1.0f, fine ? 16.0f / 255.0f : 1.0f, 1, 1};
        px_show_r0(fine ? 3 : 1);
        raster_begin();
        px_v(0, 0, 1, a, 0, 0); px_v(512, 0, 1, b, 0, 0); px_v(512, 8, 1, b, 0, 0); px_v(0, 8, 1, a, 0, 0);
        px_draw(PX_QUADS);
        for (int x = 0; x < 512; x++) row[x] = (uint8_t)(px_at(x, 4) >> 16);
        px_changes(fine ? "gradient to 16/255 in 512 px, x16" : "gradient to 1 in 512 px", row, 512);
    }
    // A texel filtered between n/255 and (n+1)/255 (256 steps), times 16: 16 rows.
    px_textures(PXT_X, -1);
    px_tex_at(0, px_tex_p[PXT_X], 1024, 256, 256, 1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(3);
    raster_begin();
    for (int r = 0; r < 16; r++) px_rect(0, (float)r, 256, (float)r + 1, 1, px_white, (float)r + 0.5f, 8.5f, (float)r + 1.5f, 8.5f);
    px_draw(PX_QUADS);
    for (int k = 0; k < 4096; k++) px_row4k[k] = (uint8_t)(px_at(k & 255, k >> 8) >> 16);
    px_changes("texel n + k/256, x16", px_row4k, 4096);
    px_close();
}
// The final combiner: A B + (1-A) C + D, E F, the sum of R0 and V1, and alpha.
static void px_c1_final(void)
{
    if (!px_open("px_c1_final", 0)) return;
    px_textures(PXT_X, PXT_Y);
    px_rgb(0, 0, 0);
    px_alpha(0, 0, 0);
    px_stages(1);
    px_m(0x1e20, 0x40ff8033);
    px_m(0x1e24, 0x40ff8033);
    const uint32_t g = (uint32_t)(PXT0 | PXA) << 8;
    px_final(px_in(PXT0, PXT1, 0, 0), g);
    px_grid_go();
    px_channel(16); px_report_grid("f.ab", px_f_xy, 0, &px_plain, 12000);
    px_channel(24);
    unsigned off = 0;
    for (int k = 0; k < 65536; k++) off += px_got[k] != (k & 255);
    data("f.alpha off %u\r\n", off);
    px_final(px_in(PXT0, 0, PXT1, 0), g); // (1-x) y
    px_grid_go();
    px_channel(16); px_report_grid("f.1-a", px_f_lerp, 0, &px_plain, 6000);
    px_final(px_in(PXT0, PXC0, PXT1, 0), g); // x k + (1-x) y
    px_grid_go();
    px_channel(16); px_report_grid("f.lerp.255", px_f_lerp, 255, &px_plain, 6000);
    px_channel(8); px_report_grid("f.lerp.128", px_f_lerp, 128, &px_plain, 12000);
    px_channel(0); px_report_grid("f.lerp.51", px_f_lerp, 51, &px_plain, 0);
    px_final(px_in(PXT0, PXC0, 0, PXT1), g); // x k + y
    px_grid_go();
    px_channel(8); px_report_grid("f.mad.128", px_f_mad, 128, &px_plain, 6000);
    px_final(PXEF, px_in(PXT0, PXT1, PXT0 | PXA, 0)); // E F
    px_grid_go();
    px_channel(16); px_report_grid("f.ef", px_f_xy, 0, &px_plain, 6000);
    px_final(px_in(PXEF, PXC0, 0, 0), px_in(PXT0, PXT1, PXT0 | PXA, 0)); // E F k
    px_grid_go();
    px_channel(8);
    px_raw_part("f.ef*128 x4k+3 y8k+3", 3, 3, 4, 64, 32);
    // R0 = x, V1 = y: the sum register, plain, clamped and with each inverted
    px_rgb(0, px_in(PXT0, PX1, PXT1, PX1), px_out(PXR0, PXV1, 0, 0));
    for (int flags = 0; flags < 4; flags++) {
        static const uint32_t bits[4] = {0, 0x80, 0x20, 0x40};
        char name[16];
        px_final(PXSUM, g | bits[flags]);
        px_grid_go();
        px_channel(16);
        snprintf(name, sizeof name, "f.sum.%02X", (unsigned)bits[flags]);
        px_report_sum(name, flags >= 2);
        px_final(px_in(PXSUM, PXC0, 0, 0), g | bits[flags]); // half of it: is the sum above 1 kept?
        px_grid_go();
        px_channel(8);
        snprintf(name, sizeof name, "f.sum/2.%02X", (unsigned)bits[flags]);
        px_report_sum(name, flags >= 2);
    }
    px_close();
}

// ---------------------------------------------------------------- C2: the alpha test
static const int px_refs[11] = {0, 1, 2, 63, 64, 127, 128, 129, 191, 254, 255};
static void px_c2(void)
{
    static uint8_t bit[64], stored[49];
    char name[40];
    if (!px_open("px_c2", 0)) return;
    px_textures(-1, -1);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    // Alpha (ref + k/16)/255, k -24 to 24, a cell each, a row a reference.
    for (int function = 0; function < 9; function++) { // the last: the alphas written, no test
        px_clear(0, 0xffffff00, 0xf3);
        px_m(NV097_SET_ALPHA_TEST_ENABLE, function < 8);
        px_m(NV097_SET_ALPHA_FUNC, 0x200 + (uint32_t)(function & 7));
        for (int r = 0; r < 11; r++) {
            px_m(NV097_SET_ALPHA_REF, (uint32_t)px_refs[r]);
            raster_begin();
            for (int k = 0; k < 49; k++) {
                const float rgba[4] = {1, 1, 1, ((float)px_refs[r] + (float)(k - 24) / 16.0f) / 255.0f};
                px_rect((float)(k * 4), (float)(r * 4), (float)(k * 4 + 4), (float)(r * 4 + 4), 1, rgba, 0, 0, 0, 0);
            }
            px_draw(PX_QUADS);
        }
        for (int r = 0; r < 11; r++) {
            for (int k = 0; k < 49; k++) {
                bit[k] = (px_at(k * 4 + 1, r * 4 + 1) >> 16 & 255) != 0;
                stored[k] = (uint8_t)(px_at(k * 4 + 1, r * 4 + 1) >> 24);
            }
            if (function < 8) {
                snprintf(name, sizeof name, "func %d ref %d", function, px_refs[r]);
                px_bits(name, bit, 49);
            } else {
                snprintf(name, sizeof name, "alpha written ref %d", px_refs[r]);
                px_bytes(name, stored, 49);
            }
        }
    }
    // A product's alpha: does the test see the alpha that is written?
    px_textures(PXT_X, PXT_Y);
    px_alpha(0, px_in(PXT0 | PXA, PXT1 | PXA, 0, 0), px_out(PXR0, 0, 0, 0));
    px_rgb(0, px_in(PX1, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_m(NV097_SET_ALPHA_TEST_ENABLE, 0);
    px_grid_go();
    px_channel(24);
    memcpy(px_want, px_got, 65536);
    static const int refs[6] = {1, 64, 128, 200, 254, 255};
    for (int r = 0; r < 6; r++)
        for (int equal = 0; equal < 2; equal++) {
            px_clear(0, 0xffffff00, 0xf3);
            px_m(NV097_SET_ALPHA_TEST_ENABLE, 1);
            px_m(NV097_SET_ALPHA_FUNC, equal ? 0x202 : 0x206);
            px_m(NV097_SET_ALPHA_REF, (uint32_t)refs[r]);
            px_grid_go();
            px_channel(16);
            int differ = 0, passed = 0;
            for (int k = 0; k < 65536; k++) {
                const int pass = px_got[k] != 0;
                passed += pass;
                differ += pass != (equal ? px_want[k] == refs[r] : px_want[k] >= refs[r]);
            }
            data("product alpha %s %d: passed %d, not as written %d\r\n", equal ? "==" : ">=", refs[r], passed, differ);
            for (int k = 0, shown = 0; k < 65536 && shown < 12; k++) {
                const int pass = px_got[k] != 0;
                if (pass != (equal ? px_want[k] == refs[r] : px_want[k] >= refs[r])) { data("x %d y %d written %d\r\n", k & 255, k >> 8, px_want[k]); shown++; }
            }
        }
    px_m(NV097_SET_ALPHA_TEST_ENABLE, 0);
    px_close();
}

// ---------------------------------------------------------------- C3 C4: final words of 0, the registers at the start
static void px_one_quad(const float *rgba) { raster_begin(); px_rect(0, 0, 16, 16, 1, rgba, 0, 0, 16, 16); px_draw(PX_QUADS); }
static const float px_some[4] = {0.25f, 0.5f, 0.75f, 0.625f};
static void px_c3(void)
{
    static const uint32_t words[10][2] = {{0, 0}, {0, 0x1c00}, {0x0c, 0}, {0x0c, 0x1c00}, {0x0c, 0x0c00}, {0, 0x80}, {0, 0x20}, {0, 0x40}, {0x04, 0x1400}, {0x20, 0x2000}};
    uint32_t seen[20];
    if (!px_open("px_c3", 0)) return;
    px_c01(0x40c08020, 0);
    px_rgb(0, px_in(PXC0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXC0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_stages(1);
    for (int tex = 0; tex < 2; tex++) {
        px_textures(tex ? PXT_C : -1, -1);
        for (int k = 0; k < 10; k++) {
            px_clear(0x55555555, 0xffffff00, 0xf3);
            px_final(words[k][0], words[k][1]);
            px_one_quad(px_some);
            seen[tex * 10 + k] = px_at(4, 4);
        }
    }
    data_words("final words (R0 40C08020, V0 9F4080BF, T0 none then 37112233)", seen, 20);
    out("px C3 final 0: %08X", (unsigned)seen[0]);
    px_close();
}
static void px_c4(void)
{
    uint32_t seen[40];
    int n = 0;
    if (!px_open("px_c4", 0)) return;
    // No combiner output: R0, R1 as they start, with stage 0 off, a 2D texel, passed through coordinates,
    // off with the texture enabled, and only stage 1 on.
    px_rgb(0, 0, 0);
    px_alpha(0, 0, 0);
    px_rgb(1, 0, 0);
    px_alpha(1, 0, 0);
    for (int set = 0; set < 6; set++) {
        px_textures(set == 0 ? -1 : PXT_C, set == 4 ? PXT_C : -1);
        if (set == 2) px_m(NV097_SET_SHADER_STAGE_PROGRAM, 4);
        if (set == 3) px_m(NV097_SET_SHADER_STAGE_PROGRAM, 0);
        if (set == 4) px_m(NV097_SET_SHADER_STAGE_PROGRAM, 1 << 5);
        if (set == 5) px_m(NV097_SET_SHADER_STAGE_PROGRAM, 1);
        for (int reg = 0; reg < 3; reg++) {
            const uint32_t r = reg == 0 ? PXR0 : reg == 1 ? PXR1 : PXT0;
            px_stages(set == 5 ? 2 : 1);
            px_final(r, (r | PXA) << 8);
            px_clear(0x55555555, 0xffffff00, 0xf3);
            raster_begin();
            px_rect(0, 0, 16, 16, 1, px_some, 0.25f, 0.25f, 0.25f, 0.25f);
            px_draw(PX_QUADS);
            seen[n++] = px_at(4, 4);
        }
    }
    data_words("R0 R1 T0 at the start: off, 2D, pass, off+texture, stage 1 only, 2D with 2 stages", seen, (unsigned)n);
    px_close();
}

// ---------------------------------------------------------------- C5: the multiplexer
static void px_c5(void)
{
    static uint8_t bit[256];
    char name[40];
    if (!px_open("px_c5", 0)) return;
    for (int msb = 0; msb < 2; msb++)
        for (int part = 0; part < 2; part++) { // the color part, the alpha part
            // R0.a from a texel: 0 to 255
            px_textures(PXT_X, PXT_Y);
            px_c01(0xffff0000, 0x00000000);
            px_rgb(0, 0, 0);
            px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            px_rgb(1, px_in(PXC0, PX1, PXC1, PX1), px_out(0, 0, PXR0, 0) | (part ? 0 : 1u << 14));
            px_alpha(1, px_in(PXC0 | PXA, PX1A, PXC1 | PXA, PX1A), px_out(0, 0, PXR0, 0) | (part ? 1u << 14 : 0));
            px_show_r0(2u | (uint32_t)msb << 8);
            px_clear(0x55555555, 0xffffff00, 0xf3);
            px_grid_rect();
            for (int x = 0; x < 256; x++) bit[x] = (px_at(x, 2) >> (part ? 24 : 16) & 255) != 0;
            snprintf(name, sizeof name, "mux %s %s texel: AB taken", msb ? "msb" : "lsb", part ? "alpha" : "rgb");
            px_bits(name, bit, 256);
            // From a vertex color: (base + k/16)/255
            for (int set = 0; set < 3; set++) {
                const float base = set == 0 ? 126.0f : set == 1 ? 4.0f : 254.0f;
                px_textures(-1, -1);
                px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
                px_clear(0x55555555, 0xffffff00, 0xf3);
                raster_begin();
                for (int k = 0; k < 64; k++) {
                    const float rgba[4] = {1, 1, 1, (base + (float)k / 16.0f) / 255.0f};
                    px_rect((float)(k * 4), 0, (float)(k * 4 + 4), 4, 1, rgba, 0, 0, 0, 0);
                }
                px_draw(PX_QUADS);
                for (int k = 0; k < 64; k++) bit[k] = (px_at(k * 4 + 1, 1) >> (part ? 24 : 16) & 255) != 0;
                snprintf(name, sizeof name, "mux %s %s %d + k/16: AB", msb ? "msb" : "lsb", part ? "alpha" : "rgb", (int)base);
                px_bits(name, bit, 64);
            }
            // Negative: R0.a = -x
            px_textures(PXT_X, -1);
            px_alpha(0, px_in(PXT0 | PXA | PXSGNN, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            px_clear(0x55555555, 0xffffff00, 0xf3);
            px_grid_rect();
            for (int x = 0; x < 256; x++) bit[x] = (px_at(x, 2) >> (part ? 24 : 16) & 255) != 0;
            snprintf(name, sizeof name, "mux %s %s -texel: AB taken", msb ? "msb" : "lsb", part ? "alpha" : "rgb");
            px_bits(name, bit, 256);
        }
    // LSB of a product's alpha against the alpha written
    px_textures(PXT_X, PXT_Y);
    px_c01(0xffff0000, 0x00000000);
    px_rgb(0, 0, 0);
    px_alpha(0, px_in(PXT0 | PXA, PXT1 | PXA, 0, 0), px_out(PXR0, 0, 0, 0));
    px_rgb(1, px_in(PXC0, PX1, PXC1, PX1), px_out(0, 0, PXR0, 0) | 1u << 14);
    px_alpha(1, px_in(PXR0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    for (int msb = 0; msb < 2; msb++) {
        px_show_r0(2u | (uint32_t)msb << 8);
        px_grid_go();
        unsigned count[4] = {0, 0, 0, 0};
        for (int k = 0; k < 65536; k++) {
            const unsigned a = px_pix[k] >> 24, low = msb ? a >> 7 : a & 1;
            count[low * 2 + ((px_pix[k] >> 16 & 255) != 0)]++;
        }
        data("product %s: bit 0 CD %u AB %u, bit 1 CD %u AB %u\r\n", msb ? "msb" : "lsb", count[0], count[1], count[2], count[3]);
    }
    px_close();
}

// ---------------------------------------------------------------- C6: negative inputs, registers past 1
static void px_c6(void)
{
    static const uint32_t maps[8] = {0, PXINV, PXEXP, PXEXPN, PXHB, PXHBN, PXSGN, PXSGNN};
    static uint8_t row[512];
    char name[40];
    if (!px_open("px_c6", 0)) return;
    px_textures(PXT_X, -1);
    for (int m = 0; m < 8; m++)
        for (int negative = 0; negative < 2; negative++) {
            px_rgb(0, px_in(PXT0 | PXSGNN, PX1, 0, 0), px_out(PXR0, 0, 0, 0)); // R0 = -x
            px_alpha(0, px_in(PXT0 | PXA | PXSGNN, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            px_rgb(1, px_in(PXR0 | maps[m], PX1, 0, 0), px_out(PXR0, 0, 0, 0));
            px_alpha(1, px_in(PXR0 | PXA | maps[m], PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            px_again(2, negative ? PXSGNN : PXSGN, 0);
            px_show_r0(3);
            px_grid_rect();
            for (int x = 0; x < 256; x++) { row[x] = (uint8_t)(px_at(x, 3) >> 16); row[256 + x] = (uint8_t)(px_at(x, 3) >> 24); }
            const int same = !memcmp(row, row + 256, 256);
            snprintf(name, sizeof name, "R0=-x map%d%s%s", m, negative ? " neg" : " pos", same ? "" : " rgb a");
            px_bytes(name, row, same ? 256 : 512);
        }
    // x + x written to R0, then halved: does a register hold more than 1? Then -x - x.
    for (int negative = 0; negative < 2; negative++) {
        const uint32_t in = negative ? PXT0 | PXSGNN : PXT0, ina = in | PXA;
        px_rgb(0, px_in(in, PX1, in, PX1), px_out(0, 0, PXR0, 0));
        px_alpha(0, px_in(ina, PX1A, ina, PX1A), px_out(0, 0, PXR0, 0));
        px_again(1, negative ? PXSGNN : PXSGN, 6);
        px_show_r0(2);
        px_grid_rect();
        for (int x = 0; x < 256; x++) { row[x] = (uint8_t)(px_at(x, 3) >> 16); row[256 + x] = (uint8_t)(px_at(x, 3) >> 24); }
        px_bytes(negative ? "(-x-x)/2 negated rgb a" : "(x+x)/2 rgb a", row, 512);
    }
    // A final combiner input below 0: D = R0 = -x plain, and A of A B + (1-A) C
    px_rgb(0, px_in(PXT0 | PXSGNN, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_stages(1);
    px_m(0x1e20, 0xffffffff);
    px_final(px_in(PXR0, PXC0, PXC0, 0), 0x1c00);
    px_grid_rect();
    for (int x = 0; x < 256; x++) row[x] = (uint8_t)(px_at(x, 3) >> 16);
    px_bytes("final A=-x: A+(1-A)", row, 256);
    px_final(px_in(PXR0, 0, PXC0, 0), 0x1c00);
    px_grid_rect();
    for (int x = 0; x < 256; x++) row[x] = (uint8_t)(px_at(x, 3) >> 16);
    px_bytes("final A=-x: 1-A", row, 256);
    px_close();
}

// ---------------------------------------------------------------- C7: outputs to one register, dot's alpha, blue to alpha
static void px_c7(void)
{
    uint32_t seen[24];
    int n = 0;
    if (!px_open("px_c7", 0)) return;
    px_textures(-1, -1);
    px_c01(0x40404040, 0x80808080);
    // AB = .25, CD = .5, the sum .75 into one register: all three, AB+CD, AB+sum, CD+sum
    for (int set = 0; set < 4; set++) {
        const uint32_t ab = set != 3 ? PXR0 : 0, cd = set != 2 ? PXR0 : 0, sum = set != 1 ? PXR0 : 0;
        px_rgb(0, px_in(PXC0, PX1, PXC1, PX1), px_out(ab, cd, sum, 0));
        px_alpha(0, px_in(PXC0 | PXA, PX1A, PXC1 | PXA, PX1A), px_out(ab, cd, sum, 0));
        px_show_r0(1);
        px_clear(0x55555555, 0xffffff00, 0xf3);
        px_one_quad(px_some);
        seen[n++] = px_at(4, 4);
    }
    data_words("one register: all, AB CD, AB sum, CD sum (AB 40, CD 80, sum C0)", seen, (unsigned)n);
    // Dot products (C0 = 30,20,10 with C1 = white) and the alpha they leave; blue to alpha, for AB and CD.
    n = 0;
    px_c01(0x60302010, 0xffffffff);
    for (int set = 0; set < 10; set++) {
        uint32_t to = 0;
        uint32_t ato = px_out(0, 0, 0, 0);
        uint32_t in = px_in(PXC0, PXC1, 0, 0);
        switch (set) {
            case 0: to = px_out(PXR0, 0, 0, 0); break;                         // a product
            case 1: to = px_out(PXR0, 0, 0, 0) | 1 << 13; break;               // the dot product: .376
            case 2: to = px_out(PXR0, 0, 0, 0) | 1 << 13 | 1 << 19; break;     // and its blue to alpha
            case 3: to = px_out(PXR0, 0, 0, 0) | 1 << 19; break;               // a product's blue to alpha
            case 4: to = px_out(PXR0, 0, 0, 0) | 1 << 19; ato = px_out(PXR0, 0, 0, 0); break; // and the alpha part to the same
            case 5: to = px_out(0, PXR0, 0, 0) | 1 << 18; in = px_in(0, 0, PXC0, PXC1); break;
            case 6: to = px_out(0, PXR0, 0, 0) | 1 << 12; in = px_in(0, 0, PXC0, PXC1); break;
            case 7: to = px_out(0, PXR0, 0, 0) | 1 << 12 | 1 << 18; in = px_in(0, 0, PXC0, PXC1); break;
            case 8: to = px_out(PXR0, PXR1, 0, 0) | 1 << 13 | 1 << 12; in = px_in(PXC0, PXC1, PXC0, PXC0); break;
            default: to = px_out(PXR0, 0, 0, 2) | 1 << 13 | 1 << 19; break;    // doubled
        }
        px_rgb(0, in, to);
        px_alpha(0, px_in(PXC0 | PXA, PX1A, 0, 0), ato); // alpha .376 if written
        px_show_r0(1);
        px_clear(0x55555555, 0xffffff00, 0xf3);
        px_one_quad(px_some);
        seen[n++] = px_at(4, 4);
        if (set == 8) {
            px_final(PXR1, (uint32_t)(PXR1 | PXA) << 8);
            px_one_quad(px_some);
            seen[n++] = px_at(4, 4);
        }
    }
    data_words("dot and blue to alpha, 11 cases", seen, (unsigned)n);
    px_close();
}
// C8: what every register reads as in a general stage and in the final combiner, its color and its alpha.
static void px_c8(void)
{
    uint32_t seen[128];
    int n = 0;
    if (!px_open("px_c8", 0)) return;
    px_program(0);
    px_const(0, 0.1f, 0.2f, 0.3f, 0.4f); // D1
    px_const(4, 0.5f, 0.5f, 0.5f, 0.5f); // fog distance
    px_textures(PXT_C, -1);
    px_c01(0x40c08020, 0x11335577);
    px_m(0x1e20, 0x21436587);
    px_m(0x1e24, 0x12345678);
    px_m(0x02a8, 0x80706050); // fog color
    px_m(0x029c, 0x2601);     // linear
    px_mf(0x09c0, 1.0f);      // its parameters
    px_mf(0x09c4, 1.0f);
    px_mf(0x09c8, 0.0f);
    for (int fog = 0; fog < 2; fog++) {
        px_m(0x02a4, (uint32_t)fog);
        for (int at = 0; at < 2; at++) // a general stage, the final combiner
            for (uint32_t reg = 0; reg < 16; reg++) {
                px_rgb(0, px_in(PXC1, PX1, 0, 0), px_out(PXR1, 0, 0, 0)); // R1 = C1
                px_alpha(0, px_in(PXC1 | PXA, PX1A, 0, 0), px_out(PXR1, 0, 0, 0));
                px_rgb(1, 0, 0);
                px_alpha(1, 0, 0);
                if (at == 0) {
                    px_rgb(1, px_in(reg, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
                    px_alpha(1, px_in(reg | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
                    px_show_r0(2);
                } else {
                    px_stages(2);
                    px_final(reg, px_in(PXC0, PXC1, reg | PXA, 0));
                }
                px_clear(0x55555555, 0xffffff00, 0xf3);
                px_one_quad(px_some);
                if (n < 128) seen[n++] = px_at(4, 4);
            }
    }
    data_words("registers 0-15: fog off general, final; fog on general, final", seen, (unsigned)n);
    // Alpha read as a color: register 3 (fog) with its alpha bit, general and final
    n = 0;
    for (int at = 0; at < 2; at++)
        for (uint32_t reg = 0; reg < 16; reg++) {
            if (at == 0) {
                px_rgb(1, px_in(reg | PXA, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
                px_alpha(1, px_in(reg, PX1A, 0, 0), px_out(PXR0, 0, 0, 0)); // the alpha part's blue
                px_show_r0(2);
            } else {
                px_rgb(1, 0, 0);
                px_alpha(1, 0, 0);
                px_stages(2);
                px_final(reg | PXA, px_in(PXC0, PXC1, reg, 0));
            }
            px_clear(0x55555555, 0xffffff00, 0xf3);
            px_one_quad(px_some);
            seen[n++] = px_at(4, 4);
        }
    data_words("registers 0-15, alpha to color and blue to alpha: general, final", seen, (unsigned)n);
    px_m(0x02a4, 0);
    px_close();
}

// ---------------------------------------------------------------- R1 R11: blending
typedef struct { const char *name; uint32_t sfactor, dfactor, equation; int source; uint32_t k, color; int channels; } px_blending;
static const px_blending *px_case;
// source 0: rgb k, alpha x. 1: rgb x, alpha x. 2: rgb x, alpha k's. The target is y in every channel.
static void px_f_blend(int x, int y, int k, px_terms *t) // k: the channel, 0 blue to 3 alpha
{
    const int kc = (int)(px_case->k >> (k * 8) & 255), bc = (int)(px_case->color >> (k * 8) & 255);
    const int sa = px_case->source == 2 ? (int)(px_case->k >> 24) : x, s = k == 3 ? sa : px_case->source == 0 ? kc : x;
    t->s1 = s;
    t->s2 = y;
    t->sub = px_case->equation == 0x800a ? 1 : px_case->equation == 0x800b ? 2 : 0;
    for (int side = 0; side < 2; side++) {
        const uint32_t code = side ? px_case->dfactor : px_case->sfactor;
        int f = 0, n = 0;
        switch (code) {
            case 0: break;
            case 1: n = 1; break;
            case 0x300: case 0x301: f = s; n = (int)(code & 1); break;
            case 0x302: case 0x303: f = sa; n = (int)(code & 1); break;
            case 0x304: case 0x305: case 0x306: case 0x307: f = y; n = (int)(code & 1); break;
            case 0x308: f = k == 3 ? 0 : sa < 255 - y ? sa : 255 - y; n = k == 3; break;
            case 0x8001: f = bc; break;
            case 0x8002: f = bc; n = 1; break;
            case 0x8003: f = (int)(px_case->color >> 24); break;
            default: f = (int)(px_case->color >> 24); n = 1; break;
        }
        if (side) { t->f2 = f; t->n2 = n; } else { t->f1 = f; t->n1 = n; }
    }
}
static void px_background(int which) // the grid's texture as the target
{
    px_m(NV097_SET_BLEND_ENABLE, 0);
    px_textures(which, -1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    px_grid_rect();
}
static void px_source(int source, uint32_t k)
{
    px_textures(PXT_X, -1);
    px_c01(k, 0);
    px_rgb(0, px_in(source == 0 ? PXC0 : PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in((source == 2 ? PXC0 : PXT0) | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
}
static void px_run_blend(const px_blending *c)
{
    px_case = c;
    px_background(PXT_Y);
    px_source(c->source, c->k);
    px_blend(c->sfactor, c->dfactor, c->equation, c->color);
    px_grid_go();
    px_m(NV097_SET_BLEND_ENABLE, 0);
}
static void px_r1(void)
{
    // channels: 1 blue, 2 green, 4 red, 8 alpha; 16 and up: the same, counts alone
    static const px_blending cases[] = {
        {"sa isa", 0x302, 0x303, 0x8006, 0, 0x00ff8033, 0, 4 | 2 | 1 | 8},
        {"sa isa b", 0x302, 0x303, 0x8006, 0, 0x000001fe, 0, 4 | 2 << 4 | 1 << 4},
        {"sa one", 0x302, 1, 0x8006, 0, 0x00ff8033, 0, 2 | 4 << 4 | 1 << 4},
        {"dc zero", 0x306, 0, 0x8006, 1, 0, 0, 4 | 8},
        {"zero sc", 0, 0x300, 0x8006, 1, 0, 0, 4},
        {"idc one", 0x307, 1, 0x8006, 1, 0, 0, 4},
        {"dc sc", 0x306, 0x300, 0x8006, 1, 0, 0, 4},
        {"cc icc", 0x8001, 0x8002, 0x8006, 1, 0, 0x40ff8033, 2 | 1 | 4 << 4 | 8 << 4},
        {"ca ica", 0x8003, 0x8004, 0x8006, 1, 0, 0x64ff8033, 4},
        {"sas one", 0x308, 1, 0x8006, 0, 0x00ff8033, 0, 4 | 8 | 1 << 4},
        {"da ida", 0x304, 0x305, 0x8006, 1, 0, 0, 4},
        {"one isa", 1, 0x303, 0x8006, 0, 0x00ff8033, 0, 4 << 4 | 2 | 1 << 4},
        {"sa isa sub", 0x302, 0x303, 0x800a, 0, 0x00ff8033, 0, 4 | 2 << 4},
        {"sa isa rsub", 0x302, 0x303, 0x800b, 0, 0x00ff8033, 0, 4 | 2 << 4},
    };
    static const char *const letters[4] = {"b", "g", "r", "a"};
    char name[24];
    int total = 0, most = 0;
    if (!px_open("px_r1", 0)) return;
    px_chars_left = 60000;
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        px_run_blend(&cases[c]);
        for (int channel = 3; channel >= 0; channel--) {
            const int full = cases[c].channels >> channel & 1;
            if (!full && !(cases[c].channels >> (channel + 4) & 1)) continue;
            px_channel(channel * 8);
            snprintf(name, sizeof name, "%s.%s", cases[c].name, letters[channel]);
            const int left = px_report_grid(name, px_f_blend, channel, &px_plain, full ? (c == 0 && channel == 2 ? 24000 : 5000) : 0);
            total += left;
            if (left > most) most = left;
        }
    }
    out("px R1 blends: worst %d, all %d off the closest rules", most, total);
    // Sums and differences with no product: the value of each x + y, x - y.
    static const uint32_t equations[3] = {0x8006, 0x800a, 0x800b};
    for (int k = 0; k < 3; k++) {
        const px_blending c = {"", 1, 1, equations[k], 1, 0, 0, 0};
        px_run_blend(&c);
        px_channel(16);
        snprintf(name, sizeof name, "one one %04X", (unsigned)equations[k]);
        px_report_sum(name, k != 0);
    }
    // Does the source bring more than 8 bits? (100 + f/4)/255 + y (1-x): the cells that change from f = 0.
    px_textures(PXT_X, -1);
    for (int f = 0; f < 5; f++) {
        const float v = (100.0f + (float)f / 4.0f) / 255.0f, rgba[4] = {v, v, v, 1};
        px_background(PXT_Y);
        px_textures(PXT_X, -1);
        px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
        px_show_r0(1);
        px_blend(1, 0x303, 0x8006, 0);
        raster_begin();
        px_rect(0, 0, 256, 256, 1, rgba, 0, 0, 256, 256);
        px_draw(PX_QUADS);
        px_read();
        px_channel(16);
        if (f == 0) memcpy(px_want, px_got, 65536);
        unsigned up = 0, same = 0, other = 0;
        for (int k = 0; k < 65536; k++) {
            if (px_got[k] == px_want[k]) same++;
            else if (px_got[k] == px_want[k] + 1) up++;
            else other++;
        }
        data("source 100 + %d/4: same %u, one more %u, other %u, crc %08X\r\n", f, same, up, other, (unsigned)px_crc(px_got, 65536));
    }
    px_m(NV097_SET_BLEND_ENABLE, 0);
    px_close();
}
// The same blend many times over: what stays of a target of x, a row an alpha, source (255, 0, 128).
static void px_r1_drift(void)
{
    static const uint8_t alphas[6] = {1, 16, 127, 254, 64, 128};
    static uint8_t row[256];
    char name[40];
    if (!px_open("px_r1_drift", 0)) return;
    px_background(PXT_X);
    px_textures(-1, -1);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_blend(0x302, 0x303, 0x8006, 0);
    raster_begin();
    for (int times = 0; times < 64; times++)
        for (int k = 0; k < 6; k++) {
            const float rgba[4] = {1.0f, 0.0f, 128.0f / 255.0f, (float)alphas[k] / 255.0f};
            if (k < 4 || times < 8) px_rect(0, (float)(k * 2), 256, (float)(k * 2 + 2), 1, rgba, 0, 0, 0, 0);
        }
    px_draw(PX_QUADS);
    for (int k = 0; k < 6; k++)
        for (int c = 0; c < 3; c++) {
            for (int x = 0; x < 256; x++) row[x] = (uint8_t)(px_at(x, k * 2) >> (16 - c * 8));
            snprintf(name, sizeof name, "alpha %d, %d times, source %d", alphas[k], k < 4 ? 64 : 8, c == 0 ? 255 : c == 1 ? 0 : 128);
            px_bytes(name, row, 256);
        }
    px_m(NV097_SET_BLEND_ENABLE, 0);
    px_close();
}
static void px_r11(void)
{
    static const px_blending cases[] = {
        {"min one one", 1, 1, 0x8007, 1, 0, 0, 4}, {"max one one", 1, 1, 0x8008, 1, 0, 0, 4},
        {"min sa isa", 0x302, 0x303, 0x8007, 2, 0x80000000, 0, 4}, {"max sa isa", 0x302, 0x303, 0x8008, 2, 0x80000000, 0, 4},
        {"max zero zero", 0, 0, 0x8008, 1, 0, 0, 4},
        {"F006 one one", 1, 1, 0xf006, 1, 0, 0, 4}, {"F005 one one", 1, 1, 0xf005, 1, 0, 0, 4},
        {"F006 sa isa", 0x302, 0x303, 0xf006, 2, 0x80000000, 0, 4}, {"F005 sa isa", 0x302, 0x303, 0xf005, 2, 0x80000000, 0, 4},
        {"F006 sa one", 0x302, 1, 0xf006, 2, 0x40000000, 0, 4},
    };
    char name[32];
    if (!px_open("px_r11", 0)) return;
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        px_run_blend(&cases[c]);
        px_channel(16);
        data("%s crc %08X\r\n", cases[c].name, (unsigned)px_crc(px_got, 65536));
        if (cases[c].equation == 0x8007 || cases[c].equation == 0x8008) {
            unsigned plain = 0, factored = 0;
            const int low = cases[c].equation == 0x8007;
            for (int k = 0; k < 65536; k++) {
                const int x = k & 255, y = k >> 8;
                px_terms t = {0, 0, 0, 0, 0, 0, 0, 0};
                px_f_blend(x, y, 2, &t);
                const int a = px_div(t.s1 * (t.n1 ? 255 - t.f1 : t.f1), 255, 1), b = px_div(t.s2 * (t.n2 ? 255 - t.f2 : t.f2), 255, 1);
                plain += px_got[k] != (low == (x < y) ? x : y);
                factored += px_got[k] != (low == (a < b) ? a : b);
            }
            data("off min/max of the colors %u, of the products %u\r\n", plain, factored);
            px_raw_part(cases[c].name, 7, 7, 16, 16, 16);
        } else if (cases[c].sfactor == 1) px_report_sum(cases[c].name, cases[c].equation == 0xf005);
        else {
            snprintf(name, sizeof name, "%s x8k+3 y8k+3", cases[c].name);
            px_raw_part(name, 3, 3, 8, 32, 32);
        }
    }
    px_close();
}

// ---------------------------------------------------------------- R2: 16-bit targets
static void px_seeded(void) // after the CPU wrote the color surface: the surface named again, nothing of it left in the GPU
{
    __asm__ __volatile__("sfence");
    px_m(NV097_SET_SURFACE_COLOR_OFFSET, raster_color_p);
    px_idle();
}
// The smallest input (of n) whose output reaches each value 1 to most, a value a byte; inputs whose
// output is not the number of those reached.
static unsigned px_steps(const uint8_t *value, int n, int most, uint8_t *to)
{
    unsigned broken = 0;
    for (int v = 1; v <= most; v++) {
        int k = 0;
        while (k < n && value[k] < v) k++;
        to[v - 1] = (uint8_t)(k < 255 ? k : 255);
    }
    for (int k = 0; k < n; k++) {
        int reached = 0;
        for (int v = 1; v <= most; v++) reached += value[k] >= v;
        int counted = 0;
        for (int v = 1; v <= most; v++) counted += to[v - 1] <= k;
        broken += counted != reached && k < 255;
    }
    return broken;
}
static int px_field(uint32_t word, int format, int channel) // 0 red, 1 green, 2 blue
{
    if (format == 3) return channel == 0 ? (int)(word >> 11) : channel == 1 ? (int)(word >> 5 & 63) : (int)(word & 31);
    return channel == 0 ? (int)(word >> 10 & 31) : channel == 1 ? (int)(word >> 5 & 31) : (int)(word & 31);
}
static void px_format16(int format)
{
    px_idle();
    px_m(NV097_SET_SURFACE_FORMAT, 0x110u | (uint32_t)format);
}
static void px_r2(void)
{
    static uint8_t value[256], words[512], steps[64 * 63];
    char name[80];
    if (!px_open("px_r2", 1)) return;
    px_textures(PXT_X, -1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    // Undithered: a texel x in every channel, 256 words; then a vertex color in 4096 steps.
    for (int format = 1; format <= 3; format++) {
        px_format16(format);
        px_m(NV097_SET_DITHER_ENABLE, 0);
        px_textures(PXT_X, -1);
        px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
        px_grid_rect();
        for (int x = 0; x < 256; x++) { const uint32_t w = px_at16(x, 6); words[x * 2] = (uint8_t)(w >> 8); words[x * 2 + 1] = (uint8_t)w; }
        snprintf(name, sizeof name, "format %d plain words", format);
        px_bytes(name, words, 512);
        if (format == 2) continue;
        px_textures(-1, -1);
        px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_fine_cells(0.0, 1.0 / 4096.0);
        for (int c = 0; c < 2; c++) {
            for (int k = 0; k < 4096; k++) px_row4k[k] = (uint8_t)px_field(px_at16(k % 128 * 2 + 1, k / 128 * 2 + 1), format, c);
            snprintf(name, sizeof name, "format %d plain, vertex k/4096, %s", format, c ? "green" : "red");
            px_changes(name, px_row4k, 4096);
        }
    }
    // Dithered: 8x8 pixels a value; per place in the pattern, the values the output rises at.
    for (int format = 1; format <= 3; format += 2) {
        px_format16(format);
        px_m(NV097_SET_DITHER_ENABLE, 1);
        px_textures(PXT_X, -1);
        px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        raster_begin();
        for (int r = 0; r < 4; r++) px_rect(0, (float)(r * 8), 640, (float)(r * 8 + 8), 1, px_white, (float)(r * 80), 2.5f, (float)(r * 80 + 80), 2.5f);
        px_draw(PX_QUADS);
        unsigned off4 = 0, off2 = 0;
        for (int v = 0; v < 256; v++)
            for (int j = 0; j < 8; j++)
                for (int i = 0; i < 8; i++) {
                    const int x = v % 80 * 8, y = v / 80 * 8;
                    off4 += px_at16(x + i, y + j) != px_at16(x + (i & 3), y + (j & 3));
                    off2 += px_at16(x + i, y + j) != px_at16(x + (i & 1), y + (j & 1));
                }
        data("format %d dithered: off a 4x4 pattern %u, a 2x2 pattern %u\r\n", format, off4, off2);
        for (int c = 0; c < 3; c++) {
            const int most = format == 3 && c == 1 ? 63 : 31;
            const int size = off4 && c == 0 ? 8 : 4;
            unsigned broken = 0;
            int n = 0;
            for (int j = 0; j < size; j++)
                for (int i = 0; i < size; i++) {
                    for (int v = 0; v < 256; v++) value[v] = (uint8_t)px_field(px_at16(v % 80 * 8 + i, v / 80 * 8 + j), format, c);
                    if (n + most > (int)sizeof steps) break;
                    broken += px_steps(value, 256, most, steps + n);
                    n += most;
                }
            snprintf(name, sizeof name, "format %d dithered %s, %d places, broken %u", format, c == 0 ? "red" : c == 1 ? "green" : "blue", size * size, broken);
            px_bytes(name, steps, n);
        }
        // A vertex color in eighths of a step: does the dither see more than 8 bits?
        if (format != 3) continue;
        px_textures(-1, -1);
        px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        raster_begin();
        for (int k = 0; k < 64; k++) {
            const float v = (100.0f + (float)k / 8.0f) / 255.0f, rgba[4] = {v, v, v, 1};
            px_rect((float)(k % 32 * 8), (float)(k / 32 * 8), (float)(k % 32 * 8 + 8), (float)(k / 32 * 8 + 8), 1, rgba, 0, 0, 0, 0);
        }
        px_draw(PX_QUADS);
        static uint8_t sum[64];
        for (int k = 0; k < 64; k++) {
            unsigned total = 0;
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) total += (unsigned)px_field(px_at16(k % 32 * 8 + i, k / 32 * 8 + j), 3, 0) - 10;
            sum[k] = (uint8_t)total;
        }
        px_bytes("565 dithered (100 + k/8)/255: red over 10, summed over 16 places", sum, 64);
        // The same added to black, and at twice the value with half alpha over black: is the blend's result dithered?
        for (int half = 0; half < 2; half++) {
            px_clear(0, 0xffff, 0xf3);
            if (half) px_blend(0x302, 0x303, 0x8006, 0); else px_blend(1, 1, 0x8006, 0);
            px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            raster_begin();
            for (int k = 0; k < 64; k++) {
                const float v = (100.0f + (float)k / 8.0f) * (half ? 2.0f : 1.0f) / 255.0f, rgba[4] = {v, v, v, half ? 0.5f : 1.0f};
                px_rect((float)(k % 32 * 8), (float)(k / 32 * 8), (float)(k % 32 * 8 + 8), (float)(k / 32 * 8 + 8), 1, rgba, 0, 0, 0, 0);
            }
            px_draw(PX_QUADS);
            px_m(NV097_SET_BLEND_ENABLE, 0);
            for (int k = 0; k < 64; k++) {
                unsigned total = 0;
                for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) total += (unsigned)px_field(px_at16(k % 32 * 8 + i, k / 32 * 8 + j), 3, 0) - 10;
                sum[k] = (uint8_t)total;
            }
            px_bytes(half ? "  twice it, blended sa isa at .5 over black" : "  added to black", sum, 64);
        }
    }
    // Blends on R5G6B5: the target (d, d, d) by the CPU, rows d; source x added; the places red and green rise at.
    px_format16(3);
    px_m(NV097_SET_DITHER_ENABLE, 0);
    px_idle();
    for (int d = 0; d < 64; d++)
        for (int x = 0; x < 256; x++)
            ((volatile uint16_t *)raster_color)[d * SURFACE_W + x] = (uint16_t)((d & 31) << 11 | d << 5 | (d & 31));
    px_seeded();
    px_textures(PXT_X, -1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    px_blend(1, 1, 0x8006, 0);
    raster_begin();
    px_rect(0, 0, 256, 64, 1, px_white, 0, 0, 256, 64);
    px_draw(PX_QUADS);
    for (int c = 0; c < 2; c++) {
        const int most = c ? 63 : 31;
        unsigned broken = 0;
        int n = 0;
        for (int d = 0; d <= most; d++) {
            for (int x = 0; x < 256; x++) value[x] = (uint8_t)px_field(px_at16(x, d), 3, c);
            steps[n] = value[0];
            uint8_t all[64];
            broken += px_steps(value, 256, most, all);
            for (int v = value[0]; v < most; v++) steps[n + 1 + v - value[0]] = all[v];
            n += 1 + most - (value[0] < most ? value[0] : most);
        }
        snprintf(name, sizeof name, "565 target d + x, %s: first, then steps; broken %u", c ? "green" : "red", broken);
        px_bytes(name, steps, n);
    }
    // And under a black quad of alpha x
    px_idle();
    for (int d = 0; d < 64; d++)
        for (int x = 0; x < 256; x++)
            ((volatile uint16_t *)raster_color)[d * SURFACE_W + x] = (uint16_t)((d & 31) << 11 | d << 5 | (d & 31));
    px_seeded();
    px_rgb(0, px_in(PX0, PX0, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_blend(0x302, 0x303, 0x8006, 0);
    raster_begin();
    px_rect(0, 0, 256, 64, 1, px_white, 0, 0, 256, 64);
    px_draw(PX_QUADS);
    for (int k = 0; k < 4; k++) {
        const int d = k == 0 ? 31 : k == 1 ? 16 : k == 2 ? 7 : 63;
        for (int x = 0; x < 256; x++) value[x] = (uint8_t)px_field(px_at16(x, d), 3, k == 3);
        snprintf(name, sizeof name, "565 %s %d under black alpha x", k == 3 ? "green" : "red", d);
        px_bytes(name, value, 256);
    }
    px_m(NV097_SET_BLEND_ENABLE, 0);
    px_close();
    // Dithering on a 32-bit target
    if (!px_open("px_r2_32", 0)) return;
    px_textures(-1, -1);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    px_m(NV097_SET_DITHER_ENABLE, 1);
    raster_begin();
    for (int k = 0; k < 32; k++) {
        const float v = (100.0f + (float)k / 16.0f) / 255.0f, rgba[4] = {v, v, v, v};
        px_rect((float)(k * 8), 0, (float)(k * 8 + 8), 8, 1, rgba, 0, 0, 0, 0);
    }
    px_draw(PX_QUADS);
    for (int c = 0; c < 2; c++) {
        static uint8_t cells[32 * 16];
        for (int k = 0; k < 32; k++)
            for (int j = 0; j < 16; j++) cells[k * 16 + j] = (uint8_t)(px_at(k * 8 + (j & 3), j >> 2) >> (c ? 24 : 16));
        px_bytes(c ? "8888 dither on, (100 + k/16)/255: alpha, 16 places a step" : "8888 dither on, (100 + k/16)/255: red, 16 places a step", cells, 32 * 16);
    }
    px_m(NV097_SET_DITHER_ENABLE, 0);
    px_close();
}

// ---------------------------------------------------------------- R3 R9: targets without alpha, the spare bits
static void px_format(int format, int aa)
{
    px_idle();
    if (px_dead()) return;
    const int two = format <= 3;
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, (two ? 0x110u : 0x120u) | (uint32_t)format | (uint32_t)aa << 12);
    p = pb_push1(p, NV097_SET_SURFACE_PITCH, (uint32_t)(SURFACE_W * (two ? 2 : 4)) * 0x10001u);
    pb_end(p);
}
static uint32_t px_word(int format, int x, int y) { return format <= 3 ? px_at16(x, y) : px_at(x, y); }
static void px_r3(void)
{
    static const uint8_t spare[16] = {0x00, 0x01, 0x20, 0x3f, 0x40, 0x41, 0x60, 0x7e, 0x7f, 0x80, 0x81, 0xa0, 0xc0, 0xe0, 0xfe, 0xff};
    uint32_t seen[16];
    char name[40];
    if (!px_open("px_r3", 0)) return;
    px_textures(-1, -1);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int format = 1; format <= 8; format++) {
        px_format(format, 0);
        px_idle();
        for (int y = 0; y < 4; y++)
            for (int k = 0; k < 16; k++) {
                if (format <= 3) ((volatile uint16_t *)raster_color)[y * SURFACE_W + k] = (uint16_t)((k & 1) << 15 | 0x1084 * (k >> 1 & 3));
                else ((volatile uint32_t *)raster_color)[y * SURFACE_W + k] = (uint32_t)spare[k] << 24 | 0x202020;
            }
        px_seeded();
        // Row 0: white times the target's alpha. Row 1: times one minus it. Row 2: the target's color kept by its
        // alpha (source black). Row 3: alpha a third written first, then white times the target's alpha.
        px_m(NV097_SET_BLEND_ENABLE, 0);
        const float third[4] = {0.125f, 0.125f, 0.125f, 1.0f / 3.0f}, black[4] = {0, 0, 0, 0.75f};
        raster_begin(); px_rect(0, 3, 16, 4, 1, third, 0, 0, 0, 0); px_draw(PX_QUADS);
        for (int k = 0; k < 16; k++) seen[k] = px_word(format, k, 3);
        px_blend(0x304, 0, 0x8006, 0);
        raster_begin(); px_rect(0, 0, 16, 1, 1, px_white, 0, 0, 0, 0); px_rect(0, 3, 16, 4, 1, px_white, 0, 0, 0, 0); px_draw(PX_QUADS);
        px_blend(0x305, 0, 0x8006, 0);
        raster_begin(); px_rect(0, 1, 16, 2, 1, px_white, 0, 0, 0, 0); px_draw(PX_QUADS);
        px_blend(0, 0x304, 0x8006, 0);
        raster_begin(); px_rect(0, 2, 16, 3, 1, black, 0, 0, 0, 0); px_draw(PX_QUADS);
        px_m(NV097_SET_BLEND_ENABLE, 0);
        data("format %d written alpha a third: %08X\r\n", format, (unsigned)seen[4]);
        for (int y = 0; y < 4; y++) {
            for (int k = 0; k < 16; k++) seen[k] = px_word(format, k, y);
            snprintf(name, sizeof name, "format %d row %d", format, y);
            data_words(name, seen, y == 3 ? 2 : 16);
        }
    }
    px_close();
}
static void px_r9(void)
{
    static uint8_t top[256];
    uint32_t seen[8];
    char name[40];
    if (!px_open("px_r9", 0)) return;
    px_textures(PXT_X, -1);
    px_rgb(0, px_in(PX1, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int format = 1; format <= 8; format++) {
        if (format == 3) continue;
        px_format(format, 0);
        px_grid_rect();
        for (int x = 0; x < 256; x++) top[x] = (uint8_t)(format <= 3 ? px_at16(x, 3) >> 8 : px_at(x, 3) >> 24);
        snprintf(name, sizeof name, "format %d top byte, alpha x", format);
        px_bytes(name, top, 256);
        // A draw that writes color alone, one that writes alpha alone, over 5A....
        px_idle();
        for (int k = 0; k < 8; k++) {
            if (format <= 3) ((volatile uint16_t *)raster_color)[k] = 0x5a5a;
            else ((volatile uint32_t *)raster_color)[k] = 0x5a5a5a5a;
        }
        px_seeded();
        px_m(NV097_SET_COLOR_MASK, 0x00010101);
        raster_begin(); px_rect(0, 0, 2, 1, 1, px_white, 128.5f, 0.5f, 128.5f, 0.5f); px_draw(PX_QUADS);
        px_m(NV097_SET_COLOR_MASK, 0x01000000);
        raster_begin(); px_rect(2, 0, 4, 1, 1, px_white, 128.5f, 0.5f, 128.5f, 0.5f); px_draw(PX_QUADS);
        px_m(NV097_SET_COLOR_MASK, 0x00010000);
        raster_begin(); px_rect(4, 0, 6, 1, 1, px_white, 128.5f, 0.5f, 128.5f, 0.5f); px_draw(PX_QUADS);
        px_m(NV097_SET_COLOR_MASK, 0x01010101);
        for (int k = 0; k < 4; k++) seen[k] = px_word(format, k * 2, 0);
        snprintf(name, sizeof name, "format %d masks rgb, a, r, untouched", format);
        data_words(name, seen, 4);
    }
    px_close();
}

// ---------------------------------------------------------------- bl_x8: destination alpha on a target without alpha
// Each case fills the target with 80h gray and the byte above it 00h or FFh from the CPU, then draws a 40h gray
// square, sfactor SRC_ALPHA, dfactor DST_ALPHA or ONE_MINUS_DST_ALPHA. Reading the stored byte as the destination
// alpha would blacken (or keep) the target under the square depending on that byte; reading it as one does not.
#define BX_X 64
#define BX_Y 64
static uint32_t bl_x8_case(uint32_t format, uint32_t high, uint32_t dfactor, uint32_t *above)
{
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    volatile uint32_t *color = (volatile uint32_t *)raster_color;
    for (int y = BX_Y - 8; y < BX_Y + 24; y++)
        for (int x = BX_X - 8; x < BX_X + 24; x++) color[y * SURFACE_W + x] = high << 24 | 0x808080u;
    __asm__ __volatile__("sfence");
    uint32_t *p = pb_begin();
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, 0x120u | format);
    p = pb_push1(p, NV097_SET_DEPTH_TEST_ENABLE, 0);
    p = pb_push1(p, NV097_SET_DEPTH_MASK, 0);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_SFACTOR, 0x0302); // SRC_ALPHA
    p = pb_push1(p, NV097_SET_BLEND_FUNC_DFACTOR, dfactor);
    p = pb_push1(p, NV097_SET_BLEND_EQUATION, 0x8006);     // FUNC_ADD
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 1);
    pb_end(p);
    raster_begin();
    raster_flat(BX_X, BX_Y, BX_X + 16, BX_Y + 16, 0, 64.0f / 255.0f);
    raster_draw();
    p = pb_begin();
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 0);
    pb_end(p);
    raster_idle();
    const uint32_t in = color[(BX_Y + 8) * SURFACE_W + BX_X + 8];
    *above = color[(BX_Y - 4) * SURFACE_W + BX_X + 8];
    raster_setup(0);
    poll_pads();
    return in;
}
static void bl_x8(void)
{
    if (!section_begin("bl_x8")) return;
    if (!gpu_ready("bl_x8")) { section_end("bl_x8"); return; }
    gpu_mask();
    static const uint32_t formats[] = {0x4, 0x8};            // X8R8G8B8_Z8R8G8B8, A8R8G8B8
    static const uint32_t highs[] = {0x00, 0xff};
    static const uint32_t dfactors[] = {0x0304, 0x0305};     // DST_ALPHA, ONE_MINUS_DST_ALPHA
    out("-- bl_x8: 40h gray over 80h gray, src x srcA + dst x f --");
    for (unsigned f = 0; f < 2; f++)
        for (unsigned h = 0; h < 2; h++)
            for (unsigned d = 0; d < 2; d++) {
                uint32_t above;
                const uint32_t in = bl_x8_case(formats[f], highs[h], dfactors[d], &above);
                out("format %X byte %02X %s: %08X (outside %08X)", (unsigned)formats[f], (unsigned)highs[h],
                    d ? "1-dstA" : "dstA", (unsigned)in, (unsigned)above);
            }
    raster_setup(0);
    gpu_unmask();
    section_end("bl_x8");
}

// ---------------------------------------------------------------- R4: the multisample control
static void px_aa(int mode, uint32_t control, int w, int h)
{
    px_idle();
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_SURFACE_CLIP_HORIZONTAL, (uint32_t)w << 16, (uint32_t)h << 16);
    p = pb_push1(p, NV097_SET_SURFACE_FORMAT, 0x128u | (uint32_t)mode << 12);
    p = pb_push1(p, 0x1d7c, control);
    pb_end(p);
}
static void px_aa_clear(uint32_t color, int w, int h)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (uint32_t)(w - 1) << 16, (uint32_t)(h - 1) << 16);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, 0xffffff00, color, 0xf3);
    pb_end(p);
}
static uint32_t px_sample(int mode, int x, int y, int s) // the word of pixel (x, y)'s sample s
{
    return mode == 0 ? px_at(x, y) : mode == 1 ? px_at(x * 2 + s, y) : px_at(x * 2 + (s & 1), y * 2 + (s >> 1));
}
static void px_r4(void)
{
    static const uint32_t masks[12] = {0xffff, 0, 1, 2, 4, 8, 3, 5, 0xa, 0xe, 0xfffe, 0xfff0};
    static uint8_t cover[12 * 2], first[64], count[256];
    char name[80];
    if (!px_open("px_r4", 0)) return;
    px_textures(-1, -1);
    px_rgb(0, px_in(PXV0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXV0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int mode = 0; mode < 3; mode++) {
        const int samples = mode == 0 ? 1 : mode * 2;
        // Sample masks, multisampling off and on: two bytes a mask, the samples of pixels (10,10) (11,10) (10,11) (11,11)
        for (int on = 0; on < 2; on++) {
            for (int m = 0; m < 12; m++) {
                px_aa(mode, masks[m] << 16 | (uint32_t)on, 64, 64);
                px_aa_clear(0, 64, 64);
                raster_begin();
                px_rect(8, 8, 16, 16, 1, px_white, 0, 0, 0, 0);
                px_draw(PX_QUADS);
                uint32_t bits = 0;
                for (int k = 0; k < 4; k++)
                    for (int s = 0; s < samples; s++) bits |= (uint32_t)((px_sample(mode, 10 + (k & 1), 10 + (k >> 1), s) & 255) != 0) << (k * 4 + s);
                cover[m * 2] = (uint8_t)(bits >> 8);
                cover[m * 2 + 1] = (uint8_t)bits;
            }
            snprintf(name, sizeof name, "mode %d on %d masks FFFF 0 1 2 4 8 3 5 A E FFFE FFF0", mode, on);
            px_bytes(name, cover, 24);
        }
        // Alpha to coverage: alpha k in cells of 4x4 pixels; per pixel of the cell and sample the first alpha that covers it
        for (int on = 0; on < 2; on++) {
            px_aa(mode, 0xffff0010 | (uint32_t)on, 64, 64);
            px_aa_clear(0, 64, 64);
            raster_begin();
            for (int k = 0; k < 256; k++) {
                const float rgba[4] = {1, 1, 1, (float)k / 255.0f};
                const float x = (float)(k % 16 * 4), y = (float)(k / 16 * 4);
                px_rect(x, y, x + 4, y + 4, 1, rgba, 0, 0, 0, 0);
            }
            px_draw(PX_QUADS);
            unsigned broken = 0;
            memset(count, 0, sizeof count);
            for (int at = 0; at < 16; at++)
                for (int s = 0; s < samples; s++) {
                    int seen = -1;
                    for (int k = 0; k < 256; k++) {
                        const int in = (px_sample(mode, k % 16 * 4 + (at & 3), k / 16 * 4 + (at >> 2), s) & 255) != 0;
                        count[k] = (uint8_t)(count[k] + in);
                        if (in && seen < 0) seen = k;
                        broken += !in && seen >= 0;
                    }
                    first[at * samples + s] = (uint8_t)(seen < 0 ? 255 : seen);
                }
            snprintf(name, sizeof name, "mode %d on %d alpha to coverage: first alpha, broken %u", mode, on, broken);
            px_bytes(name, first, 16 * samples);
            snprintf(name, sizeof name, "mode %d on %d covered of %d by alpha", mode, on, 16 * samples);
            px_bytes(name, count, 256);
        }
        // Alpha to one: alpha .25 written, and white times source alpha
        static const uint32_t controls[6] = {0xffff0000, 0xffff0100, 0xffff0101, 0xffff0111, 0xffff0110, 0xffff0001};
        uint32_t seen[12];
        for (int c = 0; c < 6; c++) {
            const float quarter[4] = {1, 1, 1, 0.25f};
            px_aa(mode, controls[c], 64, 64);
            px_aa_clear(0, 64, 64);
            raster_begin(); px_rect(8, 8, 16, 16, 1, quarter, 0, 0, 0, 0); px_draw(PX_QUADS);
            seen[c * 2] = px_sample(mode, 10, 10, 0);
            px_aa_clear(0, 64, 64);
            px_blend(0x302, 0, 0x8006, 0);
            raster_begin(); px_rect(8, 8, 16, 16, 1, quarter, 0, 0, 0, 0); px_draw(PX_QUADS);
            px_m(NV097_SET_BLEND_ENABLE, 0);
            seen[c * 2 + 1] = px_sample(mode, 10, 10, 0);
        }
        snprintf(name, sizeof name, "mode %d alpha to one: 0, 100, 101, 111, 110, 001", mode);
        data_words(name, seen, 12);
    }
    px_aa(0, 0xffff0000, SURFACE_W, SURFACE_H);
    px_close();
}

// ---------------------------------------------------------------- R5 R6: pixel counts and reports
static int px_report_ready;
static unsigned px_report_generation;
static void px_report_setup(void)
{
    if (!px_report_ready || px_report_generation != gpu_generation) { // made again after the GPU was started afresh
        px_idle();
        if (px_dead()) return;
        pb_create_dma_ctx(20, DMA_CLASS_3D, px_report_p, 4095, &px_report_dma);
        pb_bind_channel(&px_report_dma);
        px_report_ready = 1;
        px_report_generation = gpu_generation;
    }
    px_m(NV097_SET_CONTEXT_DMA_REPORT, 20);
    px_idle();
}
static volatile uint32_t *px_report_words(int n) { return (volatile uint32_t *)px_report_page + n * 4; }
static void px_report_arm(int n)
{
    for (int k = 0; k < 4; k++) px_report_words(n)[k] = 0xffffffffu;
    __asm__ __volatile__("sfence");
}
static void px_count_start(void) { px_m(NV097_CLEAR_REPORT_VALUE, 1); px_m(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 1); }
static uint32_t px_count_end(void)
{
    px_report_arm(0);
    px_m(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 0);
    px_m(NV097_GET_REPORT, 1u << 24);
    px_idle();
    const DWORD start = GetTickCount();
    while (px_report_words(0)[3] == 0xffffffffu && GetTickCount() - start < 200 && !px_dead()) { }
    return px_report_words(0)[2];
}
static void px_counted(void) // 100x10 pixels, the texture 1:1
{
    raster_begin();
    px_rect(16, 16, 116, 26, 1000, px_white, 0, 0, 100, 10);
    px_draw(PX_QUADS);
}
static void px_stencil(int on, uint32_t func, uint32_t fail, uint32_t zfail, uint32_t zpass)
{
    px_m(NV097_SET_STENCIL_TEST_ENABLE, (uint32_t)on);
    px_m(0x0364, func);
    px_m(0x0368, 0);
    px_m(0x036c, 0xff);
    px_m(0x0370, fail);
    px_m(0x0374, zfail);
    px_m(0x0378, zpass);
}
static void px_r5(void)
{
    uint32_t seen[40];
    int n = 0;
    if (!px_open("px_r5", 0)) return;
    px_report_setup();
    px_textures(PXT_X, -1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int test = 0; test < 33; test++) {
        int draws = 1;
        px_textures(PXT_X, -1);
        px_clear(0, 0xffffff00, 0xf3);
        switch (test) {
            case 1: px_aa(1, 0xffff0001, 160, 120); px_aa_clear(0, 160, 120); break;
            case 2: px_aa(2, 0xffff0001, 160, 120); px_aa_clear(0, 160, 120); break;
            case 3: px_aa(1, 0xffff0000, 160, 120); px_aa_clear(0, 160, 120); break;
            case 4: px_aa(2, 0xffff0000, 160, 120); px_aa_clear(0, 160, 120); break;
            case 5: px_m(NV097_SET_ALPHA_TEST_ENABLE, 1); px_m(NV097_SET_ALPHA_FUNC, 0x200); break;
            case 6: px_m(NV097_SET_ALPHA_TEST_ENABLE, 1); px_m(NV097_SET_ALPHA_FUNC, 0x201); px_m(NV097_SET_ALPHA_REF, 50); break;
            case 7: px_stencil(1, 0x200, 0x1e00, 0x1e00, 0x1e00); break;
            case 8: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            case 9: px_m(NV097_SET_DEPTH_FUNC, 0x200); break;
            case 10: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); break;
            case 11: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            case 12: px_m(NV097_SET_COLOR_MASK, 0); break;
            case 13: px_m(NV097_SET_COLOR_MASK, 0); px_m(NV097_SET_DEPTH_MASK, 0); break;
            case 14: px_aa(2, 0x00010001, 160, 120); px_aa_clear(0, 160, 120); break;
            case 15: px_aa(2, 0x00050001, 160, 120); px_aa_clear(0, 160, 120); break;
            case 16: px_aa(2, 0x00000001, 160, 120); px_aa_clear(0, 160, 120); break;
            case 17: px_m(0x0ae0, 0x20202020); px_m(0x1b0c, 0x4003ffc3); break; // a color key that kills column 32
            case 18: px_m(0x1b0c, 0x4003ffc4); break;                          // alpha kill: column 0
            case 19: px_m(0x02c0, 65u << 16 | 16); px_m(0x02e0, 479u << 16); break; // a window of 50 columns
            case 20: { px_m(0x147c, 1); for (uint32_t k = 0; k < 32; k++) px_m(0x1480 + k * 4, 0x55555555); break; }
            case 21: px_m(NV097_SET_SURFACE_CLIP_HORIZONTAL, 66u << 16); break;
            case 22: draws = 2; break;
            case 23: px_aa(2, 0xffff0011, 160, 120); px_aa_clear(0, 160, 120); break; // alpha to coverage, alpha 0 to 99
            case 24: px_m(NV097_SET_DEPTH_FUNC, 0x201); px_clear(0, 500u << 8, 0xf3); break; // LESS against 500: fails
            case 25: px_m(NV097_SET_BLEND_ENABLE, 1); px_m(NV097_SET_BLEND_FUNC_SFACTOR, 0); px_m(NV097_SET_BLEND_FUNC_DFACTOR, 1); break;
            case 26: break; // not drawn (this case stopped the console's GPU); its word is EEEEEEEE
            case 27: px_stencil(1, 0x200, 0x1e00, 0x1e00, 0x1e00); px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); break;
            case 28: px_m(NV097_SET_CLIP_MAX, 0x43fa0000); break; // 500: beyond the far clip
            default: break;
        }
        if (test == 26) { seen[n++] = 0xeeeeeeeeu; continue; }
        px_count_start();
        if (test == 29) { // 10 points
            raster_begin();
            for (int k = 0; k < 10; k++) px_v(20.5f + (float)k * 4, 20.5f, 1000, px_white, 0.5f, 0.5f);
            px_draw(NV097_SET_BEGIN_END_OP_POINTS);
        } else if (test == 30) { // a line 40 pixels long
            raster_begin();
            px_v(20.5f, 20.5f, 1000, px_white, 0.5f, 0.5f);
            px_v(60.5f, 20.5f, 1000, px_white, 0.5f, 0.5f);
            px_draw(NV097_SET_BEGIN_END_OP_LINES);
        } else if (test == 31) { // counted, not counted, counted
            px_counted();
            px_m(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 0);
            px_counted();
            px_m(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 1);
            px_counted();
        } else if (test == 32) { // a clear counts?
            px_clear(0, 0xffffff00, 0xf3);
        } else for (int k = 0; k < draws; k++) px_counted();
        seen[n++] = px_count_end();
        px_idle();
        raster_setup(0);
        px_program(0);
        px_show_r0(1);
        px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
        px_alpha(0, px_in(PXT0 | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
        px_m(0x0ae0, 0);
    }
    data_words("zpass counts of 1000 pixels, 33 cases", seen, (unsigned)n);
    out("px R5 counts: 1x %u 2x %u 4x %u", (unsigned)seen[0], (unsigned)seen[1], (unsigned)seen[2]);
    px_close();
}
static uint64_t px_tsc(void)
{
    uint32_t low, high;
    __asm__ __volatile__("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}
static void px_ptimer(uint32_t *low, uint32_t *high)
{
    uint32_t again = VIDEOREG(NV_PTIMER_TIME_1);
    do {
        *high = again;
        *low = VIDEOREG(NV_PTIMER_TIME_0);
        again = VIDEOREG(NV_PTIMER_TIME_1);
    } while (again != *high);
}
// Two reports after a small draw, then after a large one: when each is written (in CPU clocks from the
// push), their words, PTIMER before and after.
static void px_r6(void)
{
    if (!px_open("px_r6", 0)) return;
    px_report_setup();
    px_textures(PXT_X, -1);
    px_rgb(0, px_in(PXT0, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int test = 0; test < 6; test++) { // 0-2 small, 3-4 large, 5 large with the wait for idle first
        const int large = test >= 3;
        uint32_t t0[2], t1[2], first[4], second[4];
        uint64_t seen[2] = {0, 0};
        px_report_arm(0);
        px_report_arm(1);
        px_count_start();
        px_idle();
        raster_begin();
        if (large) for (int k = 0; k < 40; k++) px_rect(0, 0, 640, 480, 1, px_white, 0, 0, 256, 256);
        else px_rect(16, 16, 116, 26, 1000, px_white, 0, 0, 100, 10);
        px_ptimer(&t0[0], &t0[1]);
        const uint64_t start = px_tsc();
        px_push_draw(PX_QUADS);
        if (test == 5) px_m(NV097_WAIT_FOR_IDLE, 0);
        px_m(NV097_GET_REPORT, 1u << 24);
        px_m(NV097_GET_REPORT, 1u << 24 | 16);
        const uint64_t pushed = px_tsc();
        const DWORD tick = GetTickCount();
        while ((!seen[0] || !seen[1]) && GetTickCount() - tick < 500 && !px_dead()) {
            for (int k = 0; k < 2; k++)
                if (!seen[k] && px_report_words(k)[3] != 0xffffffffu) seen[k] = px_tsc();
        }
        px_ptimer(&t1[0], &t1[1]);
        const uint64_t last = px_tsc();
        px_idle();
        const uint64_t idle = px_tsc();
        for (int k = 0; k < 4; k++) { first[k] = px_report_words(0)[k]; second[k] = px_report_words(1)[k]; }
        data("test %d clocks: pushed %u first %u second %u last %u idle %u\r\n", test, (unsigned)(pushed - start),
             seen[0] ? (unsigned)(seen[0] - start) : 0u, seen[1] ? (unsigned)(seen[1] - start) : 0u, (unsigned)(last - start), (unsigned)(idle - start));
        data("ptimer %08X:%08X to %08X:%08X\r\n", (unsigned)t0[1], (unsigned)t0[0], (unsigned)t1[1], (unsigned)t1[0]);
        data_words("report 0", first, 4);
        data_words("report 1", second, 4);
        if (!px_dead()) pb_reset();
    }
    px_close();
}

// ---------------------------------------------------------------- R7: a texture read from its own target
// Each region (128x96 at 160, 120 steps) starts with its place (red x, green y, blue 0); drawing adds 1 to
// blue and takes red and green from texel (x + dx, y + dy), so blue counts the passes a value went through.
static void px_self_rect(int cx, int cy, int x0, int x1, int dx, int dy)
{
    const float x = (float)(cx * 160 + x0), y = (float)(cy * 120), w = (float)(x1 - x0);
    px_rect(x, y, x + w, y + 96, 1, px_white, x + (float)dx, y + (float)dy, x + w + (float)dx, y + 96 + (float)dy);
}
static void px_r7(void)
{
    static const int offset[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {4, 0}, {-4, 0}, {0, 4}, {-16, -16}};
    if (!px_open("px_r7", 0)) return;
    px_idle();
    for (int y = 0; y < SURFACE_H; y++)
        for (int x = 0; x < SURFACE_W; x++)
            ((volatile uint32_t *)raster_color)[y * SURFACE_W + x] = 0xff000000u | (uint32_t)(x & 255) << 16 | (uint32_t)(y & 255) << 8;
    px_seeded();
    px_textures(-1, -1);
    px_tex_at(0, raster_color_p, SURFACE_W * 4, SURFACE_W, SURFACE_H, 0);
    px_m(NV097_SET_SHADER_STAGE_PROGRAM, 1);
    px_c01(0x00000001, 0);
    px_rgb(0, px_in(PXT0, PX1, PXC0, PX1), px_out(0, 0, PXR0, 0));
    px_alpha(0, px_in(PX1A, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
    px_show_r0(1);
    for (int k = 0; k < 16; k++) {
        const int cx = k & 3, cy = k >> 2;
        raster_begin();
        if (k < 9) { px_self_rect(cx, cy, 0, 128, offset[k][0], offset[k][1]); px_draw(PX_QUADS); }
        else if (k == 9) { px_self_rect(cx, cy, 0, 128, 0, 0); px_self_rect(cx, cy, 0, 128, 0, 0); px_draw(PX_QUADS); }
        else if (k < 13) { // two draws: with nothing, a wait for idle, the texture sent again between them
            px_self_rect(cx, cy, 0, 128, 0, 0);
            px_push_draw(PX_QUADS);
            if (k == 11) px_m(NV097_WAIT_FOR_IDLE, 0);
            if (k == 12) px_tex_at(0, raster_color_p, SURFACE_W * 4, SURFACE_W, SURFACE_H, 0);
            px_draw(PX_QUADS);
        } else { // eight strips left to right, each reading the one before it
            for (int s = 0; s < 8; s++) {
                px_self_rect(cx, cy, s * 16, s * 16 + 16, -16, 0);
                if (k == 13) continue;
                px_push_draw(PX_QUADS);
                if (k == 15) { px_m(NV097_WAIT_FOR_IDLE, 0); px_tex_at(0, raster_color_p, SURFACE_W * 4, SURFACE_W, SURFACE_H, 0); }
                px_idle(); // the vertices are written again
                raster_begin();
            }
            if (k == 13) px_draw(PX_QUADS);
            if (!px_dead()) pb_reset();
        }
        unsigned passes[10], wrong = 0;
        static uint8_t most[192];
        memset(passes, 0, sizeof passes);
        memset(most, 0, sizeof most);
        const int dx = k < 9 ? offset[k][0] : k >= 13 ? -16 : 0, dy = k < 9 ? offset[k][1] : 0;
        for (int y = 0; y < 96; y++)
            for (int x = 0; x < 128; x++) {
                const uint32_t v = px_at(cx * 160 + x, cy * 120 + y);
                const unsigned n = v & 255;
                passes[n < 9 ? n : 9]++;
                const int from = cx * 160 + x + dx * (int)n; // the left edge is clamped
                wrong += (v >> 16 & 255) != (uint32_t)((from < 0 ? 0 : from) & 255) || (v >> 8 & 255) != (uint32_t)((cy * 120 + y + dy * (int)n) & 255);
                uint8_t *block = &most[y / 8 * 16 + x / 8];
                if (n > *block) *block = (uint8_t)(n < 15 ? n : 15);
            }
        data("self %d dx %d dy %d: passes 0-9+ %u %u %u %u %u %u %u %u %u %u, wrong place %u\r\n", k, dx, dy, passes[0], passes[1], passes[2],
             passes[3], passes[4], passes[5], passes[6], passes[7], passes[8], passes[9], wrong);
        for (int b = 0; b < 192; b++) { px_put(px_digits[most[b]]); if (b % 96 == 95) px_flush(); }
        poll_pads();
    }
    px_close();
}

// ---------------------------------------------------------------- depths and stencils read back by drawing
// What the combiners and the target state must be for measure() and px_stencils(): the vertex color, as raster.h draws.
static void px_plain_color(void)
{
    raster_texturing(TEXTURE_NONE, 0);
    px_textures(-1, -1);
    px_m(NV097_SET_COMBINER_CONTROL, 1);
    px_rgb(0, 0, 0);
    px_alpha(0, 0, 0);
    px_final(0x04, 0x1400);
    px_m(NV097_SET_BLEND_ENABLE, 0);
    px_m(NV097_SET_ALPHA_TEST_ENABLE, 0);
    px_m(NV097_SET_STENCIL_TEST_ENABLE, 0);
    px_m(NV097_SET_COLOR_MASK, 0x01010101);
    px_m(NV097_SET_DEPTH_TEST_ENABLE, 1);
    px_m(NV097_SET_CONTROL0, 0x00100001);
    px_m(0x0360, 0xff);
    px_m(0x0338, 0);
    px_m(0x0334, 0);
    px_m(0x0330, 0);
    px_m(0x038c, 0x1b02);
    px_m(0x0390, 0x1b02);
}
// Depths of the points (raster.h's), kept in point_depth; afterwards px_plain_color's state.
static void px_depths(void)
{
    px_idle();
    if (px_dead()) return;
    px_plain_color();
    px_program(0);
    px_m(0x1d78, 1);
    px_mf(NV097_SET_CLIP_MIN, 0.0f);
    px_mf(NV097_SET_CLIP_MAX, 16777215.0f);
    measure();
}
// Stencils of the points, by eight passes that test a bit each.
static uint8_t px_sten[POINTS_MAX];
static void px_stencils(void)
{
    px_idle();
    if (px_dead()) return;
    px_plain_color();
    px_program(0);
    memset(px_sten, 0, sizeof px_sten);
    px_m(NV097_SET_DEPTH_FUNC, 0x207);
    px_m(NV097_SET_DEPTH_MASK, 0);
    px_m(NV097_SET_STENCIL_TEST_ENABLE, 1);
    px_m(0x0370, 0x1e00);
    px_m(0x0374, 0x1e00);
    px_m(0x0378, 0x1e00);
    px_m(0x0364, 0x0202); // equal
    for (int bit = 0; bit < 8; bit++) {
        px_clear(0, 0, 0xf0);
        px_m(0x0368, 1u << bit);
        px_m(0x036c, 1u << bit);
        raster_begin();
        px_rect(0, 0, 640, 480, 1, px_white, 0, 0, 0, 0);
        px_draw(PX_QUADS);
        for (int k = 0; k < point_count; k++) if (px_at(point_x[k], point_y[k]) & 255) px_sten[k] = (uint8_t)(px_sten[k] | 1 << bit);
    }
    px_m(NV097_SET_STENCIL_TEST_ENABLE, 0);
    px_m(NV097_SET_DEPTH_MASK, 1);
}
static void px_dump_points(const char *label) { data_words(label, point_depth, (unsigned)point_count); }

// ---------------------------------------------------------------- R8: clears
static void px_clear_rect(int x0, int x1, int y0, int y1, uint32_t color, uint32_t zstencil, uint32_t what)
{
    if (px_dead()) return;
    uint32_t *p = pb_begin();
    p = pb_push2(p, NV097_SET_CLEAR_RECT_HORIZONTAL, (uint32_t)x1 << 16 | (uint32_t)x0, (uint32_t)y1 << 16 | (uint32_t)y0);
    p = pb_push3(p, NV097_SET_ZSTENCIL_CLEAR_VALUE, zstencil, color, what);
    pb_end(p);
}
// The box and the count of pixels that differ from a color in a part of the surface.
static void px_box(const char *label, uint32_t from, int w, int h)
{
    int x0 = 999, x1 = -1, y0 = 999, y1 = -1, n = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (px_at(x, y) != from) {
                n++;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    data("%s: %d pixels, x %d-%d y %d-%d\r\n", label, n, x0, x1, y0, y1);
}
static void px_r8(void)
{
    uint32_t seen[40];
    char name[64];
    int n = 0;
    if (!px_open("px_r8", 0)) return;
    // Channel bits 10h-80h one at a time, over 11223344 with AABBCCDD.
    for (int bit = 0; bit < 5; bit++) {
        px_clear(0x11223344, 0xffffff00, 0xf3);
        px_clear(0xaabbccdd, 0, bit < 4 ? 0x10u << bit : 0x70u);
        px_idle();
        seen[n++] = px_at(20, 20);
    }
    data_words("clears 10 20 40 80 70", seen, (unsigned)n);
    // Under other state: the color mask, a window, stipple, the alpha test, blending, logic op, stencil and depth
    // NEVER, a surface clip.
    n = 0;
    for (int test = 0; test < 8; test++) {
        px_clear(0x11223344, 0xffffff00, 0xf3);
        switch (test) {
            case 0: px_m(NV097_SET_COLOR_MASK, 0x00010000); break;
            case 1: px_m(0x02c0, 29u << 16 | 10); px_m(0x02e0, 29u << 16 | 10); break;
            case 2: px_m(0x147c, 1); for (uint32_t k = 0; k < 32; k++) px_m(0x1480 + k * 4, 0); break;
            case 3: px_m(NV097_SET_ALPHA_TEST_ENABLE, 1); px_m(NV097_SET_ALPHA_FUNC, 0x200); break;
            case 4: px_blend(0, 1, 0x8006, 0); break;
            case 5: px_m(0x17bc, 1); px_m(0x17c0, 0x1505); break;
            case 6: px_m(NV097_SET_STENCIL_TEST_ENABLE, 1); px_m(0x0364, 0x200); px_m(NV097_SET_DEPTH_FUNC, 0x200); break;
            default: px_m(NV097_SET_SURFACE_CLIP_HORIZONTAL, 24u << 16 | 8); px_m(NV097_SET_SURFACE_CLIP_VERTICAL, 24u << 16 | 8); break;
        }
        px_clear(0xaabbccdd, 0xffffff00, 0xf0);
        px_idle();
        snprintf(name, sizeof name, "clear under state %d", test);
        px_box(name, 0x11223344, 64, 64);
        seen[n++] = px_at(20, 20);
        px_idle();
        raster_setup(0);
        px_program(0);
    }
    data_words("pixel (20,20) after each", seen, (unsigned)n);
    // Rectangles: inclusive, one pixel, past a clip of 320x240.
    static const int rects[4][4] = {{10, 20, 12, 15}, {7, 7, 9, 9}, {300, 339, 230, 249}, {300, 600, 8, 10}};
    for (int k = 0; k < 4; k++) {
        px_clear(0x11223344, 0xffffff00, 0xf3);
        px_m(NV097_SET_SURFACE_CLIP_HORIZONTAL, 320u << 16);
        px_m(NV097_SET_SURFACE_CLIP_VERTICAL, 240u << 16);
        px_clear_rect(rects[k][0], rects[k][1], rects[k][2], rects[k][3], 0xaabbccdd, 0, 0xf0);
        px_idle();
        snprintf(name, sizeof name, "rect %d-%d %d-%d", rects[k][0], rects[k][1], rects[k][2], rects[k][3]);
        px_box(name, 0x11223344, SURFACE_W, SURFACE_H);
        px_m(NV097_SET_SURFACE_CLIP_HORIZONTAL, SURFACE_W << 16);
        px_m(NV097_SET_SURFACE_CLIP_VERTICAL, SURFACE_H << 16);
    }
    // Depth and stencil: depth alone, stencil alone, under DEPTH_MASK 0, the stencil write mask, CONTROL0 without
    // stencil writes, the depth test off, both masks 0; then a clear of neither.
    point_count = 0;
    for (int test = 0; test < 8; test++) {
        const int x = test * 16;
        px_clear_rect(x, x + 15, 0, 15, 0, 0x12345655, 0xf3);
        switch (test) {
            case 2: px_m(NV097_SET_DEPTH_MASK, 0); break;
            case 3: px_m(0x0360, 0x0f); break;
            case 4: px_m(NV097_SET_CONTROL0, 0x00100000); break;
            case 5: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); break;
            case 6: px_m(NV097_SET_DEPTH_MASK, 0); px_m(0x0360, 0); break;
            default: break;
        }
        px_clear_rect(x, x + 15, 0, 15, 0, 0xabcdefaa, test == 0 ? 1 : test == 1 ? 2 : test == 7 ? 0 : 3);
        px_idle();
        px_m(NV097_SET_DEPTH_MASK, 1);
        px_m(0x0360, 0xff);
        px_m(NV097_SET_CONTROL0, 0x00100001);
        px_m(NV097_SET_DEPTH_TEST_ENABLE, 1);
        add_point(x + 5, 5);
    }
    px_stencils();
    px_bytes("stencil after clears (55, then AA): z s zmask0 swmask0F ctl0 ztest0 both0 none", px_sten, point_count);
    px_depths();
    px_dump_points("depth after the same (123456, then ABCDEF)");
    px_close();
    // The clear value in each format; a clear of one channel of a 16-bit target; the rectangle under multisampling.
    if (!px_open("px_r8_formats", 0)) return;
    n = 0;
    for (int format = 1; format <= 8; format++) {
        px_format(format, 0);
        px_clear(0, 0xffffff00, 0xf3);
        px_clear_rect(0, 7, 0, 0, 0x9abcdef7, 0xffffff00, 0xf0);
        px_clear_rect(8, 15, 0, 0, 0x9abcdef7, 0xffffff00, 0x70);
        px_clear_rect(16, 23, 0, 0, 0x9abcdef7, 0xffffff00, 0x10);
        px_clear_rect(24, 31, 0, 0, 0x9abcdef7, 0xffffff00, 0x80);
        px_idle();
        for (int k = 0; k < 4; k++) seen[n++] = px_word(format, k * 8 + 2, 0);
    }
    data_words("9ABCDEF7 cleared into formats 1-8: F0 70 10 80", seen, (unsigned)n);
    for (int mode = 1; mode < 3; mode++) {
        px_format(8, mode);
        px_m(0x1d7c, 0xffff0001);
        px_m(NV097_SET_SURFACE_CLIP_HORIZONTAL, 160u << 16);
        px_m(NV097_SET_SURFACE_CLIP_VERTICAL, 120u << 16);
        px_clear_rect(0, 159, 0, 119, 0x11223344, 0xffffff00, 0xf3);
        px_clear_rect(10, 20, 12, 15, 0xaabbccdd, 0, 0xf0);
        px_idle();
        snprintf(name, sizeof name, "mode %d rect 10-20 12-15", mode);
        px_box(name, 0x11223344, 320, mode == 1 ? 120 : 240);
    }
    px_m(0x1d7c, 0xffff0000);
    px_close();
}

// ---------------------------------------------------------------- R10: depth writes with the test off, stencil and CONTROL0
static void px_r10(void)
{
    if (!px_open("px_r10", 0)) return;
    px_plain_color();
    px_clear(0, 0x80000040, 0xf3); // depth 800000, stencil 40
    point_count = 0;
    for (int test = 0; test < 18; test++) {
        px_stencil(0, 0x207, 0x1e00, 0x1e00, 0x1e00);
        px_m(NV097_SET_DEPTH_TEST_ENABLE, 1);
        px_m(NV097_SET_DEPTH_FUNC, 0x207);
        px_m(NV097_SET_DEPTH_MASK, 1);
        px_m(NV097_SET_CONTROL0, 0x00100001);
        px_m(0x0360, 0xff);
        switch (test) {
            case 1: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); break;
            case 2: px_m(NV097_SET_DEPTH_MASK, 0); break;
            case 3: px_m(NV097_SET_DEPTH_FUNC, 0x200); break;
            case 4: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            case 5: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); px_m(NV097_SET_DEPTH_MASK, 0); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            case 6: px_stencil(1, 0x200, 0x1e02, 0x1e00, 0x1e00); break;                                             // fails
            case 7: px_m(NV097_SET_DEPTH_FUNC, 0x200); px_stencil(1, 0x207, 0x1e00, 0x1e02, 0x1e00); break;          // depth fails
            case 8: px_m(NV097_SET_CONTROL0, 0x00100000); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            case 9: px_m(0x0360, 0x0f); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e01); px_m(0x0368, 0xff); break;      // replace by FF
            case 10: px_stencil(0, 0x207, 0x1e02, 0x1e02, 0x1e02); break;                                            // stencil off
            case 11: px_m(NV097_SET_DEPTH_TEST_ENABLE, 0); px_m(NV097_SET_DEPTH_FUNC, 0x200); px_stencil(1, 0x207, 0x1e00, 0x1e03, 0x1e02); break;
            case 12: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x150a); break; // invert
            case 13: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x0000); break; // zero
            case 14: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x8508); break; // decrement, wrapping
            case 15: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e03); break; // decrement, stopping
            case 16: px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x8507); break;
            case 17: px_m(0x1b0c, 0x0003ffc0); px_m(NV097_SET_ALPHA_TEST_ENABLE, 1); px_m(NV097_SET_ALPHA_FUNC, 0x200); px_stencil(1, 0x207, 0x1e00, 0x1e00, 0x1e02); break;
            default: break;
        }
        raster_begin();
        px_rect((float)(test * 16), 0, (float)(test * 16 + 16), 16, 100, px_white, 0, 0, 0, 0);
        px_draw(PX_QUADS);
        px_m(NV097_SET_ALPHA_TEST_ENABLE, 0);
        add_point(test * 16 + 5, 5);
    }
    px_stencils();
    px_bytes("stencil after 18 draws (40 before)", px_sten, point_count);
    px_depths();
    px_dump_points("depth after them (800000 before, drawn at 64)");
    px_close();
}


// ---------------------------------------------------------------- R14: the provoking vertex
static void px_flat_color(int vertex, float *rgba)
{
    rgba[0] = (float)((vertex + 1) * 16) / 255.0f;
    rgba[1] = (float)(255 - vertex * 16) / 255.0f;
    rgba[2] = 0.0f;
    rgba[3] = 1.0f;
}
static void px_r14(void)
{
    // A zigzag of vertices 0-7 at x = 20 k, y 10 or 50; a fan's and a polygon's about vertex 0.
    static const struct { const char *name; uint32_t primitive; int count; } kinds[9] = {
        {"triangles", NV097_SET_BEGIN_END_OP_TRIANGLES, 6}, {"strip", NV097_SET_BEGIN_END_OP_TRIANGLE_STRIP, 8},
        {"fan", NV097_SET_BEGIN_END_OP_TRIANGLE_FAN, 7}, {"quads", NV097_SET_BEGIN_END_OP_QUADS, 8},
        {"quadstrip", NV097_SET_BEGIN_END_OP_QUAD_STRIP, 8}, {"polygon", NV097_SET_BEGIN_END_OP_POLYGON, 7},
        {"lines", NV097_SET_BEGIN_END_OP_LINES, 8}, {"linestrip", NV097_SET_BEGIN_END_OP_LINE_STRIP, 8},
        {"lineloop", NV097_SET_BEGIN_END_OP_LINE_LOOP, 8}};
    static const float fan[7][2] = {{60, 80}, {10, 60}, {20, 20}, {50, 8}, {75, 8}, {105, 20}, {112, 60}};
    if (!px_open("px_r14", 0)) return;
    px_plain_color();
    for (int op = 0; op < 2; op++)
        for (int k = 0; k < 9; k++) {
            float at[8][2], rgba[4];
            uint32_t seen[8];
            int n = 0;
            px_m(0x09fc, (uint32_t)op);
            px_m(0x037c, 0x1d00);
            px_clear(0, 0xffffff00, 0xf3);
            raster_begin();
            for (int v = 0; v < kinds[k].count; v++) {
                at[v][0] = 10.5f + (float)(v * 20);
                at[v][1] = v & 1 ? 50.5f : 10.5f;
                if (k == 2 || k == 5) { at[v][0] = fan[v][0]; at[v][1] = fan[v][1]; }
                if (k == 3) { // quads: corners in order round each
                    static const float cx[4] = {0, 30, 30, 0}, cy[4] = {0, 0, 40, 40};
                    at[v][0] = 10 + (float)(v / 4) * 40 + cx[v & 3];
                    at[v][1] = 10 + cy[v & 3];
                }
                if (k == 4) { at[v][0] = 10 + (float)(v / 2) * 30; at[v][1] = v & 1 ? 50.0f : 10.0f; }
                px_flat_color(v, rgba);
                px_v(at[v][0], at[v][1], 100, rgba, 0, 0);
            }
            px_draw(kinds[k].primitive);
            // Samples: the middle of each triangle, two per quad, the middle of each line.
            const int count = kinds[k].count;
            for (int v = 0; v < count && n < 8; v++) {
                float x = 0, y = 0;
                if (k == 0) { if (v % 3 || v + 2 >= count) continue; for (int j = 0; j < 3; j++) { x += at[v + j][0] / 3; y += at[v + j][1] / 3; } }
                else if (k == 1) { if (v + 2 >= count) continue; for (int j = 0; j < 3; j++) { x += at[v + j][0] / 3; y += at[v + j][1] / 3; } }
                else if (k == 2 || k == 5) { if (v < 1 || v + 1 >= count) continue; x = (at[0][0] + at[v][0] + at[v + 1][0]) / 3; y = (at[0][1] + at[v][1] + at[v + 1][1]) / 3; }
                else if (k == 3) { const int q = v / 4 * 4; if ((v & 3) > 1) continue; x = at[q][0] + ((v & 3) ? 22.0f : 8.0f); y = at[q][1] + 20; }
                else if (k == 4) { const int q = v / 2 * 2; if (q + 3 >= count) continue; x = at[q][0] + ((v & 1) ? 22.0f : 8.0f); y = 30; }
                else { // lines
                    if (k == 6 && (v & 1)) continue;
                    if (k != 8 && v + 1 >= count) continue;
                    const int b = (v + 1) % count;
                    x = (at[v][0] + at[b][0]) / 2; y = (at[v][1] + at[b][1]) / 2;
                    if (k == 8 && v + 1 == count) continue; // the closing line, crossed by others: read near its end below
                }
                uint32_t c = px_at((int)x, (int)y);
                if (k >= 6) // lines: the first pixel drawn near the middle
                    for (int d = 0; d < 9 && !(c & 0xffffff); d++) c = px_at((int)x + d % 3 - 1, (int)y + d / 3 - 1);
                seen[n++] = c;
            }
            char name[40];
            snprintf(name, sizeof name, "flat op %d %s", op, kinds[k].name);
            data_words(name, seen, (unsigned)n);
        }
    px_m(0x037c, 0x1d01);
    px_m(0x09fc, 1);
    px_close();
}

// ---------------------------------------------------------------- R15: points and point sprites
// Covered pixels of a cell (red not 0), rows of `w` bits in hex, '.' an empty row.
static void px_bitmap(int x0, int y0, int w, int h)
{
    for (int y = 0; y < h; y++) {
        uint32_t bits = 0, any = 0;
        for (int x = 0; x < w; x++) {
            const uint32_t in = (px_at(x0 + x, y0 + y) & 0x00ff0000) != 0;
            bits = bits << 1 | in;
            any |= in;
        }
        if (px_used > 108) px_flush();
        if (!any) px_put('.');
        else { px_hex(bits, (w + 3) / 4); px_put('/'); }
    }
    px_put(' ');
}
static void px_points(void)
{
    static const uint32_t sizes[8] = {4, 8, 12, 16, 20, 24, 28, 32};
    if (!px_open("px_points", 0)) return;
    px_plain_color();
    px_clear(0, 0xffffff00, 0xf3);
    for (int s = 0; s < 8; s++) {
        px_m(NV097_SET_POINT_SIZE, sizes[s]);
        raster_begin();
        for (int k = 0; k < 34; k++) {
            const float f = k < 18 ? (k < 16 ? (float)k / 16.0f : k == 16 ? 0.53125f : 0.5f) : (float)(k - 18) / 16.0f;
            px_v((float)(k * 12 + 5) + (k < 18 ? f : 0.5f), (float)(s * 12 + 5) + (k < 16 ? 0.5f : f), 100, px_white, 0, 0);
        }
        px_draw(NV097_SET_BEGIN_END_OP_POINTS);
    }
    for (int s = 0; s < 8; s++) {
        data("points of %u eighths, x offsets 0-15 sixteenths with y .5, both .53125, both .5, y offsets with x .5: 12x12\r\n", (unsigned)sizes[s]);
        for (int k = 0; k < 34; k++) px_bitmap(k * 12, s * 12, 12, 12);
        px_flush();
    }
    px_close();
}
static void px_r15(void)
{
    static uint8_t grid[32 * 4];
    char name[64];
    if (!px_open("px_r15", 0)) return;
    // Stage 3 passes its coordinates through: their value over a sprite of 16 pixels, and of 5; then stages 0-2 likewise.
    for (int sprite = 0; sprite < 2; sprite++)
        for (int stage = 0; stage < 4; stage++) {
            px_textures(-1, -1);
            px_program(0);
            px_m(NV097_SET_SHADER_STAGE_PROGRAM, 4u << (stage * 5));
            px_rgb(0, px_in(PXT0 + (uint32_t)stage, PX1, 0, 0), px_out(PXR0, 0, 0, 0));
            px_alpha(0, px_in((PXT0 + (uint32_t)stage) | PXA, PX1A, 0, 0), px_out(PXR0, 0, 0, 0));
            px_show_r0(1);
            px_m(0x031c, (uint32_t)sprite);
            px_clear(0x55555555, 0xffffff00, 0xf3);
            px_m(NV097_SET_POINT_SIZE, 16 * 8);
            raster_begin();
            px_v(20, 20, 100, px_white, 0.25f, 0.75f);
            px_draw(NV097_SET_BEGIN_END_OP_POINTS);
            px_m(NV097_SET_POINT_SIZE, 5 * 8);
            raster_begin();
            px_v(60.5f, 20.5f, 100, px_white, 0.25f, 0.75f);
            px_draw(NV097_SET_BEGIN_END_OP_POINTS);
            if (sprite && stage == 3) px_box("sprites 16 at 20,20 and 5 at 60.5,20.5", 0x55555555, 80, 40);
            // The row through the middle and the column through the middle, all channels.
            for (int k = 0; k < 16; k++) {
                const uint32_t row = px_at(12 + k, 20), column = px_at(20, 12 + k);
                for (int c = 0; c < 4; c++) grid[k * 4 + c] = (uint8_t)(row >> (24 - c * 8));
                for (int c = 0; c < 4; c++) grid[64 + k * 4 + c] = (uint8_t)(column >> (24 - c * 8));
            }
            snprintf(name, sizeof name, "sprite %d stage %d: row 20 x 12-27, column 20 y 12-27, ARGB", sprite, stage);
            px_bytes(name, grid, 128);
            for (int k = 0; k < 8; k++) {
                const uint32_t row = px_at(56 + k, 20), column = px_at(60, 16 + k);
                for (int c = 0; c < 4; c++) grid[k * 4 + c] = (uint8_t)(row >> (24 - c * 8));
                for (int c = 0; c < 4; c++) grid[32 + k * 4 + c] = (uint8_t)(column >> (24 - c * 8));
            }
            if (stage == 3) px_bytes("  of 5: row 20 x 56-63, column 60 y 16-23", grid, 64);
        }
    px_m(0x031c, 0);
    px_m(NV097_SET_SHADER_STAGE_PROGRAM, 0);
    px_close();
}

// ---------------------------------------------------------------- R16 R17 R18: logic op, stipple, smoothing
static void px_r16(void)
{
    uint32_t seen[18];
    if (!px_open("px_r16", 0)) return;
    px_plain_color();
    for (int set = 0; set < 3; set++) { // alone, with blending on, on a 16-bit target
        if (set == 2) px_format(3, 0);
        for (uint32_t op = 0; op < 18; op++) { // 16, 17: the enable off, then copy again
            px_clear(set == 2 ? 0x0000a514 : 0x0faaaaaa, 0xffffff00, 0xf3);
            px_m(0x17bc, op != 16);
            px_m(0x17c0, 0x1500 + (op < 16 ? op : 3));
            if (set == 1) px_blend(0x302, 0x303, 0x8006, 0);
            raster_begin();
            const float rgba[4] = {204.0f / 255.0f, 204.0f / 255.0f, 204.0f / 255.0f, 51.0f / 255.0f}; // CC, alpha 33
            px_rect(0, 0, 16, 16, 1, rgba, 0, 0, 0, 0);
            px_draw(PX_QUADS);
            seen[op] = px_word(set == 2 ? 3 : 8, 4, 4);
            px_m(NV097_SET_BLEND_ENABLE, 0);
        }
        data_words(set == 0 ? "logic ops 1500-150F, off, copy: source 33CCCCCC target 0FAAAAAA" : set == 1 ? "with blending on" : "R5G6B5 target A514", seen, 18);
    }
    px_m(0x17bc, 0);
    px_close();
}
static void px_r17(void)
{
    static uint32_t rows[96];
    if (!px_open("px_r17", 0)) return;
    px_plain_color();
    px_rng = 0x1234567;
    uint32_t pattern[32];
    for (int k = 0; k < 32; k++) { pattern[k] = px_rand(); px_m(0x1480 + (uint32_t)k * 4, pattern[k]); }
    data_words("pattern 1480h-14FCh", pattern, 32);
    px_m(0x147c, 1);
    px_clear(0, 0xffffff00, 0xf3);
    raster_begin();
    px_rect(0, 0, 64, 64, 1, px_white, 0, 0, 0, 0);
    px_draw(PX_QUADS);
    for (int y = 0; y < 64; y++) {
        rows[y] = 0;
        for (int x = 0; x < 32; x++) rows[y] |= (uint32_t)((px_at(x, y) & 255) != 0) << x;
    }
    data_words("rows 0-63, pixel x in bit x", rows, 64);
    unsigned other = 0;
    for (int y = 0; y < 64; y++) for (int x = 0; x < 32; x++) other += ((px_at(x, y) & 255) != 0) != ((px_at(x + 32, y) & 255) != 0);
    // Eight horizontal lines under the stipple: does the pattern apply to lines?
    px_clear(0, 0xffffff00, 0xf3);
    raster_begin();
    for (int k = 0; k < 8; k++) { px_v(0.5f, (float)k + 0.5f, 1, px_white, 0, 0); px_v(32.5f, (float)k + 0.5f, 1, px_white, 0, 0); }
    px_draw(NV097_SET_BEGIN_END_OP_LINES);
    for (int y = 0; y < 8; y++) {
        rows[y] = 0;
        for (int x = 0; x < 32; x++) rows[y] |= (uint32_t)((px_at(x, y) & 255) != 0) << x;
    }
    data("columns 32-63 differ %u\r\n", other);
    data_words("lines", rows, 8);
    px_m(0x147c, 0);
    px_close();
}
static void px_r18(void)
{
    static uint8_t cell[16 * 16];
    char name[48];
    if (!px_open("px_r18", 0)) return;
    px_plain_color();
    static const float lines[6][4] = {{2.5f, 8.5f, 14.5f, 8.5f}, {2.5f, 4.5f, 14.5f, 11.5f}, {8.5f, 2.5f, 8.5f, 14.5f}, {3.5f, 3.5f, 13.5f, 13.5f}, {2.25f, 8.0f, 14.0f, 9.25f}, {2.5f, 8.5f, 14.5f, 8.5f}};
    for (int k = 0; k < 9; k++) {
        px_clear(0, 0xffffff00, 0xf3);
        px_m(0x0320, k < 6);
        px_m(0x0324, k >= 6);
        px_m(0x0380, k == 5 ? 24 : 8);
        raster_begin();
        if (k < 6) { px_v(lines[k][0], lines[k][1], 1, px_white, 0, 0); px_v(lines[k][2], lines[k][3], 1, px_white, 0, 0); px_draw(NV097_SET_BEGIN_END_OP_LINES); }
        else if (k == 6) { px_v(2.5f, 2.5f, 1, px_white, 0, 0); px_v(14.5f, 5.5f, 1, px_white, 0, 0); px_v(5.5f, 14.5f, 1, px_white, 0, 0); px_draw(NV097_SET_BEGIN_END_OP_TRIANGLES); }
        else if (k == 7) { px_rect(2.25f, 2.75f, 13.5f, 13.25f, 1, px_white, 0, 0, 0, 0); px_draw(PX_QUADS); }
        else { px_rect(3, 3, 8, 13, 1, px_white, 0, 0, 0, 0); px_rect(8, 3, 13, 13, 1, px_white, 0, 0, 0, 0); px_draw(PX_QUADS); }
        for (int at = 0; at < 256; at++) cell[at] = (uint8_t)(px_at(at & 15, at >> 4) >> 24);
        snprintf(name, sizeof name, "smooth %s %d alpha 16x16", k < 6 ? "line" : "polygon", k);
        px_bytes(name, cell, 256);
        unsigned red = 0;
        for (int at = 0; at < 256; at++) red += (px_at(at & 15, at >> 4) >> 16 & 255) != 0;
        data("pixels written %u\r\n", red);
    }
    px_m(0x0320, 0);
    px_m(0x0324, 0);
    px_m(0x0380, 8);
    px_close();
}

// ---------------------------------------------------------------- R19: polygon modes, edge flags, offsets
static void px_mode(uint32_t front, uint32_t back) { px_m(0x038c, front); px_m(0x0390, back); }
static void px_r19(void)
{
    if (!px_open("px_r19", 0)) return;
    px_plain_color();
    // LINE and POINT: a triangle, a quad, a strip of two, a polygon; front and back alike, then apart.
    static const float shape[6][2] = {{4.5f, 4.5f}, {26.5f, 7.5f}, {23.5f, 27.5f}, {6.5f, 24.5f}, {3.5f, 16.5f}, {2.5f, 12.5f}};
    for (int set = 0; set < 10; set++) {
        static const uint32_t fronts[10] = {0x1b01, 0x1b01, 0x1b01, 0x1b01, 0x1b00, 0x1b00, 0x1b01, 0x1b02, 0x1b01, 0x1b00};
        static const uint32_t backs[10] = {0x1b01, 0x1b01, 0x1b01, 0x1b01, 0x1b00, 0x1b00, 0x1b02, 0x1b01, 0x1b00, 0x1b02};
        static const uint8_t kinds[10] = {0, 1, 2, 3, 0, 1, 0, 0, 1, 1}; // triangle, quad, strip, polygon
        px_mode(fronts[set], backs[set]);
        px_clear(0, 0xffffff00, 0xf3);
        raster_begin();
        const int kind = kinds[set], count = kind == 0 ? 3 : kind == 3 ? 6 : 4;
        for (int v = 0; v < count; v++) {
            const int at = kind == 2 ? (v == 0 ? 0 : v == 1 ? 1 : v == 2 ? 3 : 2) : v;
            px_v(shape[at][0], shape[at][1], 100, px_white, 0, 0);
        }
        px_draw(kind == 0 ? NV097_SET_BEGIN_END_OP_TRIANGLES : kind == 1 ? PX_QUADS : kind == 2 ? NV097_SET_BEGIN_END_OP_TRIANGLE_STRIP : NV097_SET_BEGIN_END_OP_POLYGON);
        data("front %04X back %04X kind %d: 32x32\r\n", (unsigned)fronts[set], (unsigned)backs[set], kind);
        px_bitmap(0, 0, 32, 32);
        px_flush();
    }
    // The polygon offset by mode: units 1000, each enable alone, modes point, line, fill; depth where it drew.
    px_mf(0x0384, 0.0f);
    px_mf(0x0388, 1000.0f);
    point_count = 0;
    px_clear(0, 0xffffff00, 0xf3);
    for (int mode = 0; mode < 3; mode++)
        for (int enable = 0; enable < 3; enable++) {
            px_mode(0x1b00 + (uint32_t)mode, 0x1b00 + (uint32_t)mode);
            px_m(0x0330, enable == 0);
            px_m(0x0334, enable == 1);
            px_m(0x0338, enable == 2);
            const float x = (float)(40 * (mode * 3 + enable));
            raster_begin();
            px_rect(x + 4.5f, 4.5f, x + 24.5f, 24.5f, 100, px_white, 0, 0, 0, 0);
            px_draw(PX_QUADS);
            add_point((int)x + 4, 4); // the corner pixel: in a point, on both lines, inside (or on the edge of) the face
            add_point((int)x + 14, 14);
        }
    px_depths();
    px_dump_points("polygon offset 1000: point line fill modes by point line fill enables, corner and middle (drawn at 64)");
    // Edge flags: a triangle and a quad sent by their vertices, each with its edge flag, all values; which edges' middles are drawn.
    px_plain_color();
    px_mf(0x0388, 0.0f);
    for (int at = 0; at < 10; at += at < 3 ? 3 : 6) px_m(0x1760 + (uint32_t)at * 4, 2); // no arrays
    px_mode(0x1b01, 0x1b01);
    static uint8_t edges[8 + 16];
    for (int flags = 0; flags < 8 + 16; flags++) {
        const int n = flags < 8 ? 3 : 4, bits = flags < 8 ? flags : flags - 8;
        px_clear(0, 0xffffff00, 0xf3);
        if (px_dead()) return;
        uint32_t *p = pb_begin();
        p = pb_push1(p, NV097_SET_BEGIN_END, n == 3 ? NV097_SET_BEGIN_END_OP_TRIANGLES : PX_QUADS);
        for (int v = 0; v < n; v++) {
            p = pb_push1(p, 0x16bc, (uint32_t)(bits >> v & 1));
            p = pb_push4f(p, 0x1a00 + 3 * 16, 1, 1, 1, 1);
            p = pb_push4f(p, 0x1a00, shape[v][0], shape[v][1], 100, 1);
        }
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        p = pb_push1(p, 0x16bc, 1);
        pb_end(p);
        px_idle();
        edges[flags] = 0;
        for (int v = 0; v < n; v++) {
            const int b = (v + 1) % n;
            const int x = (int)((shape[v][0] + shape[b][0]) / 2), y = (int)((shape[v][1] + shape[b][1]) / 2);
            int any = 0;
            for (int d = 0; d < 9; d++) any |= (px_at(x + d % 3 - 1, y + d / 3 - 1) & 0xff0000) != 0;
            edges[flags] = (uint8_t)(edges[flags] | any << v);
        }
        if (n == 4) { // a diagonal?
            int any = 0;
            for (int d = 0; d < 9; d++) any |= (px_at(14 + d % 3, 15 + d / 3) & 0xff0000) != 0;
            edges[flags] = (uint8_t)(edges[flags] | any << 4);
        }
    }
    px_bytes("edge flags 0-7 of a triangle, 0-F of a quad: edges drawn (bit 4 the middle)", edges, 24);
    px_mode(0x1b02, 0x1b02);
    px_mf(0x0388, 0.0f);
    px_close();
}

// ---------------------------------------------------------------- lines
static void px_listed(int x0, int y0, int w, int h) // covered pixels, "xxyy" from the cell's corner
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (px_at(x0 + x, y0 + y) & 0x00ff0000) {
                if (px_used > 112) px_flush();
                px_hex((uint32_t)x, 2);
                px_hex((uint32_t)y, 2);
            }
    px_put(' ');
}
static void px_lines(void)
{
    static const float slopes[12][2] = {{16, 0}, {16, 3}, {16, 8}, {16, 16}, {8, 16}, {3, 16}, {0, 16}, {-8, 16}, {-16, 16}, {-16, 5}, {-16, 0}, {-16, -7}};
    static const float offsets[4][2] = {{0.5f, 0.5f}, {0.53125f, 0.53125f}, {0, 0}, {0.25f, 0.75f}};
    if (!px_open("px_lines", 0)) return;
    px_plain_color();
    px_clear(0, 0xffffff00, 0xf3);
    px_m(0x0380, 8);
    raster_begin();
    for (int o = 0; o < 4; o++)
        for (int k = 0; k < 12; k++) {
            const float x = (float)(k * 48 + 24) + offsets[o][0], y = (float)(o * 48 + 24) + offsets[o][1];
            px_v(x, y, 1, px_white, 0, 0);
            px_v(x + slopes[k][0], y + slopes[k][1], 1, px_white, 0, 0);
        }
    px_draw(NV097_SET_BEGIN_END_OP_LINES);
    for (int o = 0; o < 4; o++)
        for (int k = 0; k < 12; k++) {
            data("line by %d,%d from 24 + %d/32,%d/32\r\n", (int)slopes[k][0], (int)slopes[k][1], (int)(offsets[o][0] * 32), (int)(offsets[o][1] * 32));
            px_listed(k * 48, o * 48, 48, 48);
            px_flush();
        }
    // Widths 4, 10, 12, 16, 20, 24 eighths: across, steep, slanted
    static const uint32_t widths[6] = {4, 10, 12, 16, 20, 24};
    px_clear(0, 0xffffff00, 0xf3);
    for (int w = 0; w < 6; w++) {
        px_m(0x0380, widths[w]);
        raster_begin();
        for (int k = 0; k < 3; k++) {
            const float x = (float)(k * 48 + 8) + 0.5f, y = (float)(w * 48 + 8) + 0.5f;
            px_v(x, y, 1, px_white, 0, 0);
            px_v(x + (k == 1 ? 0.0f : 12.0f), y + (k == 0 ? 0.0f : k == 1 ? 12.0f : 5.0f), 1, px_white, 0, 0);
        }
        px_draw(NV097_SET_BEGIN_END_OP_LINES);
    }
    for (int w = 0; w < 6; w++) {
        data("width %u eighths: across, down, (12,5)\r\n", (unsigned)widths[w]);
        for (int k = 0; k < 3; k++) px_bitmap(k * 48, w * 48, 32, 32);
        px_flush();
    }
    // A strip of two lines and a closed loop, added up: are shared ends drawn twice?
    px_m(0x0380, 8);
    px_clear(0, 0xffffff00, 0xf3);
    px_blend(1, 1, 0x8006, 0);
    const float dim[4] = {0.25f, 0.25f, 0.25f, 0.25f};
    raster_begin(); px_v(4.5f, 4.5f, 1, dim, 0, 0); px_v(12.5f, 4.5f, 1, dim, 0, 0); px_v(12.5f, 12.5f, 1, dim, 0, 0); px_draw(NV097_SET_BEGIN_END_OP_LINE_STRIP);
    raster_begin(); px_v(24.5f, 4.5f, 1, dim, 0, 0); px_v(32.5f, 4.5f, 1, dim, 0, 0); px_v(32.5f, 12.5f, 1, dim, 0, 0); px_v(24.5f, 12.5f, 1, dim, 0, 0); px_draw(NV097_SET_BEGIN_END_OP_LINE_LOOP);
    raster_begin(); px_v(44.5f, 4.5f, 1, dim, 0, 0); px_v(52.5f, 4.5f, 1, dim, 0, 0); px_v(52.5f, 4.5f, 1, dim, 0, 0); px_v(52.5f, 12.5f, 1, dim, 0, 0); px_draw(NV097_SET_BEGIN_END_OP_LINES);
    px_m(NV097_SET_BLEND_ENABLE, 0);
    static uint8_t cell[24 * 16];
    for (int k = 0; k < 3; k++) {
        for (int at = 0; at < 256; at++) cell[at] = (uint8_t)(px_at(k * 20 + (at & 15), at >> 4) >> 16);
        px_bytes(k == 0 ? "strip added up, 16x16" : k == 1 ? "loop added up" : "two lines added up", cell, 256);
    }
    px_close();
}

// ---------------------------------------------------------------- multisampling: 2-sample y, where depths and colors are taken
static uint32_t px_sample_depth(int mode, int px, int py, int s) // the depth of a sample by halving (or from memory)
{
    if (raster_zeta_in_memory) {
        const int x = mode == 0 ? px : px * 2 + (s & 1), y = mode == 2 ? py * 2 + (s >> 1) : py;
        return ((volatile uint32_t *)raster_zeta)[y * SURFACE_W + x] >> 8;
    }
    uint32_t low = 0, high = 0xffffff;
    px_m(NV097_SET_DEPTH_FUNC, 0x206);
    px_m(NV097_SET_DEPTH_MASK, 0);
    while (low < high && !px_dead()) {
        const uint32_t middle = (low + high) / 2;
        px_clear_rect(px, px, py, py, 0, 0, 0xf0);
        raster_begin();
        px_rect((float)px - 1, (float)py - 1, (float)px + 2, (float)py + 2, (float)middle, px_white, 0, 0, 0, 0);
        px_draw(PX_QUADS);
        if (px_sample(mode, px, py, s) & 255) high = middle;
        else low = middle + 1;
    }
    px_m(NV097_SET_DEPTH_FUNC, 0x207);
    px_m(NV097_SET_DEPTH_MASK, 1);
    return low;
}
static void px_aa2(void)
{
    static uint8_t bit[40];
    char name[64];
    if (!px_open("px_aa2", 0)) return;
    px_plain_color();
    // Two samples: a top and a bottom edge at 20 + k/32, left and right edges too.
    for (int side = 0; side < 4; side++) {
        px_aa(1, 0xffff0001, 160, 120);
        px_aa_clear(0, 160, 120);
        raster_begin();
        for (int k = 0; k < 36; k++) {
            const float edge = 20 + (float)k / 32.0f, at = (float)(4 + k * 3);
            if (side == 0) px_rect(at, edge, at + 2, 40, 1, px_white, 0, 0, 0, 0);
            else if (side == 1) px_rect(at, 10, at + 2, edge, 1, px_white, 0, 0, 0, 0);
            else if (side == 2) px_rect(edge, at, 40, at + 2, 1, px_white, 0, 0, 0, 0);
            else px_rect(10, at, edge, at + 2, 1, px_white, 0, 0, 0, 0);
        }
        px_draw(PX_QUADS);
        for (int s = 0; s < 2; s++) {
            for (int k = 0; k < 36; k++) bit[k] = (px_sample(1, side < 2 ? 4 + k * 3 : 20, side < 2 ? 20 : 4 + k * 3, s) & 255) != 0;
            snprintf(name, sizeof name, "2 samples, %s edge at 20 + k/32, sample %d", side == 0 ? "top" : side == 1 ? "bottom" : side == 2 ? "left" : "right", s);
            px_bits(name, bit, 36);
        }
    }
    // Depth and color on ramps of 1024 a pixel (color 2 a pixel): x, then y; three pixels' samples.
    for (int mode = 0; mode < 3; mode++)
        for (int down = 0; down < 2; down++) {
            uint32_t depth[12], color[12];
            const int samples = mode == 0 ? 1 : mode * 2;
            int n = 0;
            px_aa(mode, 0xffff0001, 160, 120);
            px_aa_clear(0, 160, 120);
            px_m(NV097_SET_DEPTH_FUNC, 0x207);
            raster_begin();
            const float dark[4] = {0, 0, 0, 1}, light[4] = {1, 1, 1, 1};
            const float z0 = 100000, z1 = 100000 + 128 * 1024;
            px_v(0, 0, z0, dark, 0, 0);
            px_v(128, 0, down ? z0 : z1, down ? dark : light, 0, 0);
            px_v(128, 128, z1, light, 0, 0);
            px_v(0, 128, down ? z1 : z0, down ? light : dark, 0, 0);
            px_draw(PX_QUADS);
            for (int k = 0; k < 3; k++)
                for (int s = 0; s < samples; s++) color[n++] = px_sample(mode, 20 + k * 7, 30 + k * 5, s);
            n = 0;
            for (int k = 0; k < 3; k++)
                for (int s = 0; s < samples; s++) depth[n++] = px_sample_depth(mode, 20 + k * 7, 30 + k * 5, s);
            snprintf(name, sizeof name, "mode %d %s ramp at (20,30) (27,35) (34,40): colors", mode, down ? "y" : "x");
            data_words(name, color, (unsigned)n);
            data_words("  depths", depth, (unsigned)n);
        }
    px_aa(0, 0xffff0000, SURFACE_W, SURFACE_H);
    px_close();
}

// ---------------------------------------------------------------- R20: window clipping
static void px_r20(void)
{
    char name[64];
    if (!px_open("px_r20", 0)) return;
    px_plain_color();
    static const uint32_t sets[6][4] = { // horizontal, vertical of rectangles 0 and 1
        {20u << 16 | 10, 30u << 16 | 20, 0, 0}, {20u << 16 | 10, 30u << 16 | 20, 40u << 16 | 30, 30u << 16 | 20},
        {20u << 16 | 10, 30u << 16 | 20, 25u << 16 | 15, 25u << 16 | 15}, {10u << 16 | 20, 30u << 16 | 20, 0, 0},
        {10u << 16 | 10, 20u << 16 | 20, 0, 0}, {4095u << 16, 4095u << 16, 0, 0}};
    for (int type = 0; type < 2; type++)
        for (int set = 0; set < 6; set++) {
            px_clear(0, 0xffffff00, 0xf3);
            px_m(0x02b4, (uint32_t)type);
            px_m(0x02c0, sets[set][0]);
            px_m(0x02e0, sets[set][1]);
            for (uint32_t k = 1; k < 8; k++) { px_m(0x02c0 + k * 4, sets[set][2]); px_m(0x02e0 + k * 4, sets[set][3]); }
            raster_begin();
            px_rect(0, 0, 64, 64, 1, px_white, 0, 0, 0, 0);
            px_draw(PX_QUADS);
            snprintf(name, sizeof name, "type %d set %d", type, set);
            px_box(name, 0, 64, 64);
            data("corner 0,0 %d, 10,20 %d, 20,30 %d, 21,31 %d\r\n", px_at(0, 0) != 0, px_at(10, 20) != 0, px_at(20, 30) != 0, px_at(21, 31) != 0);
        }
    px_m(0x02b4, 0);
    px_close();
}


static void px_mask(void) { gpu_mask(); } // px_errors takes PGRAPH's errors instead of pbkit's handler
static void px_unmask(void) { gpu_unmask(); }
static void px_tests(void)
{
    px_mask();
    px_chars_left = 70000;
    px_c1_product();
    px_c1_scale();
    px_c1_map();
    px_c1_chain();
    px_c1_input();
    px_c1_final();
    px_c2();
    px_c3();
    px_r1();
    px_r1_drift();
    px_r2();
    px_r3();
    px_r4();
    px_r5();
    px_r6();
    px_r7();
    px_c4();
    px_c5();
    px_c6();
    px_c7();
    px_c8();
    px_r8();
    px_r9();
    px_r10();
    px_r11();
    px_r14();
    px_r15();
    px_points();
    px_r16();
    px_r17();
    px_r18();
    px_r19();
    px_lines();
    px_aa2();
    px_r20();
    px_unmask();
}

