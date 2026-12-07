// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// tx_cube2d: a 2D texture read in a cube-map mode. Stage 0 in CUBE_MAP mode on a 64x64 2D texture (the cube map bit
// clear) whose texel (x, y) is A=FF R=80 G=4x+2 B=4y+2, nearest: which texel each direction reads. Directions: the 27
// of the lattice -1..1 (the ties), then for each face (+x -x +y -y +z -z) the major axis +-1 and the two others in 16
// steps of 1/8 from -15/16 (256 a face, the first minor axis the faster), then +x's (1, .3, -.6) times 1/2, 2, 8 (does
// the length matter?). Under wrap, then clamp (to the edge). Out: RGB of each cell.
// Nothing risky: draws and reads, as every texture section.
static uint32_t cube2d_p;
static void cube2d_cells(void)
{
    unsigned k = 0;
    for (unsigned n = 0; n < 27; n++) tx_cell(k++, (int)(n % 3) - 1, (int)(n / 3 % 3) - 1, (int)(n / 9) - 1, 1);
    for (unsigned face = 0; face < 6; face++) {
        const unsigned major = face / 2, first = (major + 1) % 3, second = (major + 2) % 3;
        for (unsigned b = 0; b < 16; b++)
            for (unsigned a = 0; a < 16; a++) {
                double v[3];
                v[major] = face & 1 ? -1 : 1;
                v[first] = -15.0 / 16 + a / 8.0;
                v[second] = -15.0 / 16 + b / 8.0;
                tx_cell(k++, v[0], v[1], v[2], 1);
            }
    }
    static const double lengths[3] = {0.5, 2, 8};
    for (unsigned n = 0; n < 3; n++) tx_cell(k++, lengths[n], 0.3 * lengths[n], -0.6 * lengths[n], 1);
}
#define CUBE2D_CELLS (27 + 6 * 256 + 3)
static void tx_cube2d(void)
{
    if (!tx_begin("tx_cube2d")) return;
    uint32_t *at = (uint32_t *)tx_alloc(64 * 64 * 4, &cube2d_p);
    for (uint32_t y = 0; y < 64; y++)
        for (uint32_t x = 0; x < 64; x++)
            at[tx_swizzle(x, y, 0, 6, 6, 0)] = 0xff800000u | (x * 4 + 2) << 8 | (y * 4 + 2);
    tx_stages(3, 0, 0, 0); // CUBE_MAP
    for (int clamp = 0; clamp < 2; clamp++) {
        tx_bind(0, cube2d_p, tx_format(0x06, 1, 6, 6), clamp ? 0x00030303 : 0x00010101, TX_ON, 0, TX_NEAREST, 0);
        tx_clear();
        cube2d_cells();
        tx_draw();
        tx_hex_px(clamp ? "clamp: 27 lattice, 6 faces x 256, 3 lengths: RGB" : "wrap: 27 lattice, 6 faces x 256, 3 lengths: RGB",
                  0, CUBE2D_CELLS, 0x00010101);
        poll_pads();
    }
    out("2D as a cube map: written");
    tx_end("tx_cube2d");
}

