# Emusyne hardware research

Hardware probes, and what real consoles answered when they ran them. They were written while developing the
[Emusyne](https://codeberg.org/raddad772/emusyne) emulator, to settle what games needed settled, and are offered here
for other emulator authors: compile them, run them on your hardware or in your emulator, and compare.

They were written mostly with an LLM, which is why they live here rather than beside Emusyne.

## Systems
- [`xbox/`](xbox/): the original Xbox. GPU (NV2A) rasterizer, depth, combiners, textures and fixed pipeline; vertex
  unit; system chips and timing; the APU's DSPs. One program, the console's results per section, a compare tool and
  notes on what the console showed.

A current build of each probe is in the [latest release](https://github.com/raddad772/emusyne-hw-research/releases/tag/latest),
rebuilt on every push.

More systems will follow.

## License
- **The probes' code** may be used under either the PolyForm Noncommercial License 1.0.0 or the GNU GPL version 2 or
  later, your choice. In plain words: compile and run them freely for noncommercial use, and GPL projects may take the
  code under the GPL. See `LICENSE`.
- **The measured results and the notes** (`*/reference/`, `*/HARDWARE_NOTES.md`) may be used by anyone, commercial
  emulators included, with credit: Creative Commons Attribution 4.0, attribution "Emusyne hardware research,
  raddad772". See `LICENSE-DATA`.
