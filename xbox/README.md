# Xbox hardware probe

One program for the original Xbox that measures the GPU (NV2A), the system chips and the APU's DSPs, and writes the
numbers to text files. Nothing has to be judged by eye. `reference/` holds what a real console wrote, section by
section, so an emulator's run can be compared with it line by line.

It was written while developing the Emusyne emulator, to settle questions games raised: how the rasterizer rounds,
what a register does with a value no document describes, which of two plausible rules the hardware follows.
`HARDWARE_NOTES.md` sums up what the console showed; `REMOVED.md` lists sections from the earlier probe builds that
are not here, and why.

## What it measures
Sections run in this order (names as they appear in the output and in `reference/`):

| Area | Sections | Source |
|---|---|---|
| Start-up state (first) | sy_early | tests/system/machine.h |
| Vertex unit | readback, rdi, mac, ilu, arl, fetch, arl_s1 | tests/vertex/vertex_unit.h |
| Depth | wcases, zmodes, z24_end, z24_title | tests/raster/depth_range.h |
| Pixel, combiners | px_c1_* .. px_c8, px_r1 .. px_r20, px_lines, px_points, px_aa2 | tests/pixel/pixel.h |
| GPU front end | sy_dma_get, mk_pfifo_shadow, mk_report_dma, mk_overlap | tests/system/gpu_frontend.h |
| System | sy_cpuid, sy_vblank, fields, sy_ptimer .. sy_mxcsr, mk_e9 | tests/system/system.h |
| System, open questions | sy_port61, sy_tray (reads sector 0 of the DVD drive: a disc in the tray spins up), sy_hdd_info (not yet run on a console) | tests/system/machine.h |
| Processor timing | tm_rep, tm_fpu, tm_branch, tm_div, tm_int (not yet run on a console) | tests/system/cpu_timing.h |
| Textures, fixed pipeline | tx_* | tests/textures/textures.h |
| Current values | imm_diffuse, imm_shadow, imm_fetch | tests/vertex/current_values.h |
| Polygon offset, clip range | off_cal, off_ends, off_title2 | tests/raster/depth_range.h |
| Rasterizer | r15_edges, r15_depths, r15_w, r15_textures, r15_quads | tests/raster/rasterizer.h |
| Textures, later | tx_csc, tx_lodbias, tx_edge, tx_edge_sw, tx_under, pts_size, tx_place | tests/textures/textures.h |
| Transform constants | xf_context, xf_reset, pg_regs | tests/vertex/transform_constants.h |
| Graphics contexts, resets | inherit (before the video mode is set), ctx_load, pmc_clear | tests/vertex/graphics_context.h |
| 2D textures in cube-map modes | tx_cube2d | tests/textures/cube_2d.h |
| Clipping behind the eye, the w-buffer's end | w_straddle, w_limit | tests/raster/clipping.h |
| Shared edges, depth ties | fill_rule, depth_tie | tests/raster/coverage.h |
| Rounding in filters and combiner stages | cmb_round (not yet run on a console) | tests/pixel/rounding.h |
| Blending | bl_x8 | tests/pixel/pixel.h |
| Sound (APU DSPs) | snd_voice_off, then snd_* | tests/sound/sound.h |
| The encoder in each video mode (last; only when asked for by name) | sy_modes (not yet run on a console) | tests/system/machine.h |

Each test file starts with a comment on what its sections measure and how to read their lines. A whole run takes
about five minutes on a console.

## Download
Every push to `main` is built by GitHub Actions and published as the
[latest release](https://github.com/raddad772/emusyne-hw-research/releases/tag/latest): `xbox-hw-probe.zip` holds the
console build (`xbox-hw-probe/default.xbe`), `xbox-hw-probe-emulator.zip` the emulator build (`PROBE_EMULATOR`).

## Build
It builds with [nxdk](https://github.com/XboxDev/nxdk):

```sh
export NXDK_DIR=/path/to/nxdk PATH=$NXDK_DIR/bin:$PATH   # clang and lld on PATH too
./build.sh                      # bin/default.xbe and xbox-hw-probe.iso
./build.sh -DPROBE_NO_SOUND     # options go to the compiler
```

Options:
- `PROBE_NO_GRAPHICS`, `PROBE_NO_SYSTEM`, `PROBE_NO_SOUND`: leave out a whole area.
- `PROBE_ONLY=",a,b,"` / `PROBE_SKIP=",a,b,"`: run only, or skip, the sections named (commas around every name), e.g.
  `./build.sh '-DPROBE_SKIP="\",sy_pad,sy_hdd,\""'`.
- `PROBE_ALSO=",sy_modes,"`: adds `sy_modes` to the run. It is in no run unless named (here, in `PROBE_ONLY`, or in
  `probe-select.txt`): it sets the console's other video modes, and doing that locked a console in an earlier build
  (`REMOVED.md`).
- `PROBE_EMULATOR`: leaves out the few reads an emulator is likely not to model and stop at (GPU error detail
  registers, parts of the APU's register space, `pg_regs`' register reads). Use it for emulator runs; a console run
  should not.

The Makefile runs `tools/sections.sh` first: it lists every section name in the sources (into `sections.inc`), which
gives the progress line its total.

At run time, a `probe-select.txt` beside the XBE with lines `only NAME` and/or `skip NAME` (a trailing `*` matches a
prefix: `skip snd_*`) selects sections without rebuilding. A line `also sy_modes` adds `sy_modes` to the run, and
`only sy_modes` runs it alone; a prefix does not ask for it.

## Run it on a console
1. Copy `bin/default.xbe` into a new, empty folder on the hard disk (for example `E:\Apps\xbox-hw-probe`) and start it
   from there; it writes its files beside itself (or to the root of E: if it cannot).
2. Leave one controller plugged in. The screen shows the section running, its number of the total and the time so
   far (`[53/132] sy_cpuid  0:19`), and may flicker. On an HDTV pack it switches to 480i near the start, the mode the
   reference was measured in.
3. In a run that asks for `sy_modes` (see Options), it sets each video mode the AV pack lists for a moment near the
   end, then the probe's own mode again; the screen may go blank or out of sync meanwhile.
4. It is done when pages of text appear ending in `-- end --`. A and B turn pages; LT + RT + Back + Start returns to
   the dashboard.

It writes `probe-data.txt` (every section's raw lines), `probe-results.txt` (the screen lines) and `probe-state.txt`
(each section's start and end, `progress N/TOTAL NAME M:SS` lines, and the steps inside long sections). The data file
is saved after every section, so a run that stops keeps everything measured before it. If a section stops the console,
switch it off and on and start the probe again from the same folder: it skips the section that stopped it (a
`stopped ...` line carries that forward until a run completes). `pg_regs` reads the GPU's registers in blocks of 64
and saves each block as it goes; a block that stops the console is skipped on the next run, in all four of its read
sets, and the rest of the section runs. It writes nothing else to the disk, and nothing to the EEPROM or flash; the files hold no
serial number, MAC address or key.

## Run it in an emulator, and compare
Build with `-DPROBE_EMULATOR`, run the XBE or ISO until `-- end --`, and take `probe-data.txt` from the emulated hard
disk (or out of guest RAM: the data text is one contiguous block starting with the line
`Xbox hardware probe 1.0 data`). Then:

```sh
python3 tools/compare.py RUN/probe-data.txt --summary        # one line a section
python3 tools/compare.py RUN/probe-data.txt --section tx_*   # differing lines, sections by prefix
```

A difference is not always the emulator's: timing sections (clock counts, `sy_*` rates) vary from run to run on a
console too, and a few tables depend on state left by the sections before them.

## The reference
`reference/NAME.txt` is the console's output for section NAME, with two header lines saying which run and which
machine it came from. Most sections were measured on one retail console (kernel 1.0.5838.1, HDTV pack, a
1.2/1.3-class board); `pts_size`, `xf_context`, `xf_reset`, `tx_edge_sw`, `snd_voice_off`, `inherit`, `ctx_load`,
`pmc_clear`, `tx_cube2d`, `w_straddle`, `fill_rule` and `depth_tie` on a development kit (debug kernel
1.0.4627.32769, HDTV pack); `tx_cube2d` and `w_straddle` gave the same lines on the retail console later. All of it
comes from runs of the probe builds this suite was made from. `cmb_round`, `sy_early`, `sy_port61`, `sy_tray`,
`sy_hdd_info`, `sy_modes` and the `tm_*` sections have not been run on a console yet and have no reference. One machine is one machine: a rule here may differ on another board revision. Results from other
consoles are welcome.

On a debug kernel the sound start-up looks for the voice mix before it starts AC97 output, because on the development
kit starting AC97 slowed the APU's sample counter to about a twentieth and nothing was mixed; a retail kernel starts
AC97 first, as when its references were measured.
