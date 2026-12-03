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
| Vertex unit | readback, rdi, mac, ilu, arl, fetch, arl_s1 | tests/vertex/vertex_unit.h |
| Depth | wcases, zmodes, z24_end, z24_title | tests/raster/depth_range.h |
| Pixel, combiners | px_c1_* .. px_c8, px_r1 .. px_r20, px_lines, px_points, px_aa2 | tests/pixel/pixel.h |
| GPU front end | sy_dma_get, mk_pfifo_shadow, mk_report_dma, mk_overlap | tests/system/gpu_frontend.h |
| System | sy_cpuid .. sy_mxcsr, mk_e9 | tests/system/system.h |
| Textures, fixed pipeline | tx_* | tests/textures/textures.h |
| Current values | imm_diffuse, imm_shadow, imm_fetch | tests/vertex/current_values.h |
| Polygon offset, clip range | off_cal, off_ends, off_title2 | tests/raster/depth_range.h |
| Rasterizer | r15_edges, r15_depths, r15_w, r15_textures, r15_quads | tests/raster/rasterizer.h |
| Sound (APU DSPs) | snd_* | tests/sound/sound.h |

Each test file starts with a comment on what its sections measure and how to read their lines. A whole run takes
about five minutes on a console.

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
- `PROBE_EMULATOR`: leaves out the few reads an emulator is likely not to model and stop at (GPU error detail
  registers, parts of the APU's register space). Use it for emulator runs; a console run should not.

At run time, a `probe-select.txt` beside the XBE with lines `only NAME` and/or `skip NAME` (a trailing `*` matches a
prefix: `skip snd_*`) selects sections without rebuilding.

## Run it on a console
1. Copy `bin/default.xbe` into a new, empty folder on the hard disk (for example `E:\Apps\xbox-hw-probe`) and start it
   from there; it writes its files beside itself (or to the root of E: if it cannot).
2. Leave one controller plugged in. The screen shows the section running and may flicker. On an HDTV pack it switches
   to 480i near the start, the mode the reference was measured in.
3. It is done when pages of text appear ending in `-- end --`. A and B turn pages; LT + RT + Back + Start returns to
   the dashboard.

It writes `probe-data.txt` (every section's raw lines), `probe-results.txt` (the screen lines) and `probe-state.txt`.
If a section stops the console, switch it off and on and start the probe again from the same folder: it skips the
section that stopped it. It writes nothing else to the disk, and nothing to the EEPROM or flash; the files hold no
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
`reference/NAME.txt` is the console's output for section NAME, with two header lines saying which run it came from.
Every section was measured on the same console (kernel 1.0.5838.1, HDTV pack, a 1.2/1.3-class board), in runs of the
probe builds this suite was made from. One console is one console: a rule here may differ on another board revision.
Results from other consoles are welcome.
