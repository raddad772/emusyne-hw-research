# Sections left out of the suite

The suite grew from a series of probe builds (19 through 31 for the graphics sections, earlier ones for the vertex,
pixel, system and sound sections, and 31 for `snd_voice_off`) run on a retail console and a development kit. These sections ran in some build and are not here, with the
reason. Everything else measured something and is in `tests/`, with the console's lines in `reference/`.

## Stopped the console, or might
Every section whose name ended in `_risk` wrote register values no game writes. One of them locked the console's GPU
(`px_r22_risk`, and an earlier one in `px_r5`), so all of them are gone:
`mk_dxt_border_risk`, `mk_pfifo_split_risk`, `px_c2_risk`, `px_c3_risk`, `px_c7_risk`, `px_r8_risk`, `px_r13_risk`,
`px_r22_risk`, `sy_modes_risk`, `sy_pm_risk`, `sy_smc_risk`, `tx_format_risk`, `tx_kernel_risk`, `tx_wraplin_risk`,
`wcases_risk`, `snd_A1_risk`, `snd_A4_trap_risk`, `snd_A5_risk`, `snd_A13_risk`, `snd_regs_risk`.
`snd_G4_risk` is gone too. `snd_G9_risk`, `snd_G10_risk` and `snd_G11_risk` wrote only what the DSPs' own programs
write and never stopped anything: they are here as `snd_G9`, `snd_G10` and `snd_G11`.

- `tx_lod_a`: froze a console once, cause never found.
- `off_nocull` (SET_ZMIN_MAX_CONTROL 0): never run; a value no game sets.

## Measured nothing
- `px_r12`: no pixel drew in any case.
- `tx_texgen`: every table read zero on the console in four runs.
- `tx_spec`'s 18 specular curves under an infinite viewer: zero on the console, because the probe wrote the half vector
  before registers that share its storage. `tx_spec2` measures the curves correctly; `tx_spec` keeps its spot curves.
- `tx_none`'s draws whose stage reads a disabled texture: the console drops such a draw (STATE_INVALID), so those
  tables held only the clear color.
- `tx_dot`'s SET_DOT_RGBMAPPING 5 and 6 cases: refused (DATA_ERROR); their tables repeated mapping 4.
- The voice sections `snd_A1`, `snd_A1_mix`, `snd_A2`, `snd_A2_phase`, `snd_A3`, `snd_A3_stream`, `snd_A4`, `snd_A6`,
  `snd_A7`, `snd_A8`, `snd_A9`, `snd_A11`, `snd_DLS2`: the mix they read never carried the voices' output in that
  setup.

## Replaced
- `off_title`: the console refused its B8 clear (CLEAR_SURFACE F0 on a B8 target is a DATA_ERROR), so every B8 case
  read the case before it. `off_title2` clears the target with the CPU.

## Made from games' data
Sections built from draws, programs or vertices taken from commercial games are not ours to publish:
`scenes`, `titles`, `water`, and `r15_bf2` (a game's reflection, frame to frame); `c96_door` and `c96_stream` (a
game's lighting program with its constants and vertices, and a stretch of its command stream, run on the chip: the
console computed what Emusyne does from the same input). `tx_place` ran with two more parts, a full-picture copy and a
glow shrunk and stretched back, both drawn at a game's coordinates; they are left out, and `tx_place` keeps its own
rows.
