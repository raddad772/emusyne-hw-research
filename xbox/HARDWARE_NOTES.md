# Original Xbox: what the probes measured

Rules read off the console's numbers in `reference/`. Two machines were measured: a retail console (kernel
1.0.5838.1, an HDTV pack, a 1.2/1.3-class board; the video encoder answers at 8Ah) for most sections, and a
development kit (debug kernel 1.0.4627.32769, an HDTV pack) for `pts_size`, `xf_context`, `xf_reset`, `tx_edge_sw`
and `snd_voice_off`; each reference file's second line says which. A rule here was settled by data unless it says
"hypothesis". Section names in brackets point at the reference files.

## Rasterizer and depth
- **Triangles reaching behind the eye** (corners given with w < 0): with one corner behind, the triangle covers the
  same pixels whatever that corner's w (-1, -0.25, -4, -0.001, and with the other corners' w 4 or 0.25); with two
  behind, a small part; with all three behind, nothing. A corner at w = +0.001 draws as with all w at 1
  (`w_straddle`: 1500, 229, 0 and 3175 of 12288 sampled pixels, on both machines).
- **Shared edges:** two triangles sharing an edge cover every pixel along it exactly once, in all 204 cases: vertical,
  horizontal, both diagonals, 4:1 and 1:4 edges, moved across a pixel in 1/16 steps, either winding: no gaps, no
  pixel covered twice. A pixel whose centre lies exactly on the edge goes to the triangle on the edge's right, or below
  it for horizontal and shallow (1:4) edges, whichever triangle's winding (`fill_rule`).
- **Depth ties:** a plane drawn again by the same two triangles, vertices in the same order, ties exactly (EQUAL
  passes 8192 of 8192). Rotating each triangle's vertices moves 87 pixels by a step (63 nearer, 24 farther); drawing it
  by the quad's other diagonal moves 277 (254 nearer, 23 farther), so a pixel's depth depends on which triangle covers
  it and its vertex order (`depth_tie`).
- **Positions:** each corner is truncated to 1/16 pixel before setup, and depths are floored, not rounded
  (`r15_depths`: 128 of 128 depths exact under that rule).
- **Texture coordinates start from the truncated corner:** what a corner has under 1/16 pixel is dropped for the
  texture coordinates too, not only for coverage. With the first corner at 64 + f (f in 64ths) and the coordinate
  rising 1, 2 or 8 texels a pixel, across and down, every pixel reads what the corner cut to 1/16 gives: f = 1/64 to
  3/64 reads as 0, 31/64 as 28/64, 33/64 to 35/64 as 32/64 (576 of 576 pixels within 2/255; the corner as given would
  give 240 of them). So a corner at .53125 reads the same coordinates as one at .5 (`tx_place`).
- **Depth between two steps** floors: a ramp from 1000 to 1001 across 64 pixels reads 1000 until the last pixel
  (`r15_depths`).
- **Polygon offset units** are floored to whole depth steps (toward minus infinity) before they are added
  (`off_cal`).
- **Near/far culling (SET_ZMIN_MAX_CONTROL bit 0)**, with a zeta buffer bound or not:
  - the depth before the polygon offset is culled outside [clip min, clip max] strictly, with no slack, even when
    ZCLAMP_EN is set (`off_ends`: a quad one unit under clip min is culled under both controls);
  - the depth after the offset is tested per pixel: culled outside the range without ZCLAMP_EN, clamped into it with
    it (`off_ends` ramps: exactly the one column past the end is culled);
  - **a B8 color target clamps the offset depth whatever ZCLAMP_EN says**; G8B8 and 32-bit targets cull it, with the
    zeta buffer at offset 0 or bound, and whatever the color mask (`off_title2`).
- A depth of 2^24 or more is culled even with ZCLAMP_EN (`z24_end`).
- **A w-buffer's end** (fixed point, CONTROL0 00110001h): a quad of one w stores that w up to 16777215 (16777200
  stores FFFFF0h). From w = 2^24 on (16777216, 16777218, 16777472, 2^25) it is culled under SET_ZMIN_MAX_CONTROL 1,
  and drawn with FFFFFFh stored under 11h (ZCLAMP_EN): every pixel, either way. A w past the end is clamped where a z
  past it is culled (`w_limit`).
- CLEAR_SURFACE with the color bits F0h on a B8 target is refused with a DATA_ERROR.

## Vertex unit
- ARL is a plain floor (`arl`, 192 of 192 words).
- NORMAL3S (S1) attributes are (2s + 1) / 65535; CMP components are widened to 16 bits first (`arl_s1`).
- UB attributes are n / 255 rounded toward zero, never above n / 255 (`arl_s1`).
- The MAC unit rounds toward zero (`mac`).
- **Fixed-function work and the transform constants:** switching between fixed function and programs, and
  fixed-function draws (lit or unlit), change no constant row. Fixed-function state methods do write rows: light n's
  local position c40+n (with z copied into w), its spot direction c48+n, the eye position c56, the fog plane c57,
  texture stage n's texgen planes c64+8n to c67+8n and its texture matrix c68+8n to c71+8n. Back lights,
  materials, scene ambient, fog parameters, specular and point parameters and the eye direction write no row
  (`xf_context`).
- **A PGRAPH reset** (PMC_ENABLE's PGRAPH bit off, then on, as Xbox Direct3D does when it sets the device up again)
  keeps all 192 transform-constant rows and the vertex program memory: a program left at slot 100 runs the same after
  a reset and a fresh setup without being sent again (`xf_reset`).
- **At a program's start** (launched from the dashboard) PMC_ENABLE reads 01110000h: PGRAPH and PFIFO are off. Once
  PGRAPH is switched on, rows c96-c191 all read 0 (`inherit`).
- **A graphics context load replaces the constants only for a 3D context.** Loading a context (CHANNEL_CTX_STATUS 1)
  whose image's word 0 has bit 0 clear takes no row; with bit 0 set it takes all 192 rows from the image (offset
  231Ch, 16 bytes a row, words w, z, y, x) into both RDI banks, 17h and CCh. A save (STATUS 2) with CTX_USER 0 writes
  nothing to the image. A row written through RDI 17h leaves bank CCh as it was (`ctx_load`).
- **PMC_ENABLE resets keep the constants:** PGRAPH off for 78.84 ms, PFIFO off briefly or for 78.84 ms, and a title
  launch's sequence (01110000h, 78.779 ms, FFFFFFFFh twice, then PGRAPH's bit off and on) each leave all 192 rows as
  they were. PMC_ENABLE keeps the bits 13111113h of FFFFFFFFh (`pmc_clear`).
- **A program's point size (oPts)** is capped at 63 pixels across, as the fixed function's sizes are; SET_POINT_SIZE
  does not scale it (`pts_size`).
- An inline vertex (immediate mode) sets attribute 3's current value; after array draws, the current value is that of
  the last vertex fetched (`imm_diffuse`, `imm_fetch`).

## Textures and the fixed pipeline
- **A 2D texture in a cube-map mode** is addressed with the face's own coordinates divided by the major axis, left in
  -1..1 (not mapped to 0..1), through the stage's wrap or clamp: +x (-z, y), -x (z, y), +y (x, -z), -y (x, z),
  +z (x, y), -z (-x, y). Ties go to x, then y; a zero vector reads (0, 0); the vector's length does not matter. All
  3132 directions, under wrap and clamp (`tx_cube2d`, on both machines).
- **Bump matrix:** SET_TEXTURE_SET_BUMP_ENV_MAT's four entries are s's and t's du coefficients, then t's and s's dv
  coefficients: s' = s + m0 du + m3 dv, t' = t + m1 du + m2 dv (`tx_bump_entries`). du and dv are signed bytes / 128
  whatever the filter's sign bits say (`tx_bump`).
- **Shadow maps:** each texel the filter weighs is compared, then the results are filtered (percentage-closer). The
  reference is R / Q with its sign; in the integer formats it is floored. The 24-bit format's greatest depth compares
  equal to a reference at or past it (`tx_shadow`).
- **Address mode 5** behaves like GL_CLAMP: the coordinate is clamped to [0, size] and the bilinear filter reaches the
  border color, so the edge reads half edge texel, half border (`tx_wrap`, `tx_wrap_v`). Cylinder wrap (ADDRESS bits
  4, 12, 20) takes the short way across the seam.
- **Fog** is computed per pixel from a perspective-correct distance. With x = k0 + k1 d: linear x - 1, exp
  2^(16(x - 1.5)), exp2 2^(-32(x - 1.5)^2); the linear output is floor(255 f + 63/1024). The planar generator 3 takes
  no absolute value (`tx_fog`).
- **Specular and spot curves** are one shape: clamp((x + k0) / (k1 x + k2)). An infinite viewer uses the first set
  with x = N.H (unclamped, gated on N.L >= 0); a local viewer the second set with x = (N.H)^2 (`tx_spec`, `tx_spec2`).
- **Color key** compares the key with the texel's stored bits (a 16-bit key for 565), keys each texel before
  filtering, and before alpha kill (`tx_key`).
- **Anisotropy:** level = log2(max(major / 2^aniso, minor)), with 2, 4 or 8 bilinear taps along the major axis
  (`tx_aniso`).
- A linear (rectangle) texture always filters with its MAG filter (`tx_lod_b`).
- **Nearest filter at a texel edge:** where a pixel's coordinate lands exactly on an edge, the texel is the floor on
  the 1/256 grid, every pixel, for linear textures (`tx_edge`, on both machines) and swizzled ones (`tx_edge_sw`).
- **Nearest filter just under a texel edge:** any coordinate under an edge picks the texel below, down to the
  smallest distance measured, 1/64 of a 1/256 step (1/16384 texel); on the edge or over it picks the texel above. Every
  row, linear and swizzled, u and v, rising and falling, gave one answer for all its pixels, so the pick is not rounded
  to the 1/256 grid first: the sampler keeps more than 8 fraction bits. A 512-texel coordinate k/512 - 1e-6
  (normalized) picks texel k - 1 (`tx_under`).
- **Nearest filter on texel edges across a whole picture:** a 640x480 linear texture drawn 1:1 by two triangles, the
  corners .5 or .53125 past the pixel grid and the coordinates on texel edges, so that every pixel's center falls
  exactly on an edge, reads the texel to the left in 27223 of 99856 sampled pixels (27%) and the texel above in 36333
  (36%), the same counts for both corners: over 640 pixels the interpolated coordinate falls a little under the edge
  here and there, where `tx_edge`'s 256-pixel quads picked the floor at every pixel. With the coordinates 1/64 texel
  or more past the edges, or on texel centers, every pixel reads its own texel. Measured on the retail console by a
  full-picture copy in probe build 41 that is not in this suite, so there is no reference file.
- SET_TEXTURE_FILTER's LOD bias (bits 12:0, signed, in 256ths) is applied in full, down to -5.0 (`tx_lodbias`).
- **Color space conversion (CONTROL0 COLOR_SPACE_CONVERT):** the combiners see the YUV texture's Y, Cb and Cr; the
  conversion to RGB is applied to the combiners' output (`tx_csc`).
- YUV textures are filtered before conversion (`tx_yuv`).
- Quincunx and Gaussian kernels: 5 taps and 3x3 (1-2-1) (`tx_kernel`).
- DXT1 three-color blocks are dithered with a fixed 4x4 pattern anchored to the texel, not the screen
  (`tx_dxt_dither`); colors are expanded from 565 first.
- PASS_THROUGH outputs floor(255 x + 63/1024) (`tx_coords`).
- A palette's length is ignored: indices past it read the memory after it (`tx_palette`).
- Points draw one pixel smaller than their size (`tx_points`).
- A draw whose shader stage reads a disabled texture is dropped (STATE_INVALID) (`tx_none`).
- SET_DOT_RGBMAPPING 5 and 6 are refused with a DATA_ERROR (`tx_dot`).
- A cube map's zero direction reads +X face texel (0, 0) (`tx_cube`).

## Filters and combiners
- Hypothesis, until `cmb_round` has run on a console: the pipeline rounds to a whole 255th, halves up, after every
  texture filter and after every general combiner stage, the x/2 output mapping included. A chain of 2:1 box shrinks
  (bilinear at the corner four texels share, each level drawn from the one before) then rounds at every level and
  carries no fraction from one level to the next. Earlier sections agree with the stages' part and with the filter's
  8 bits: a texel halved N times and then doubled N times by general stages reads its value rounded up to a multiple
  of 2^N, for N 1 to 4 (`px_c1_scale`, the halves rows), and a texel filtered between n and n + 1 reaches the
  combiners in whole 255ths (`px_c1_input`).

## Blending
- An X8R8G8B8 target's destination alpha reads as 1 whatever its X byte holds; a blended pixel's X byte is written
  00, and pixels outside the draw keep theirs. An A8R8G8B8 target reads its stored alpha (`bl_x8`).

## System
- The CPU's TSC runs at 733.333 MHz and the ACPI PM timer at 3.375 MHz (`sy_ptimer`, `snd_A13`).
- **Field rate** (480i on the HDTV pack): the raster counter (600808h) runs through lines 0-524 and starts again
  59.9405 times a second by the ACPI timer (600 periods in 33783517 ticks, 10.0099 s); over the same periods the TSC
  counts at 733.3333 MHz (`fields`). The TSC and the timer keep their nominal ratio, so 59.9405 Hz, 7 ppm above
  NTSC's 60/1.001, is this unit's display clock running fast against them: a property of the unit as much as a rule.
- CPUID leaf 0 reports 2 as the highest leaf; this console's stepping is 68Ah (`sy_cpuid`).
- The hard disk's bus-master DMA takes about 13.3 us plus bytes / 99.7 MB/s for reads that follow on (`sy_hdd`).
- In 480p the field pin is constant; in 480i it is a once-a-frame pulse (`preamble` field lines, `sy_vblank`).
- This unit's RTC crystal runs 19.7 ppm slow against the PM timer: a property of the unit, not a rule.

## Sound (APU DSPs)
- A REP whose count register is 0 runs its instruction zero times (`snd_G10`).
- A taken jump, branch or call at a DO loop's last address still steps the loop counter (`snd_G10`).
- Circular DMA rings start on a whole doubleword in format 1 too (`snd_rings`).
- XGSCNT steps one sample at a time, at 48 kHz (`snd_A13`).
- **Stopping a voice:** VOICE_OFF and VOICE_PAUSE stop a playing voice dead: its output is unchanged for the frame
  the method lands in, then zero in every sample of the next, with no fade out. A paused voice comes back at full
  level in its first frame after the resume, with no fade in. The same 8 or 24 samples into a frame
  (`snd_voice_off`).
- Hypothesis: the GP and EP charge clocks per instruction and catch up on frames they owe after a stall (`snd_T`,
  `snd_EP`, `snd_G11`).
