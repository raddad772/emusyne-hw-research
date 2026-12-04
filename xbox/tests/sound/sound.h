// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The APU's two DSP cores (the GP and the EP): their speed, the frame protocol, their DMA engine, loop ends and odd
// instructions, what they read at unusual addresses, and the APU's sample counter and registers. Run by main.c's
// sound_tests() (sound_sections() below) once the APU is up as DirectSound brings it up (harness/apu.h), the probe's
// own GP program running, the sample counter on and AC97 playing silence. Every DSP program here is assembled word by
// word in C and scratch-booted (RST 0, then 1 with the mailbox words X:10-2F cleared, then released); each writes its
// own mark to X:10, and X:1D = 5E5E5E after a stack error, 11EE60 after an illegal instruction. A program that waits
// for frames writes X:FFFFC4 = 1 (frame done) before its first wait: a program that waits first never sees a frame.
// Sections run in this order: snd_voice_off (from sound_tests(), before the rest), snd_frames, snd_T, snd_G1, snd_G3,
// snd_G2, snd_EP, snd_G7, snd_A13, snd_rings, snd_G10, snd_regs, snd_G9, snd_A13_modes, snd_G11.
//
// Each section's lines are in probe-data.txt between "#### NAME" and "#### end NAME". Numbers are hex unless said.
// Shared line forms:
//   word lists (sd_dump): "label n:" then n 24-bit words, 24 items a line (continuation lines start "  "): "v" one
//     word, "v*n" n equal words, "v+d*n" n words from v, each d more than the one before (mod 2^24).
//   register lines (sd_regs): "WHEN FECTL f SECTL s ISTS i IEN e XGS x GP g EP p FEfree n lists l l ... DEC a/b" =
//     registers 1100h, 2000h, 1000h, 1004h, XGSCNT 200Ch, the GP's and EP's reset registers (3FFFCh, 5FFFCh), the
//     front end's free space 20010h, the nine list registers 2054h-2074h, then 1300h/1304h.
//   window lines (sd_window): "NAME: us U xgs X gp G over O ep E voice V fifo A>B ists I fectl F secTl S" = what moved
//     in a timed wait: U its length in us (decimal), X the XGSCNT advance, G and E the GP's and EP's frame counts
//     (X:11) advance, O GP frames whose successor had started before the program's work was done, V a playing
//     voice's cursor advance (0 when none), 302Ch before > after, and ISTS, FECTL, SECTL at the end (decimal except
//     the last four).
//   "frames: coming|none (step k)": printed when the frame check (sd_frames_ok) changes its answer; k is what brought
//     frames back to the GP's frame-counting program: 0 a fresh boot of it, 1 the sample counter off and on, 2 the
//     front end halted and freed, 3 the whole bring-up again, -1 nothing. "... after: frames come|do not come" ends
//     the sections whose cases may stop a core or the front end.
//   T rows: "T GP|EP NAME: instr I passes P tsc T xgs X X:1D e" (decimal but e) = a hardware loop of P passes of a
//     body of I instructions (the last a NOP), timed from the CPU: T TSC ticks (733.33 MHz, polled every 10 us; 0 =
//     it did not end), X the XGSCNT advance. ns an instruction = T / (I x P x 0.73333).
//
// snd_frames: whether frames reach the GP. Register lines "at the start" and "at the end"; windows "the program in the
//   GP" (100 ms, the probe's own program, which counts frames), "the GP in reset" (20 ms) and "protocol" (100 ms, a
//   program that waits for each frame start, clears it and writes FFFFC4 = 1); "GP X:10 m X:11 n X:0-3 ..." = the
//   first program's mark (C0FFE4 the probe's own), its frame count and X:0-3. ~150 frames in 100 ms = 32 samples at
//   48 kHz a frame.
// snd_T: the GP's speed. One T row a body: nop15/nop31 NOPs; 16 (8 for the pairs) of xy16 parallel X and Y reads,
//   mac16, macxy16 both, move#long16 a 2-word immediate move, xram16/yram16 RAM reads, mix16 X:1400 (the mix
//   buffer), c00-16 its X:C00 alias, xwrite16/mixwrite16 writes, pmove16 P reads, do8x2nop a DO #8 of 2 NOPs,
//   rep16nop REP #16 of a NOP, jmp16, jcc-not16 untaken jumps, jclr-io-16 a taken JCLR on X:FFFFC5, movep-io16 reads
//   of FFFFC5, jsr-rts8, agu8 an address register used right after it is set, acc-store8 an accumulator stored right
//   after a MAC, div16, poll8 (snd_G3's poll pass), long16 L: moves, add#16 a 2-word immediate add. "T: again
//   without FFFFC4" = the first row did not end, so the rows are rebuilt without the frame-done write. Last row:
//   "nop31 x4", 400000 passes.
// snd_G1: does FFFFC4 = 1 stall the GP until the next frame? A loop counts its passes (4 instructions; 8 in the
//   "after" cases) between frame starts for 64 frames, with FFFFC4 = 1 written at each frame start, or after 100 or
//   2000 passes. Per case: "G1 CASE: ended|no end, frames F X:1D e"; " passes a frame 64:" the passes between
//   frame starts; " passes at C4 64:" the pass count at each write ("after" cases); " us:X12 t:v ..." 48 samples of
//   the pass counter (hex) as the CPU saw it, t in us. Large counts after the write = the core is not stalled.
// snd_G3: the GP's DMA. "G3 WAY N words: passes a b c tsc t1 t2 t3" (decimal) = three runs of a one-node transfer of
//   N words: a-c the GP's poll passes (inc b / jclr #7,x:$ffffc5: 2 instructions) from start to the end-of-chain
//   bit, t1-t3 TSC ticks for the whole (0 = no end). WAY: scratch15 a linear transfer to (out) or from (in) scratch
//   memory, scratch14 a circular one, fifo0 FIFO 0; fmt the node's item format (a count of 1 is left out for
//   format 1). Also "G3 empty" (a chain that starts at its end bit: the poll loop's floor), "G3 K nodes of 32 words
//   out" (chains of 2-16 nodes) and "G3 64 words out across a page".
// snd_G2: the GP's speed while DMA runs. "G2 out|in BODY: rounds of R instr P tsc T (48 x 1024 words)" (decimal) =
//   a 48-node chain of 1024 words each while the GP runs rounds of R instructions (100 loop passes of 8 of BODY:
//   nop, x read, y read, mix read, mac; "poll only" = the 2-instruction poll alone): P rounds by the chain's end,
//   T TSC ticks for the chain. Two runs a body; compare with the T rows' rates.
// snd_EP: the EP. Windows "G8 the EP in reset" (as the bring-up leaves it), "G8 the EP keeping the protocol" (a
//   program taking every frame it sees and writing FFFFC4 = 1), then after its T rows "G8 the EP's loop done, no
//   frames taken", "G8 the EP at RST 1", "G8 the EP at RST 0". "EP X:10 m P:0-3 ..." = the EP's mark and first
//   words before; "G8 gp:ep g:e ..." = the GP's frame count at each of up to 24 changes of the EP's (decimal);
//   "T EP ..." rows as snd_T's, on the EP. The EP is left at RST 1.
// snd_G7: the EP's Y space 0-1FFF as the EP reads it (a copy program; Y:0-FF filled first with 5A0000 ^ k x 010203).
//   One line per 256-word block: "EP Y AAAA 256:" its words, "EP Y AAAA = BBBB" a block equal to an earlier one,
//   "EP Y AAAA 256: ROM FNV-1a h" for Y:800-FFF (the ROM, as a 32-bit FNV-1a over each word's 4 bytes, low byte
//   first), "EP Y AAAA: no end (X:1D e)" a copy that did not end. Then "EP Y:A reads|no end v": single reads above
//   1FFF (which address bits Y ignores).
// snd_A13: the sample counter. A register line "running"; "A13 xgs X in tsc T" (decimal) = XGSCNT's advance over
//   ~400 ms against the TSC; "A13 xgs every 5 us:" 64 counts (decimal) since the first read, 5 us apart.
// snd_rings: the GP's DMA in circular buffers. "ring WHAT in|out fmt F base B d6 S d4 D -> D'[ no end]:" = one node
//   of 8 or 16 items, format F, buffer at B in scratch memory (a page's 100h plus a residue), size - 1 S, start
//   offset D; D' is the node's offset word afterwards. out: the DSP words (C0+k)(80+k)(40+k) for k = 0.. go into a
//   page filled with E0 + (i & 31); every changed byte run as " +offset=bytes" (offset from the page's 100h). in:
//   the page holds bytes i ^ (i >> 8); the words received as a word list labeled "". WHAT: d4 unaligned start
//   offsets (formats 2, 6, 1), small buffer sizes 0-12h (formats 1, 2, 6), base unaligned bases (formats 6, 1).
// snd_G10: DO loops whose last instructions are ones the DSP56300 manual restricts (31 cases, each booted alone):
//   "G10 CASE: ended|NO END" then "  X:80 32:" X:80-9F: 80 passes (r3), 81 r4 (a side target's, a subroutine's or
//   the repeated move's count), 83 SSH (its case), 85 AF7E50 past the loop with 86 LC 87 SP 8C SR 8D LA there; 8E 1
//   = a runaway (more than 12 passes); 8F 5E5E5E or 11EE60 = a stack error or illegal instruction; 90 5D5D5D at the
//   side target, with 91 LC 92 SP 93 SR 94 LA 95 r3 there; 9F D0D0D0 the end. Before the loop LC AB12, LA C0, SR
//   C00300. A screen line counts the cases that ended.
// snd_regs: the APU's register space, reads only (left out under PROBE_EMULATOR). "A13 AAAAA: a=v ..." = every
//   non-zero word of 1000-15FF, 2000-21FF, 3000-30FF, 4000-40FF, 20000-2001F (16 a line); then a register line
//   "front end halted" (FECTL bit 7 set for 3 ms) and "A13 regs after: frames ...".
// snd_G9: what each core reads at Y and X:FFFF80-FFFFFF, one word at a time: "G9 GP|EP Y|X:FFFF80 128:" word lists
//   (BAD0nn = read nn did not end; BAD000 = not tried after 5 such), "G9 CORE: n reads did not end" (decimal). Then
//   (not under PROBE_EMULATOR) the EP's P:1000-1FFF and X:C00-17FF in 256-word blocks as in snd_G7 ("EP P ...",
//   "EP X ..."), and "G9 after: frames ...".
// snd_A13_modes: the sample counter's modes (SECTL bits 4:3) 0 and 1: windows "A13 SECTL mode 0|1" (30 ms each,
//   mode 1, the normal one, put back after each), "A13 mode 1 again", and "A13 after: frames ...".
// snd_G11: WAIT, RESET and STOP on the GP. "G11 CASE: X:12 s frames f woken w P:40 p X:1D e RST r" = s 1 the core
//   stopped at the instruction, 2 it went past; f frames counted in 20 ms (X:11); w X:13 (the WAIT-in-the-frame-
//   loop case: passes after its WAIT); p P:40; r the GP's reset register. Each is followed by a 20 ms window line
//   "  : ...". Last "G11 after: frames ...".
// snd_voice_off: how a playing voice stops. A steady DC voice (full, 400000h in the mix) into bin 9, then VOICE_OFF
//   (128h) or VOICE_PAUSE (140h, bit 18) sent once a frame has played `into` samples; bin 9's 32 words are read in
//   each frame after `into` samples of it have played. "NAME frame G[ (method sent in this one)]: w0 .. w31" (24-bit
//   words), frame 0 the one before the method, frame 1 the one it is sent in. O1 full volume and O2 at attenuation
//   280h, sent 8 samples in, frames 0-8; O3 full, sent 24 samples in. P1 paused 8 samples in for frames 1-5, then
//   resumed (pause bit clear) at once in frame 6 ("P1 resumed in frame 6"), frames 6-11 after it. Whether the words
//   drop to 0 at once, fade across a frame, or the voice finishes the frame it is in shows in the frames after 1.
// Most sections end with a "| sound ..." screen line summing up their result.

// ---------------------------------------------------------------- time
static uint64_t sd_tsc(void) { return __builtin_ia32_rdtsc(); }
static void sd_us(uint32_t us)
{
    const uint64_t start = sd_tsc();
    while (sd_tsc() - start < (uint64_t)us * 733u) {}
}

// ---------------------------------------------------------------- the front end
// fe() (harness/apu.h) waits 2 s for a front end that takes nothing: once one has timed out during these sections,
// sd_fe sends nothing more.
static int sd_fe0, sd_stuck_tries;
static int sd_stuck(void) { return fe_timeouts > sd_fe0; }
static void sd_fe(uint32_t method, uint32_t value) { if (!sd_stuck()) fe(method, value); }

// ---------------------------------------------------------------- data
// 24-bit words: "v" a word, "v*n" n words v, "v+d*n" n words from v, each d more than the one before.
static void sd_dump(const char *label, const uint32_t *w, unsigned n)
{
    data("%s %u:", label, n);
    unsigned at = 0, column = 0;
    while (at < n) {
        const uint32_t v = w[at] & 0xffffff;
        unsigned length = 1;
        uint32_t d = 0;
        if (at + 1 < n) {
            d = (w[at + 1] - w[at]) & 0xffffff;
            while (at + length < n && ((w[at + length] - w[at + length - 1]) & 0xffffff) == d) length++;
        }
        if (d == 0 && length >= 2) data(" %X*%u", (unsigned)v, length);
        else if (length >= 4) data(" %X+%X*%u", (unsigned)v, (unsigned)d, length);
        else { data(" %X", (unsigned)v); length = 1; }
        at += length;
        if (++column % 24 == 0 && at < n) data("\r\n ");
    }
    data("\r\n");
}
// The registers a test may move.
static void sd_regs(const char *label)
{
    data("%s FECTL %08X SECTL %08X ISTS %08X IEN %08X XGS %08X GP %X EP %X FEfree %X lists", label, (unsigned)rd(0x1100),
         (unsigned)rd(0x2000), (unsigned)rd(0x1000), (unsigned)rd(0x1004), (unsigned)rd(0x200c), (unsigned)rd(0x3fffc),
         (unsigned)rd(0x5fffc), (unsigned)rd(0x20010));
    for (uint32_t list = 0x2054; list <= 0x2074; list += 4) data(" %X", (unsigned)rd(list));
    data(" DEC %X/%X\r\n", (unsigned)rd(0x1300), (unsigned)rd(0x1304));
}

// ---------------------------------------------------------------- DSP programs
// Register numbers as the parallel moves name them.
enum { SD_X0 = 4, SD_X1, SD_Y0, SD_Y1, SD_A0, SD_B0, SD_A2, SD_B2, SD_A1, SD_B1, SD_A, SD_B, SD_R0 = 16, SD_N0 = 24 };
enum { SD_CC, SD_GE, SD_NE, SD_PL, SD_NN, SD_EC, SD_LC, SD_GT, SD_CS, SD_LT, SD_EQ, SD_MI, SD_NR, SD_ES, SD_LS, SD_LE };
#define SD_PAGES 0x90
#define SD_MAX_SGE 0x608
#define SD_ENTRIES 0x1100
static volatile uint32_t *sd_scratch, *sd_sink, *sd_ep_scratch; // the GP's scratch pages, the page behind every other entry
static volatile uint8_t *sd_fifo_gp, *sd_fifo_ep;
static uint32_t sd_fifo_table_p, sd_table_p, sd_fifo_p, sd_ep_fifo_table_p, sd_ep_table_p, sd_ep_fifo_p;
static volatile uint32_t *sd_to; // the program being built
static unsigned sd_n;
static int sd_core; // 0 the GP, 1 the EP: whose program it is
static uint32_t sd_mark, sd_serial;
static int sd_quiet; // the programs that need no frame leave FFFFC4 alone (set if the first T row does not end with it)

static void sd_w(uint32_t w) { sd_to[sd_n++] = w & 0xffffff; }
static void sd_w2(uint32_t a, uint32_t b) { sd_w(a); sd_w(b); }
static uint32_t sd_rb(int reg) { return 0x400000u | (uint32_t)(reg & 0x18) << 17 | (uint32_t)(reg & 7) << 16; }
static void sd_imm(int reg, uint32_t v) { sd_w2(sd_rb(reg) | 0xf400, v); }      // move #v,reg
static void sd_ldx(int reg, uint32_t a) { sd_w2(sd_rb(reg) | 0xf000, a); }      // move x:a,reg
static void sd_stx(int reg, uint32_t a) { sd_w2(sd_rb(reg) | 0x7000, a); }      // move reg,x:a
static uint32_t sd_ea(int mode, int rn) { return (uint32_t)mode << 11 | (uint32_t)rn << 8; } // mode 1 (Rn)+Nn, 3 (Rn)+, 4 (Rn)
static void sd_ldxm(int reg, int mode, int rn) { sd_w(sd_rb(reg) | 0xc000 | sd_ea(mode, rn)); }
static void sd_stxm(int reg, int mode, int rn) { sd_w(sd_rb(reg) | 0x4000 | sd_ea(mode, rn)); }
static void sd_ldym(int reg, int mode, int rn) { sd_w(sd_rb(reg) | 0x08c000 | sd_ea(mode, rn)); }
static void sd_stym(int reg, int mode, int rn) { sd_w(sd_rb(reg) | 0x084000 | sd_ea(mode, rn)); }
static void sd_mv(int to, int from) { sd_w(0x200000u | (uint32_t)from << 13 | (uint32_t)to << 8); }
static void sd_bump(int rn) { sd_w(0x205800u | (uint32_t)rn << 8); }            // move (Rn)+
static void sd_addi(uint32_t v) { sd_w2(0x0140c0, v); }                         // add #v,a
static void sd_subi(uint32_t v) { sd_w2(0x0140c4, v); }
static void sd_cmpi(uint32_t v) { sd_w2(0x0140c5, v); }
static void sd_clr_a(void) { sd_w(0x200013); }
static void sd_setx(uint32_t a, uint32_t v) { sd_imm(SD_X0, v); sd_stx(SD_X0, a); } // x0
static void sd_incx(uint32_t a) { sd_ldx(SD_A, a); sd_addi(1); sd_stx(SD_A, a); }   // a
static unsigned sd_j(int cc, unsigned target) { sd_w(0x0e0000u | (uint32_t)cc << 12 | (target & 0xfff)); return sd_n - 1; }
static unsigned sd_jmp(unsigned target) { sd_w(0x0c0000u | (target & 0xfff)); return sd_n - 1; }
static void sd_here(unsigned at) { sd_to[at] = (sd_to[at] & 0xfff000) | sd_n; } // a one-word jump goes here
static void sd_movep(uint32_t v, uint32_t io) { sd_w2(0x08f480 | (io & 0x3f), v); } // movep #v,x:$ffffc0+io
enum { SD_C4 = 4, SD_C5 = 5, SD_D4 = 0x14, SD_D5, SD_D6, SD_D7 };               // X:FFFFC0 + these
static void sd_jclr(int bit, uint32_t io, unsigned target) { sd_w2(0x0a8080 | io << 8 | (uint32_t)bit, target); }
static unsigned sd_jset(int bit, uint32_t io) { sd_w2(0x0a80a0 | io << 8 | (uint32_t)bit, 0); return sd_n - 1; } // its target: patched whole
static void sd_do_x(uint32_t a) { sd_w2(0x060000 | a << 8, 0); }                // do x:a,LA: a < 40h; LA patched by sd_loop
static unsigned sd_do_at;
static void sd_do(uint32_t a) { sd_do_x(a); sd_do_at = sd_n - 1; }
static void sd_loop(void) { sd_to[sd_do_at] = sd_n - 1; }                       // the last word emitted is LA
static void sd_done(void) { sd_w2(0x08f484, 1); }                               // movep #1,x:$ffffc4
static void sd_frame(void)                                                     // wait for a frame start and clear it
{
    const unsigned here = sd_n;
    sd_jclr(1, SD_C5, here);
    sd_movep(2, SD_C5);
}

static void sd_xw(int ep, uint32_t a, uint32_t v) { wr(dsp_base(ep) + a * 4, v & 0xffffff); }
static uint32_t sd_yr(int ep, uint32_t a) { return rd(dsp_base(ep) + 0x6000 + a * 4) & 0xffffff; }

// The tables and pages of both DSPs, as dsp_tables (harness/apu.h) lays them out; the cores in reset.
static int sd_tables_done;
static int sd_alloc(void)
{
    if (sd_tables_done) return sd_tables_done > 0;
    sd_tables_done = -1;
    uint32_t scratch_p, sink_p, ep_scratch_p;
    uint32_t *fifo_table = alloc_phys(0x1000, &sd_fifo_table_p), *table = alloc_phys(SD_ENTRIES * 8, &sd_table_p);
    uint32_t *ep_fifo_table = alloc_phys(0x1000, &sd_ep_fifo_table_p), *ep_table = alloc_phys(0x1000, &sd_ep_table_p);
    sd_fifo_gp = alloc_aligned(0x2000, 0x1000, &sd_fifo_p);
    sd_fifo_ep = alloc_aligned(0x2000, 0x1000, &sd_ep_fifo_p);
    sd_scratch = alloc_phys(SD_PAGES * 0x1000, &scratch_p);
    sd_sink = alloc_aligned(0x1000, 0x1000, &sink_p);
    sd_ep_scratch = alloc_phys(8 * 0x1000, &ep_scratch_p);
    if (!fifo_table || !table || !ep_fifo_table || !ep_table || !sd_fifo_gp || !sd_fifo_ep || !sd_scratch || !sd_sink ||
        !sd_ep_scratch) return 0;
    for (uint32_t page = 0; page < 2; page++) {
        fifo_table[page * 2] = sd_fifo_p + page * 0x1000;
        ep_fifo_table[page * 2] = sd_ep_fifo_p + page * 0x1000;
    }
    for (uint32_t entry = 0; entry < SD_ENTRIES; entry++)
        table[entry * 2] = entry < SD_PAGES ? scratch_p + entry * 0x1000 : sink_p;
    for (uint32_t entry = 0; entry < 9; entry++) ep_table[entry * 2] = ep_scratch_p + (entry < 8 ? entry : 7) * 0x1000;
    sd_tables_done = 1;
    return 1;
}
static void sd_set_tables(void) // with the GP in reset; the EP's only before it is first released
{
    dsp_reset(0, 0);
    wr(0x2044, sd_fifo_table_p);
    wr(0x3ff00, 0);
    wr(0x3ff04, 0);
    wr(0x20d8, 1);
    wr(0x1148, 1);
    wr(0x3024, 0);
    wr(0x3028, 0x2000);
    for (uint32_t page = 0; page < 2; page++) { sd_fe(0x1800, page); sd_fe(0x1808, sd_fifo_p + page * 0x1000); }
    sd_fe(0x1000, 0);
    sd_fe(0x1004, 0x2000);
    fe_settle();
    wr(0x2040, sd_table_p);
    wr(0x20d4, SD_MAX_SGE);
}
static void sd_set_ep_tables(void)
{
    dsp_reset(1, 0);
    wr(0x204c, sd_ep_fifo_table_p);
    wr(0x5ff00, 0);
    wr(0x5ff04, 0);
    wr(0x20e0, 1);
    wr(0x4024, 0);
    wr(0x4028, 0x2000);
    wr(0x2048, sd_ep_table_p);
    wr(0x20dc, 8);
}
// A program for a core (0 the GP, 1 the EP): vectors, then from P:40 its mark in X:10 and, unless
// `quiet`, the frame done once.
static void sd_begin(int ep, int quiet)
{
    sd_core = ep;
    sd_to = ep ? sd_ep_scratch : sd_scratch;
    for (sd_n = 0; sd_n < 0x40;) sd_w(0);
    sd_to[0x00] = 0x0c0040; // reset: jmp $40
    sd_to[0x02] = 0x0d0030; // stack error: jsr $30
    sd_to[0x04] = 0x0d0038; // illegal instruction: jsr $38
    const uint32_t handlers[2][5] = {{0x44f400, 0x5e5e5e, 0x447000, 0x00001d, 0x0c0034},
                                     {0x44f400, 0x11ee60, 0x447000, 0x00001d, 0x0c003c}};
    for (unsigned k = 0; k < 5; k++) { sd_to[0x30 + k] = handlers[0][k]; sd_to[0x38 + k] = handlers[1][k]; }
    sd_n = 0x40;
    sd_mark = 0xC16000 | (++sd_serial & 0xfff);
    sd_setx(0x10, sd_mark);
    if (!quiet) sd_done();
}
// Boots the program built and waits for its mark. The words past it are jumps to `stray` (a
// runaway's end), or NOPs.
static int sd_run(unsigned stray)
{
    for (unsigned k = sd_n; k < 0x800; k++) sd_to[k] = stray ? 0x0c0000u | stray : 0;
    dsp_reset(sd_core, 0);
    dsp_reset(sd_core, 1); // held with its memory open: the mailbox words and counts cleared
    for (uint32_t a = 0x10; a < 0x30; a++) sd_xw(sd_core, a, 0);
    sd_xw(sd_core, 0x5f, 0);
    dsp_release(sd_core);
    for (int t = 0; t < 400; t++) {
        if (dsp_x(sd_core, 0x10) == sd_mark) return 1;
        sd_us(100);
    }
    data("%s program %X did not start: X:10 %X RST %X X:1D %X\r\n", dsp_name(sd_core), (unsigned)sd_mark,
         (unsigned)dsp_x(sd_core, 0x10), (unsigned)rd(dsp_base(sd_core) + 0xfffc), (unsigned)dsp_x(sd_core, 0x1d));
    return 0;
}
static void sd_token(int ep) { sd_xw(ep, 0x1f, 0x5a5a5a); }
static void sd_gate(void) // the program waits for the probe's token and takes it
{
    const unsigned gate = sd_n;
    sd_ldx(SD_A, 0x1f);
    sd_cmpi(0x5a5a5a);
    sd_j(SD_NE, gate);
    sd_clr_a();
    sd_stx(SD_A, 0x1f);
}
// Waits for X:a = v, looking every `step` us; the time it took in TSC ticks, 0 if it did not come.
static uint64_t sd_wait_x(int ep, uint32_t a, uint32_t v, uint32_t step, uint32_t ms)
{
    const uint64_t start = sd_tsc(), limit = (uint64_t)ms * 733333u;
    for (;;) {
        const uint64_t now = sd_tsc() - start;
        if (dsp_x(ep, a) == v) return now | 1;
        if (now > limit) return 0;
        sd_us(step);
    }
}

// ---- the recorder: copies mix words into Y memory, frame by frame
// X:20 the first word, X:21 how many, X:27 the step between them, X:22 how many records, X:23 a
// record every so many frames. The token arms it at the next frame start, whose number goes to
// X:1B; X:5F = D0D0D0 after the last record. X:11 counts frames.
static void sd_rec_program(void)
{
    sd_begin(0, 0);
    sd_setx(0x24, 0);
    sd_setx(0x11, 0);
    sd_setx(0x1f, 0);
    const unsigned top = sd_n;
    sd_frame();
    sd_incx(0x11);
    sd_ldx(SD_A, 0x1f);
    sd_cmpi(0x5a5a5a);
    const unsigned no_token = sd_j(SD_NE, 0);
    sd_clr_a();
    sd_stx(SD_A, 0x1f);
    sd_imm(SD_R0 + 6, 0);
    sd_ldx(SD_A, 0x22);
    sd_stx(SD_A, 0x25);
    sd_setx(0x26, 1);
    sd_setx(0x24, 1);
    sd_ldx(SD_A, 0x11);
    sd_stx(SD_A, 0x1b);
    sd_here(no_token);
    sd_ldx(SD_A, 0x24);
    sd_w(0x200003); // tst a
    const unsigned idle = sd_j(SD_EQ, 0);
    sd_ldx(SD_A, 0x26);
    sd_subi(1);
    sd_stx(SD_A, 0x26);
    const unsigned between = sd_j(SD_NE, 0);
    sd_ldx(SD_A, 0x23);
    sd_stx(SD_A, 0x26);
    sd_ldx(SD_R0 + 2, 0x20);
    sd_ldx(SD_N0 + 2, 0x27);
    sd_w(0);
    sd_do(0x21);
    sd_ldxm(SD_X0, 1, 2);       // move x:(r2)+n2,x0
    sd_stym(SD_X0, 3, 6);       // move x0,y:(r6)+
    sd_loop();
    sd_ldx(SD_A, 0x25);
    sd_subi(1);
    sd_stx(SD_A, 0x25);
    const unsigned more = sd_j(SD_NE, 0);
    sd_setx(0x24, 0);
    sd_setx(0x5f, 0xd0d0d0);
    sd_here(idle);
    sd_here(between);
    sd_here(more);
    sd_done();
    sd_jmp(top);
}
static uint32_t sd_buf[2048];
static unsigned sd_rec_count;
static int sd_recording; // the recorder is the program in the GP
static int sd_rec_boot(void)
{
    sd_rec_program();
    sd_recording = sd_run(0);
    return sd_recording;
}
static int sd_frames_in(int ep, uint32_t ms) // frames X:11 counts
{
    const uint32_t before = dsp_x(ep, 0x11);
    timed_sleep(ms);
    return (int)((dsp_x(ep, 0x11) - before) & 0xffffff);
}

// ---------------------------------------------------------------- frames, lists, voices
// The probe's own sample pages, SGE entries 1 on.
#define SD_SMP_PAGES 40
#define SD_STEREO 0x1000u   // 16384 stereo frames: left 2000h, right the frame's number from 1
#define SD_RAMP 0x11000u    // 32768 mono samples, each its own number
#define SD_PATTERN 0x21000u // a page of byte patterns (the format matrix)
#define SD_IMPULSE 0x22000u // 4096 mono samples, 7FFFh every 256
#define SD_STEPS 0x24000u   // 2048 mono samples: 1000h for 100, then 7000h
#define SD_LEVELS 0x25000u  // 64 samples each: 7FFFh, 8000h, 4000h, 1000h, 0010h
static uint8_t *sd_smp;
static uint32_t sd_smp_p;
static void sd_sge(void) // the sample pages into the voices' SGE table
{
    for (uint32_t page = 0; page < SD_SMP_PAGES; page++) { sd_fe(0x804, page + 1); sd_fe(0x808, sd_smp_p + page * 0x1000); }
    fe_settle();
}
static int16_t *sd_s16(uint32_t base) { return (int16_t *)(sd_smp + base - 0x1000); }
static int sd_samples(void)
{
    if (!sd_smp) {
        sd_smp = alloc_aligned(SD_SMP_PAGES * 0x1000, 0x1000, &sd_smp_p);
        if (!sd_smp) return 0;
        for (int n = 0; n < 16384; n++) { sd_s16(SD_STEREO)[2 * n] = 0x2000; sd_s16(SD_STEREO)[2 * n + 1] = (int16_t)(n + 1); }
        for (int n = 0; n < 32768; n++) sd_s16(SD_RAMP)[n] = (int16_t)n;
        for (int n = 0; n < 4096; n++) sd_smp[SD_PATTERN - 0x1000 + n] = (uint8_t)((n * 37 + (n >> 3) * 11 + 5) & 0xff);
        for (int n = 0; n < 4096; n++) sd_s16(SD_IMPULSE)[n] = n % 256 == 0 ? 0x7fff : 0;
        for (int n = 0; n < 2048; n++) sd_s16(SD_STEPS)[n] = n < 100 ? 0x1000 : 0x7000;
        static const int16_t levels[5] = {0x7fff, -0x8000, 0x4000, 0x1000, 0x0010};
        for (int l = 0; l < 5; l++) for (int n = 0; n < 64; n++) sd_s16(SD_LEVELS)[l * 64 + n] = levels[l];
    }
    sd_sge();
    return 1;
}
static volatile uint32_t *sd_rec_of(int handle) { return (volatile uint32_t *)(voices + handle * 128); }
// Every voice record cleared (its handle word FFFF) and the handle counters reset, so handles can be used again.
static int sd_fresh_way; // 0 the front end halted, 1 the whole bring-up (unused here)
static void sd_records_clear(void)
{
    for (int h = 0; h < 256; h++) {
        for (int k = 0; k < 31; k++) sd_rec_of(h)[k] = 0;
        sd_rec_of(h)[0x7c / 4] = 0xffff;
    }
    next_2d = 64;
    next_3d = 0;
}
static void sd_bring_up(void) // apu_bring_up() as sound_tests() uses it, then the recorder
{
    dsp_reset(1, 1);
    apu_bring_up();
    wr(0x1000, 0xffffffffu);
    sd_records_clear();
    sd_set_tables();
    sd_sge();
    sd_rec_boot();
    wr(0x2000, (rd(0x2000) & ~0x10u) | 0x08);
    timed_sleep(5);
}

// Frames reach the GP? Boots the recorder and counts. If none come, the counter off and on, the
// front end halted and freed, then the whole bring-up again. The step that brought them, -1 none.
static int sd_level = -2;
static int sd_frames_ok(void)
{
    if (sd_recording && sd_frames_in(0, 10) >= 8) return 1;
    int step = -1;
    for (int k = 0; k < 4 && step < 0; k++) {
        if (k == 1) { wr(0x2000, rd(0x2000) & ~0x18u); timed_sleep(5); }
        if (k == 2) { wr(0x1100, (rd(0x1100) & ~0xe0u) | 0x80); timed_sleep(5); wr(0x1100, rd(0x1100) & ~0xe0u); }
        if (k == 3) sd_bring_up();
        if (!sd_rec_boot()) continue;
        if (k == 1) wr(0x2000, (rd(0x2000) & ~0x10u) | 0x08);
        timed_sleep(5);
        if (sd_frames_in(0, 10) >= 8) step = k;
    }
    if (step != sd_level) {
        data("frames: %s (step %d)\r\n", step < 0 ? "none" : "coming", step);
        sd_level = step;
    }
    return step >= 0;
}

// ---------------------------------------------------------------- frames
// A program that keeps the frame protocol: waits for a frame start (and clears it if `clear`), counts it in X:11,
// runs X:28 (`delay`) passes of 8 NOPs, then writes FFFFC4 = `done_value` if that is not 0. With `clear`, X:2B
// counts the frames whose successor had already started when the work was done.
static int sd_protocol(int ep, uint32_t delay, uint32_t done_value, int clear)
{
    sd_recording &= ep;
    sd_begin(ep, 0);
    sd_setx(0x11, 0);
    sd_setx(0x2b, 0);
    sd_setx(0x28, delay);
    const unsigned top = sd_n;
    const unsigned here = sd_n;
    sd_jclr(1, SD_C5, here);
    if (clear) sd_movep(2, SD_C5);
    sd_incx(0x11);
    if (delay) {
        sd_do(0x28);
        for (int k = 0; k < 8; k++) sd_w(0);
        sd_loop();
    }
    if (clear) {
        const unsigned at = sd_jset(1, SD_C5);
        const unsigned over = sd_jmp(0);
        sd_to[at] = sd_n;
        sd_incx(0x2b);
        sd_here(over);
    }
    if (done_value) sd_movep(done_value, SD_C4);
    sd_jmp(top);
    return sd_run(0);
}
// One window: what moves in `ms`. `voice` a playing voice (its cursor), or -1.
static void sd_window(const char *label, uint32_t ms, int voice)
{
    wr(0x1000, 0xffffffffu);
    const uint32_t g0 = dsp_x(0, 0x11), o0 = dsp_x(0, 0x2b), e0 = dsp_x(1, 0x11), x0 = rd(0x200c), f0 = rd(0x302c);
    const uint32_t c0 = voice >= 0 ? sd_rec_of(voice)[0x58 / 4] & 0xffffff : 0;
    const uint64_t t0 = sd_tsc();
    timed_sleep(ms);
    const uint32_t g1 = dsp_x(0, 0x11), o1 = dsp_x(0, 0x2b), e1 = dsp_x(1, 0x11), x1 = rd(0x200c), f1 = rd(0x302c);
    const uint32_t c1 = voice >= 0 ? sd_rec_of(voice)[0x58 / 4] & 0xffffff : 0;
    const uint64_t t1 = sd_tsc();
    data("%s: us %u xgs %u gp %u over %u ep %u voice %d fifo %X>%X ists %X fectl %X secTl %X\r\n", label,
         (unsigned)((t1 - t0) / 733), (unsigned)(x1 - x0), (unsigned)((g1 - g0) & 0xffffff), (unsigned)((o1 - o0) & 0xffffff),
         (unsigned)((e1 - e0) & 0xffffff), (int)((c1 - c0) & 0x7fff), (unsigned)f0, (unsigned)f1, (unsigned)rd(0x1000),
         (unsigned)rd(0x1100), (unsigned)rd(0x2000));
}
static void sd_frames(void)
{
    if (!section_begin("snd_frames")) return;
    sd_regs("at the start");
    sd_window("the program in the GP", 100, -1);
    data("GP X:10 %X X:11 %X X:0-3 %X %X %X %X\r\n", (unsigned)dsp_x(0, 0x10), (unsigned)dsp_x(0, 0x11), (unsigned)dsp_x(0, 0),
         (unsigned)dsp_x(0, 1), (unsigned)dsp_x(0, 2), (unsigned)dsp_x(0, 3));
    const uint32_t own = dsp_x(0, 0x10) == MARK_OWN ? dsp_x(0, 0x11) : 0;
    sd_set_tables();
    sd_window("the GP in reset", 20, -1);
    const int started = sd_protocol(0, 0, 1, 1);
    sd_window("protocol", 100, -1);
    const int frames = started ? sd_frames_in(0, 100) : 0;
    const int coming = sd_frames_ok();
    sd_regs("at the end");
    out("sound: own program counted %u; frames/100ms %d (150), step %d", (unsigned)own, frames, coming ? sd_level : -1);
    section_end("snd_frames");
}

// ---------------------------------------------------------------- T: the cores' speed
// A hardware loop of known instructions, X:21 passes, timed from outside by the TSC (733.33 MHz): the
// token, the loop, D0D0D0 in X:5F. Nothing waits for a frame. Every body ends in one NOP.
enum { SDT_NOP15, SDT_NOP31, SDT_XY, SDT_MAC, SDT_MAC_XY, SDT_IMM, SDT_X, SDT_MIX, SDT_ALIAS, SDT_Y, SDT_XW, SDT_MIXW, SDT_P,
       SDT_DO, SDT_REP, SDT_JMP, SDT_JCC, SDT_BIT, SDT_IO, SDT_CALL, SDT_AGU, SDT_ALU, SDT_DIV, SDT_POLL, SDT_LONG, SDT_IMMALU,
       SDT_COUNT };
static const char *const sd_t_names[SDT_COUNT] = {
    "nop15", "nop31", "xy16", "mac16", "macxy16", "move#long16", "xram16", "mix16", "c00-16", "yram16", "xwrite16", "mixwrite16",
    "pmove16", "do8x2nop", "rep16nop", "jmp16", "jcc-not16", "jclr-io-16", "movep-io16", "jsr-rts8", "agu8", "acc-store8",
    "div16", "poll8", "long16", "add#16"};
// Emits a body; the instructions a pass runs.
static unsigned sd_t_body(int row)
{
    unsigned n = 0;
    switch (row) {
    case SDT_NOP15: for (n = 0; n < 15; n++) sd_w(0); break;
    case SDT_NOP31: for (n = 0; n < 31; n++) sd_w(0); break;
    case SDT_XY: for (n = 0; n < 16; n++) sd_w(0xf0b900); break;     // move x:(r1)+,x0 y:(r5)+,y0
    case SDT_MAC: for (n = 0; n < 16; n++) sd_w(0x2000d2); break;    // mac x0,y0,a
    case SDT_MAC_XY: for (n = 0; n < 16; n++) sd_w(0xf0b9d2); break;
    case SDT_IMM: for (n = 0; n < 16; n++) sd_imm(SD_X0, 0x123456); break;
    case SDT_X: for (n = 0; n < 16; n++) sd_ldxm(SD_X0, 3, 1); break;
    case SDT_MIX: for (n = 0; n < 16; n++) sd_ldxm(SD_X0, 3, 2); break;
    case SDT_ALIAS: for (n = 0; n < 16; n++) sd_ldxm(SD_X0, 3, 3); break;
    case SDT_Y: for (n = 0; n < 16; n++) sd_ldym(SD_Y0, 3, 5); break;
    case SDT_XW: for (n = 0; n < 16; n++) sd_stxm(SD_X0, 3, 1); break;
    case SDT_MIXW: for (n = 0; n < 16; n++) sd_stxm(SD_X0, 3, 2); break;
    case SDT_P: for (n = 0; n < 16; n++) sd_w(0x07dc84); break;      // move p:(r4)+,x0
    case SDT_DO: { // do #8 of two NOPs
        sd_w2(0x060880, 0);
        const unsigned at = sd_n - 1;
        sd_w(0); sd_w(0);
        sd_to[at] = sd_n - 1;
        n = 17;
        break;
    }
    case SDT_REP: sd_w(0x0610a0); sd_w(0); n = 17; break;
    case SDT_JMP: for (n = 0; n < 16; n++) sd_jmp(sd_n + 1); break;
    case SDT_JCC: for (n = 0; n < 16; n++) sd_j(SD_CS, sd_n + 1); break; // carry clear: never taken
    case SDT_BIT: for (n = 0; n < 16; n++) sd_jclr(7, SD_C5, sd_n + 2); break; // taken, to the next instruction
    case SDT_IO: for (n = 0; n < 16; n++) sd_w(0x084405); break;     // movep x:$ffffc5,x0
    case SDT_CALL: for (n = 0; n < 16; n += 2) sd_w(0x0d0000 | 0x3e); break; // jsr $3e: an rts there
    case SDT_AGU: for (n = 0; n < 16; n += 2) { sd_mv(SD_R0, SD_X0); sd_ldxm(SD_X1, 4, 0); } break; // move x0,r0 / move x:(r0),x1
    case SDT_ALU: for (n = 0; n < 16; n += 2) { sd_w(0x2000d2); sd_mv(SD_X1, SD_A1); } break;       // mac / move a1,x1
    case SDT_DIV: for (n = 0; n < 16; n++) sd_w(0x018040); break;    // div x0,a
    case SDT_POLL: for (n = 0; n < 16; n += 2) { sd_w(0x000009); sd_jclr(7, SD_C5, sd_n + 2); } break; // inc b / jclr #7
    case SDT_LONG: for (n = 0; n < 16; n++) sd_w(0x42d900); break;   // move l:(r1)+,x
    case SDT_IMMALU: for (n = 0; n < 16; n++) sd_w2(0x0140c8, 1); break; // add #1,b
    }
    sd_w(0);
    return n + 1;
}
static void sd_t_program(int ep, int row, unsigned *instructions)
{
    sd_begin(ep, sd_quiet);
    sd_to[0x3e] = 0x00000c; // rts
    sd_imm(SD_R0 + 1, 0x300);
    sd_imm(SD_R0 + 5, ep ? 0x80 : 0x300);
    sd_imm(SD_R0 + 2, 0x1400);
    sd_imm(SD_R0 + 3, 0xc00);
    sd_imm(SD_R0 + 4, 0x40);
    sd_w2(0x05f421, 15); sd_w2(0x05f425, 15); sd_w2(0x05f422, 15); sd_w2(0x05f423, 15); sd_w2(0x05f424, 15); // modulo 16
    const unsigned gate = sd_n;
    sd_gate();
    sd_imm(SD_X0, 0x000300);
    sd_imm(SD_Y0, 0x000100);
    sd_w(0x20001b); // clr b
    sd_clr_a();
    sd_do(0x21);
    *instructions = sd_t_body(row);
    sd_loop();
    sd_setx(0x5f, 0xd0d0d0);
    sd_jmp(gate);
}
// Boots a row and times it; TSC ticks, 0 if it did not run or end.
static uint32_t sd_t_run(int ep, int row, const char *label, uint32_t passes)
{
    unsigned instructions;
    sd_t_program(ep, row, &instructions);
    if (ep == 0) sd_recording = 0;
    if (!sd_run(0)) { data("T %s: no start\r\n", label); return 0; }
    sd_xw(ep, 0x21, passes);
    sd_xw(ep, 0x5f, 0);
    const uint32_t xgs = rd(0x200c);
    sd_token(ep);
    const uint64_t ticks = sd_wait_x(ep, 0x5f, 0xd0d0d0, 10, 600);
    data("T %s %s: instr %u passes %u tsc %u xgs %u X:1D %X\r\n", dsp_name(ep), label, instructions, (unsigned)passes,
         (unsigned)ticks, (unsigned)(rd(0x200c) - xgs), (unsigned)dsp_x(ep, 0x1d));
    return (uint32_t)ticks;
}
static void sd_time(void)
{
    if (!section_begin("snd_T")) return;
    sd_recording = 0;
    uint32_t nop = 0, nop31 = 0;
    int ran = 0;
    for (int row = 0; row < SDT_COUNT; row++) {
        uint32_t ticks = sd_t_run(0, row, sd_t_names[row], 100000);
        if (!ticks && row == 0 && !sd_quiet) {
            sd_quiet = 1;
            data("T: again without FFFFC4\r\n");
            ticks = sd_t_run(0, row, sd_t_names[row], 100000);
        }
        if (row == SDT_NOP15) nop = ticks;
        if (row == SDT_NOP31) nop31 = ticks;
        ran += ticks != 0;
    }
    sd_t_run(0, SDT_NOP31, "nop31 x4", 400000); // the same for longer
    out("sound T: %d/%d rows; nop16 %u nop32 %u TSC/100000", ran, SDT_COUNT, (unsigned)nop, (unsigned)nop31);
    section_end("snd_T");
}

// ---------------------------------------------------------------- G1: does FFFFC4 = 1 stall the core
// Between two frame starts the program counts its loop in r7 (and shows it in X:12). At a frame start it
// clears the flag, keeps the count in Y (64 frames) and goes on counting from 0; `when`: FFFFC4 = 1
// right there (0), after X:28 passes (1), or not at all (2). Y:40 on: the count when the write was done.
static void sd_g1_program(int when)
{
    sd_recording = 0;
    sd_begin(0, 0);
    sd_setx(0x11, 0);
    sd_setx(0x12, 0);
    sd_imm(SD_R0 + 6, 0);
    sd_imm(SD_R0 + 5, 0x40);
    sd_gate();
    sd_movep(2, SD_C5);
    sd_frame();
    if (when < 2) sd_done();
    sd_imm(SD_R0 + 7, 0);
    sd_imm(SD_R0 + 4, 0);
    const unsigned top = sd_n;
    const unsigned frame_at = sd_jset(1, SD_C5);
    sd_bump(7);
    sd_stx(SD_R0 + 7, 0x12);
    if (when == 1) { // the write when the pass count reaches X:28
        sd_mv(SD_A, SD_R0 + 7);
        sd_ldx(SD_X0, 0x28);
        sd_w(0x200045); // cmp x0,a
        const unsigned not_yet = sd_j(SD_NE, 0);
        sd_done();
        sd_stym(SD_R0 + 7, 3, 5);
        sd_here(not_yet);
    }
    sd_jmp(top);
    sd_to[frame_at] = sd_n;
    sd_movep(2, SD_C5);
    sd_stym(SD_R0 + 7, 3, 6);
    sd_imm(SD_R0 + 7, 0);
    if (when == 0) { sd_done(); sd_stym(SD_R0 + 7, 3, 5); }
    sd_incx(0x11);
    sd_cmpi(64);
    sd_j(SD_LT, top);
    sd_setx(0x5f, 0xd0d0d0);
    // then the protocol, so frames go on
    const unsigned rest = sd_n;
    sd_frame();
    sd_done();
    sd_jmp(rest);
}
static void sd_g1(void)
{
    if (!section_begin("snd_G1")) return;
    uint32_t counts[64];
    static const struct { int when; uint32_t after; const char *label; } cases[] = {
        {0, 0, "C4 at the frame start"}, {1, 100, "C4 after 100 passes"}, {1, 2000, "C4 after 2000 passes"}};
    for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        sd_g1_program(cases[c].when);
        if (!sd_run(0)) continue;
        sd_xw(0, 0x28, cases[c].after);
        sd_xw(0, 0x5f, 0);
        sd_token(0);
        // the loop's counter as the CPU sees it while the frames pass
        uint32_t seen[96];
        uint64_t t0;
        timed_sleep(3);
        t0 = sd_tsc();
        for (unsigned k = 0; k < 48; k++) { seen[k * 2 + 1] = dsp_x(0, 0x12); seen[k * 2] = (uint32_t)((sd_tsc() - t0) / 733); sd_us(25); }
        const int ended = sd_wait_x(0, 0x5f, 0xd0d0d0, 100, 200) != 0;
        data("G1 %s: %s, frames %u X:1D %X\r\n", cases[c].label, ended ? "ended" : "no end", (unsigned)dsp_x(0, 0x11),
             (unsigned)dsp_x(0, 0x1d));
        for (unsigned k = 0; k < 64; k++) counts[k] = sd_yr(0, k);
        sd_dump(" passes a frame", counts, 64);
        if (cases[c].when) {
            for (unsigned k = 0; k < 64; k++) counts[k] = sd_yr(0, 0x40 + k);
            sd_dump(" passes at C4", counts, 64);
        }
        data(" us:X12");
        for (unsigned k = 0; k < 48; k++) data(" %u:%X", (unsigned)seen[k * 2], (unsigned)seen[k * 2 + 1]);
        data("\r\n");
        if (c == 0) out("sound G1: passes a frame after FFFFC4 = 1: %u %u %u %u", (unsigned)sd_yr(0, 4), (unsigned)sd_yr(0, 5),
                        (unsigned)sd_yr(0, 6), (unsigned)sd_yr(0, 7));
    }
    section_end("snd_G1");
}



// ---------------------------------------------------------------- G3, G2: DMA
// The GP runs the chain at X:1C when the token comes: stop, freeze, next node, unfreeze, start as the
// kernel's program does, then counts passes (inc b / jclr #7,x:$ffffc5) until the end of the chain, to
// X:1A. X:1E counts chains; X:5F = D0D0D0 at the end. `loops`: instead of only polling, the core runs
// rounds of X:2C hardware-loop passes of 8 of one instruction until the end (the count in X:1A).
#define SD_NODE 0x100
#define SD_DATA 0x400
static void sd_dma_program(int loops)
{
    sd_recording = 0;
    sd_begin(0, sd_quiet);
    sd_movep(0, SD_D7);
    sd_movep(0xfff, SD_C5);
    sd_imm(SD_R0 + 2, 0x1400);
    sd_imm(SD_R0 + 1, 0x300);
    sd_imm(SD_R0 + 5, 0x300);
    sd_w2(0x05f421, 15); sd_w2(0x05f425, 15); sd_w2(0x05f422, 15);
    const unsigned gate = sd_n;
    sd_gate();
    sd_ldx(SD_A, 0x1c);
    sd_w2(0x08f496, 2); sd_w2(0x0cd624, 0); // stop; RUN clear
    sd_w2(0x08f496, 3); sd_w2(0x0cd603, 0); // freeze
    sd_w(0x08ce15); sd_w(0x08ce14);         // start, next: the node
    sd_w2(0x08f496, 4); sd_w2(0x0cd623, 0); // unfreeze
    sd_w(0x20001b);                         // clr b
    sd_w2(0x08f496, 1);                     // start
    const unsigned poll = sd_n;
    sd_w(0x000009);                         // inc b
    if (loops) {
        sd_do(0x2c);
        for (int k = 0; k < 8; k++) {
            switch (loops) {
            case 1: sd_w(0); break;
            case 2: sd_ldxm(SD_X0, 3, 1); break;
            case 3: sd_ldym(SD_Y0, 3, 5); break;
            case 4: sd_ldxm(SD_X0, 3, 2); break;
            default: sd_w(0x2000d2); break;
            }
        }
        sd_w(0);
        sd_loop();
    }
    sd_jclr(7, SD_C5, poll);
    sd_stx(SD_B0, 0x1a);                    // INC counts in the accumulator's low word
    sd_movep(0x80, SD_C5);
    sd_incx(0x1e);
    sd_setx(0x5f, 0xd0d0d0);
    sd_jmp(gate);
}
static void sd_node(uint32_t at, uint32_t next, uint32_t control, uint32_t count, uint32_t dsp, uint32_t offset, uint32_t base, uint32_t size_m1)
{
    const uint32_t d[7] = {next, control, count, dsp, offset & 0xffffff, base, size_m1};
    for (unsigned k = 0; k < 7; k++) sd_xw(0, at + k, d[k]);
}
// Runs the chain at `at`; the poll count, TSC ticks of the whole in *ticks (0: no end).
static uint32_t sd_chain(uint32_t at, uint32_t ms, uint32_t *ticks)
{
    sd_xw(0, 0x1c, at);
    sd_xw(0, 0x1a, 0);
    sd_xw(0, 0x5f, 0);
    sd_token(0);
    *ticks = (uint32_t)sd_wait_x(0, 0x5f, 0xd0d0d0, 2, ms);
    return dsp_x(0, 0x1a);
}
static void sd_g3(void)
{
    if (!section_begin("snd_G3")) return;
    sd_dma_program(0);
    int running = sd_run(0);
    uint32_t ticks, small = 0, big = 0;
    for (int n = 0; running && n < 2048; n++) sd_xw(0, SD_DATA + (n & 0x3ff), (uint32_t)n * 0x010101u);
    if (running) { // an empty chain: the end bit in the first descriptor's address
        // (the poll loop's own floor)
        for (int k = 0; running && k < 3; k++) {
            const uint32_t c = sd_chain(0x4000, 20, &ticks);
            data("G3 empty: passes %u tsc %u\r\n", (unsigned)c, (unsigned)ticks);
            if (!ticks) { sd_dma_program(0); running = sd_run(0); break; }
        }
    }
    static const struct { const char *name; uint32_t control, base; } ways[] = {
        {"scratch15 out fmt2", 0x4be2, 0x20000}, {"scratch15 in fmt2", 0x4be0, 0x20000}, {"scratch15 out fmt1", 0x47e2, 0x20000},
        {"scratch15 in fmt1", 0x47e0, 0x20000}, {"scratch15 out fmt6", 0x5be2, 0x20000}, {"scratch14 in fmt2", 0x4bd0, 0x20000},
        {"fifo0 out fmt1", 0x4402, 0}, {"fifo0 out fmt2", 0x4802, 0}};
    static const uint32_t counts[] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024};
    for (unsigned w = 0; running && w < sizeof ways / sizeof ways[0]; w++)
        for (unsigned c = 0; running && c < sizeof counts / sizeof counts[0]; c++) {
            if (counts[c] == 1 && (ways[w].control & 0x1c00) == 0x400) continue; // a count of 1 in format 1: left out
            uint32_t passes[3], t[3];
            for (int k = 0; k < 3; k++) {
                sd_node(SD_NODE, 0x4000, ways[w].control, counts[c], SD_DATA, 0, ways[w].base, 0xfff);
                passes[k] = sd_chain(SD_NODE, 60, &t[k]);
                if (!t[k]) break;
            }
            data("G3 %s %u words: passes %u %u %u tsc %u %u %u\r\n", ways[w].name, (unsigned)counts[c], (unsigned)passes[0],
                 (unsigned)passes[1], (unsigned)passes[2], (unsigned)t[0], (unsigned)t[1], (unsigned)t[2]);
            if (!t[0]) { sd_dma_program(0); running = sd_run(0); }
            if (w == 0 && counts[c] == 32) small = passes[1];
            if (w == 0 && counts[c] == 1024) big = passes[1];
        }
    // chains of several nodes of 32 words, and one page-crossing transfer
    for (uint32_t nodes = 2; running && nodes <= 16; nodes *= 2) {
        for (uint32_t k = 0; k < nodes; k++)
            sd_node(SD_NODE + k * 8, k + 1 < nodes ? SD_NODE + (k + 1) * 8 : 0x4000, 0x4be2, 32, SD_DATA, 0, 0x20000 + k * 0x80, 0xfff);
        const uint32_t p = sd_chain(SD_NODE, 60, &ticks);
        data("G3 %u nodes of 32 words out: passes %u tsc %u\r\n", (unsigned)nodes, (unsigned)p, (unsigned)ticks);
        if (!ticks) { sd_dma_program(0); running = sd_run(0); }
    }
    if (running) {
        sd_node(SD_NODE, 0x4000, 0x4be2, 64, SD_DATA, 0, 0x20f80, 0xfff);
        const uint32_t p = sd_chain(SD_NODE, 60, &ticks);
        data("G3 64 words out across a page: passes %u tsc %u\r\n", (unsigned)p, (unsigned)ticks);
    }
    out("sound G3: poll passes for 32 words %u, 1024 words %u", (unsigned)small, (unsigned)big);
    section_end("snd_G3");
}
// G2: the core's speed while a long chain runs: 48 nodes of 1024 words; the rounds of loops it makes
// by the end of the chain and the whole's time, against the same loops with no chain (snd_T).
static void sd_g2(void)
{
    if (!section_begin("snd_G2")) return;
    static const char *const names[6] = {"poll only", "nop", "x read", "y read", "mix read", "mac"};
    static const struct { const char *name; uint32_t control; } ways[] = {{"out", 0x4be2}, {"in", 0x4be0}};
    for (int way = 0; way < 2; way++)
        for (int loops = 0; loops < 6; loops++) {
            sd_dma_program(loops);
            if (!sd_run(0)) continue;
            sd_xw(0, 0x2c, 100);
            for (uint32_t k = 0; k < 48; k++)
                sd_node(0x200 + k * 8, k < 47 ? 0x200 + (k + 1) * 8 : 0x4000, ways[way].control, 0x400, SD_DATA, 0, 0x20000, 0xfff);
            for (int again = 0; again < 2; again++) {
                uint32_t ticks;
                const uint32_t passes = sd_chain(0x200, 100, &ticks);
                data("G2 %s %s: rounds of %u instr %u tsc %u (48 x 1024 words)\r\n", ways[way].name, names[loops],
                     loops ? 1 + 1 + 900 + 1 : 2, (unsigned)passes, (unsigned)ticks);
                if (!ticks) break;
            }
        }
    sd_recording = 0;
    section_end("snd_G2");
}


#define SD_MINUS6 (0x180u << 20 | 0xfu << 16 | 0x180u << 4 | 0xfu) // TAR_VOLA: routes 0 and 1 at 180h, 6 and 7 off
enum { SDE_START, SDE_OFF, SDE_PAUSE, SDE_RELEASE, SDE_RELEASE0, SDE_LOCK, SDE_LOCK_VOL, SDE_LOCK_HELD_VOL, SDE_PAUSE_OFF,
       SDE_VOL, SDE_MUTE, SDE_PITCH, SDE_CURSOR, SDE_END, SDE_SECOND, SDE_COUNT };
static const char *const sd_e_names[SDE_COUNT] = {"on", "off", "pause-resume", "release1", "release0", "lock-unlock", "lock-vol-unlock",
    "lock-vol", "pause-off", "vol", "mute", "pitch", "cursor", "end-moved", "second voice on"};







// ---------------------------------------------------------------- eight-voice records
// Room for eight voices of a 4000h DC, one to each of bins 0-7, a record being the first word of each bin; no
// section here uses it.
static uint32_t sd_column[256];
static int sd_eight[8];

// ---------------------------------------------------------------- A13: the sample counter
static void sd_a13(void)
{
    if (!section_begin("snd_A13")) return;
    if (sd_frames_ok()) {
        sd_regs("running");
        // XGSCNT against the TSC, a second, and how it counts inside a frame
        const uint32_t x0 = rd(0x200c);
        const uint64_t t0 = sd_tsc();
        timed_sleep(400);
        const uint32_t x1 = rd(0x200c);
        const uint64_t t1 = sd_tsc();
        data("A13 xgs %u in tsc %u\r\n", (unsigned)(x1 - x0), (unsigned)(t1 - t0));
        data("A13 xgs every 5 us:");
        const uint32_t base = rd(0x200c);
        for (int k = 0; k < 64; k++) { data(" %u", (unsigned)(rd(0x200c) - base)); sd_us(5); }
        data("\r\n");
    }
    section_end("snd_A13");
}


// ---------------------------------------------------------------- the EP (snd_EP, snd_G7; snd_G9 too)
// A program for either core that serves copies: the token, then X:21 words from X:20 of the space X:24
// says (0 Y, 1 X, 2 P) to X:22 on, D0D0D0 in X:5F. It counts frames in X:11 and says each is done (done); it
// looks for the token at each frame and between them.
static void sd_service_program(int ep, int done)
{
    if (!ep) sd_recording = 0;
    sd_begin(ep, !done);
    sd_setx(0x11, 0);
    const unsigned over = sd_jmp(0);
    const unsigned serve = sd_n;
    sd_ldx(SD_A, 0x1f);
    sd_cmpi(0x5a5a5a);
    const unsigned none = sd_j(SD_NE, 0);
    sd_clr_a();
    sd_stx(SD_A, 0x1f);
    sd_ldx(SD_R0, 0x20);
    sd_ldx(SD_R0 + 1, 0x22);
    sd_ldx(SD_A, 0x24);
    sd_cmpi(1);
    const unsigned to_x = sd_j(SD_EQ, 0);
    sd_cmpi(2);
    const unsigned to_p = sd_j(SD_EQ, 0);
    unsigned ends[2];
    sd_do(0x21);
    sd_ldym(SD_X0, 3, 0);
    sd_stxm(SD_X0, 3, 1);
    sd_loop();
    ends[0] = sd_jmp(0);
    sd_here(to_x);
    sd_do(0x21);
    sd_ldxm(SD_X0, 3, 0);
    sd_stxm(SD_X0, 3, 1);
    sd_loop();
    ends[1] = sd_jmp(0);
    sd_here(to_p);
    sd_do(0x21);
    sd_w(0x07d884); // move p:(r0)+,x0
    sd_stxm(SD_X0, 3, 1);
    sd_loop();
    sd_here(ends[0]);
    sd_here(ends[1]);
    sd_setx(0x5f, 0xd0d0d0);
    sd_here(none);
    sd_w(0x00000c); // rts
    sd_here(over);
    const unsigned top = sd_n;
    const unsigned frame_at = sd_jset(1, SD_C5);
    sd_w(0x0d0000 | serve);
    sd_jmp(top);
    sd_to[frame_at] = sd_n;
    sd_movep(2, SD_C5);
    sd_incx(0x11);
    sd_w(0x0d0000 | serve);
    if (done) sd_done();
    sd_jmp(top);
}
static int sd_copy(int ep, uint32_t space, uint32_t from, uint32_t count, uint32_t *to)
{
    sd_xw(ep, 0x20, from);
    sd_xw(ep, 0x21, count);
    sd_xw(ep, 0x22, 0x100);
    sd_xw(ep, 0x24, space);
    sd_xw(ep, 0x5f, 0);
    sd_token(ep);
    if (!sd_wait_x(ep, 0x5f, 0xd0d0d0, 5, 30)) return 0;
    for (uint32_t k = 0; k < count; k++) to[k] = dsp_x(ep, 0x100 + k);
    return 1;
}
static int sd_ep_up;
static void sd_ep_section(void)
{
    if (!section_begin("snd_EP")) return;
    const int frames = sd_frames_ok();
    sd_window("G8 the EP in reset", 60, -1);
    data("EP X:10 %X P:0-3 %06X %06X %06X %06X\r\n", (unsigned)dsp_x(1, 0x10), (unsigned)dsp_p(1, 0), (unsigned)dsp_p(1, 1),
         (unsigned)dsp_p(1, 2), (unsigned)dsp_p(1, 3));
    sd_set_ep_tables();
    sd_service_program(1, 1);
    sd_ep_up = sd_run(0);
    sd_window("G8 the EP keeping the protocol", 100, -1);
    // Which GP frames the EP's frames start in: the GP's and the EP's counts as they change
    data("G8 gp:ep");
    uint32_t last = dsp_x(1, 0x11);
    const uint64_t t0 = sd_tsc();
    for (int seen = 0; seen < 24 && sd_tsc() - t0 < 733333ull * 100;) {
        const uint32_t e = dsp_x(1, 0x11), g = dsp_x(0, 0x11);
        if (e != last) { data(" %u:%u", (unsigned)g, (unsigned)e); last = e; seen++; }
    }
    data("\r\n");
    const int ep_frames = sd_frames_in(1, 100);
    uint32_t ticks = 0;
    if (sd_ep_up) {
        static const int rows[] = {SDT_NOP15, SDT_NOP31, SDT_XY, SDT_MAC, SDT_MAC_XY, SDT_X, SDT_Y, SDT_XW, SDT_P, SDT_JMP, SDT_IO, SDT_REP};
        for (unsigned k = 0; k < sizeof rows / sizeof rows[0]; k++) {
            const uint32_t t = sd_t_run(1, rows[k], sd_t_names[rows[k]], 100000);
            if (rows[k] == SDT_NOP15) ticks = t;
        }
    }
    sd_window("G8 the EP's loop done, no frames taken", 40, -1);
    dsp_reset(1, 1);
    sd_window("G8 the EP at RST 1", 40, -1);
    dsp_reset(1, 0);
    sd_window("G8 the EP at RST 0", 40, -1);
    dsp_reset(1, 1);
    out("sound EP: %s, %d frames/100ms (GP %s), nop16 %u", sd_ep_up ? "ran" : "did not run", ep_frames,
        frames ? "ok" : "none", (unsigned)ticks);
    section_end("snd_EP");
}
// The EP's Y space 0-1FFF as it reads it, in blocks of 256 words; a block like an earlier one only says so.
static uint32_t sd_rom[0x2000];
static void sd_dump_space(int ep, const char *name, uint32_t space, uint32_t from, uint32_t to)
{
    for (uint32_t at = from; at < to; at += 0x100) {
#ifdef PROBE_EMULATOR // what an emulator may not model and stop at
        if (space == 0 && ep && at >= 0x100 && at < 0x800) continue;
        if (space == 0 && ep && at >= 0x1000) continue;
#endif
        uint32_t *block = sd_rom + (at & 0x1fff);
        if (!sd_copy(ep, space, at, 0x100, block)) {
            data("%s %04X: no end (X:1D %X)\r\n", name, (unsigned)at, (unsigned)dsp_x(ep, 0x1d));
            sd_service_program(ep, 1);
            if (!sd_run(0)) return;
            continue;
        }
        uint32_t same = at;
        for (uint32_t before = from; before < at && same == at; before += 0x100)
            if (!memcmp(sd_rom + (before & 0x1fff), block, 0x400)) same = before;
        char label[24];
        snprintf(label, sizeof label, "%s %04X", name, (unsigned)at);
        if (same != at) data("%s = %04X\r\n", label, (unsigned)same);
        else if (ep && space == 0 && at >= 0x800 && at < 0x1000) { // the EP's Y ROM: its hash, not its words
            uint32_t hash = 0x811c9dc5u;
            for (unsigned k = 0; k < 0x100; k++)
                for (int b = 0; b < 4; b++) hash = (hash ^ (block[k] >> (b * 8) & 0xff)) * 0x01000193u;
            data("%s 256: ROM FNV-1a %08X\r\n", label, (unsigned)hash);
        } else sd_dump(label, block, 0x100);
    }
}
static void sd_g7(void)
{
    if (!section_begin("snd_G7")) return;
    if (sd_tables_done > 0) {
        sd_set_ep_tables();
        sd_service_program(1, 1);
        if (sd_run(0)) {
            memset(sd_rom, 0, sizeof sd_rom);
            for (uint32_t k = 0; k < 0x100; k++) wr(0x56000 + k * 4, 0x5a0000 ^ (k * 0x010203)); // Y RAM, a pattern
            sd_dump_space(1, "EP Y", 0, 0, 0x2000);
            // the repeats: a few words higher up
            static const uint32_t spots[] = {0x2000, 0x2800, 0x2fff, 0x4801, 0x8802, 0x10803, 0x800804, 0xff0805, 0xfff000, 0xffff00};
            for (unsigned k = 0; k < sizeof spots / sizeof spots[0]; k++) {
                uint32_t v = 0;
#ifdef PROBE_EMULATOR
                if ((spots[k] & 0x1fff) >= 0x1000 || ((spots[k] & 0x1fff) >= 0x100 && (spots[k] & 0x1fff) < 0x800)) continue;
#endif
                const int ok = sd_copy(1, 0, spots[k], 1, &v);
                data("EP Y:%X %s %06X\r\n", (unsigned)spots[k], ok ? "reads" : "no end", (unsigned)v);
                if (!ok) { sd_service_program(1, 1); if (!sd_run(0)) break; }
            }
        }
        dsp_reset(1, 1);
    }
    section_end("snd_G7");
}

// ---------------------------------------------------------------- DLS2 impulse phases
static uint32_t sd_phase[8]; // eight voices' impulse frames (X:11 mod 8); no section here uses it

// ---------------------------------------------------------------- rings: unaligned d4, formats 6 and 1, small d6
static void sd_ring(const char *what, uint32_t format, int inward, uint32_t count, uint32_t residue, uint32_t size_m1, uint32_t d4)
{
    static int page = 0x30;
    if (++page >= 0x70) page = 0x30;
    const uint32_t base = (uint32_t)page * 0x1000 + 0x100 + residue;
    volatile uint8_t *bytes = (volatile uint8_t *)sd_scratch + page * 0x1000;
#ifdef PROBE_EMULATOR // what an emulator may not model and stop at
    if (size_m1 + 1 < (format == 1 ? 2u : 4u)) return;
#endif
    for (uint32_t i = 0; i < 0x1000; i++) bytes[i] = inward ? (uint8_t)(i ^ i >> 8) : (uint8_t)(0xe0 + (i & 31));
    for (uint32_t k = 0; k < 64; k++) sd_xw(0, SD_DATA + k, inward ? 0xdddddd : (0xc0 + k) << 16 | (0x80 + k) << 8 | (0x40 + k));
    sd_node(SD_NODE, 0x4000, 0x43d0 | format << 10 | (inward ? 0 : 2), count, SD_DATA, d4, base, size_m1);
    uint32_t ticks;
    sd_chain(SD_NODE, 20, &ticks);
    data("ring %s %s fmt %u base %05X d6 %X d4 %06X -> %06X%s:", what, inward ? "in" : "out", (unsigned)format, (unsigned)base,
         (unsigned)size_m1, (unsigned)d4, (unsigned)dsp_x(0, SD_NODE + 4), ticks ? "" : " no end");
    if (inward) {
        for (uint32_t k = 0; k < count; k++) sd_buf[k] = dsp_x(0, SD_DATA + k);
        sd_dump("", sd_buf, count);
    } else {
        // every byte of the page that changed, as offset from 100h of the page and its bytes
        uint32_t i = 0;
        unsigned runs = 0;
        while (i < 0x1000 && runs < 12) {
            if (bytes[i] == (uint8_t)(0xe0 + (i & 31))) { i++; continue; }
            data(" +%X=", (unsigned)(i - 0x100) & 0xfff);
            unsigned shown = 0;
            while (i < 0x1000 && shown < 64 && bytes[i] != (uint8_t)(0xe0 + (i & 31))) { data("%02X", bytes[i]); i++; shown++; }
            runs++;
        }
        data("\r\n");
    }
    if (!ticks) { sd_dma_program(0); sd_run(0); }
}
static void sd_rings(void)
{
    if (!section_begin("snd_rings")) return;
    sd_dma_program(0);
    if (sd_run(0)) {
        static const uint32_t d4s[] = {1, 2, 3, 5, 6, 7, 0xfd, 0xfe, 0xff, 0x101};
        for (int in = 0; in < 2; in++)
            for (unsigned k = 0; k < sizeof d4s / sizeof d4s[0]; k++) sd_ring("d4", 2, in, 8, 0, 0xff, d4s[k]);
        for (int in = 0; in < 2; in++)
            for (unsigned k = 0; k < 6; k++) sd_ring("d4", 6, in, 8, 0, 0xff, d4s[k]);
        for (int in = 0; in < 2; in++)
            for (unsigned k = 0; k < 6; k++) sd_ring("d4", 1, in, 8, 0, 0xff, d4s[k]);
        for (uint32_t format = 1; format <= 6; format += format == 1 ? 1 : 4) // 1, 2, 6
            for (int in = 0; in < 2; in++) {
                static const uint32_t sizes[] = {0, 1, 2, 3, 4, 5, 7, 8, 0xb, 0xf, 0x12};
                for (unsigned k = 0; k < sizeof sizes / sizeof sizes[0]; k++) sd_ring("small", format, in, 8, 0, sizes[k], 0);
            }
        for (uint32_t residue = 1; residue < 4; residue++)
            for (int in = 0; in < 2; in++) {
                sd_ring("base", 6, in, 16, residue, 0x1f, 0);
                sd_ring("base", 1, in, 16, residue, 0x1f, 0);
                sd_ring("base", 1, in, 16, residue, 0x1d, 2);
            }
    }
    sd_recording = 0;
    section_end("snd_rings");
}

// ---------------------------------------------------------------- what may stop a DSP or the front end
// The sections from here on may stop a core or the front end; each recovers by booting again and says at its end
// whether frames still come.
// G10: DO loops whose last instructions are ones the manual restricts. Each runs alone: X:80 passes (r3),
// 81 r4 (a side target's, a subroutine's or the repeated move's count), 85 AF7E50 past the loop and then
// 86 LC 87 SP 8C SR 8D LA; 90 5D5D5D at the side target, with 91 LC 92 SP 93 SR 94 LA 95 r3 there; 8E a
// runaway (more than 12 passes), 8F an exception, 9F D0D0D0 the end. Before: LC AB12 LA C0 SR C00300.
#define SD_END 0x98
#define SD_SIDE 0xa0
#define SD_SUB 0xb8
#define SD_AFTER 0xc0
#define SD_RUNAWAY 0xe0
static void sd_at(unsigned at) { sd_n = at; }
static void sd_save(uint32_t code, uint32_t a) { sd_w2(0x057000 | code, a); } // movec reg,x:a (39 SR 3B SP 3E LA 3F LC)
enum { SDL_JGE_LA, SDL_JLT_LA, SDL_JMP_LA, SDL_JMP_LA1, SDL_JLT_LA1, SDL_JMP2_LA, SDL_JSR_LA1, SDL_JCLR_LA, SDL_JSET_LA, SDL_ENDDO_LA,
       SDL_ENDDO_LA1, SDL_ENDDO_LA2, SDL_REP_LA1, SDL_REP_LA, SDL_BRK_LA, SDL_BRK_LA1, SDL_NEST_LA, SDL_NEST_LA1, SDL_LC_LA1, SDL_LC_LA,
       SDL_BLT_LA, SDL_IMM_LA, SDL_RTS_LA, SDL_INTO_LA, SDL_TOP_LA, SDL_FOREVER, SDL_ONE_WORD, SDL_ZERO, SDL_REP_ZERO, SDL_SSH_LA1,
       SDL_JMP_LA2, SDL_COUNT };
static const char *const sd_l_names[SDL_COUNT] = {
    "jcc not taken at LA", "jcc taken at LA", "jmp at LA", "jmp at LA-1", "jcc taken at LA-1", "2-word jmp ending at LA", "jsr at LA-1",
    "jclr taken ending at LA", "jset not taken ending at LA", "enddo at LA", "enddo at LA-1", "enddo at LA-2", "rep at LA-1",
    "rep at LA", "brk taken at LA", "brk taken at LA-1", "two loops, one LA", "inner LA = outer LA-1", "LC = 1 written at LA-2,-1",
    "LC = 1 written ending at LA", "bcc taken at LA", "2-word move ending at LA", "rts at LA", "jmp to LA", "jmp to the top at LA",
    "do forever, brk at LA-1", "one-word body", "count 0", "rep 0", "ssh read at LA-1", "jmp at LA-2"};
static int sd_l_program(int variant)
{
    for (unsigned k = 0; k < 0x800; k++) sd_scratch[k] = 0x0c0000 | SD_END;
    sd_begin(0, sd_quiet);
    sd_to[0x31] = 0x5e5e5e; sd_to[0x33] = 0x8f; sd_to[0x34] = 0x0c0000 | SD_END;
    sd_to[0x39] = 0x11ee60; sd_to[0x3b] = 0x8f; sd_to[0x3c] = 0x0c0000 | SD_END;
    sd_gate();
    sd_w2(0x05f439, 0xc00300);                                  // SR as at reset
    sd_w2(0x05f43f, 0xab12); sd_w2(0x05f43e, SD_AFTER);         // LC, LA (an RTS that pops it lands there)
    sd_w(0x330000); sd_w(0x340000);                             // r3 = r4 = 0
    sd_w2(0x05f423, 0xffffff); sd_w2(0x05f424, 0xffffff);
    sd_w(0x20001b);
    sd_jmp(0x100);
    sd_at(SD_END);
    sd_setx(0x9f, 0xd0d0d0);
    { const unsigned here = sd_n; sd_jmp(here); }
    sd_at(SD_SIDE);
    sd_bump(4);
    sd_setx(0x90, 0x5d5d5d);
    sd_save(0x3f, 0x91); sd_save(0x3b, 0x92); sd_save(0x39, 0x93); sd_save(0x3e, 0x94);
    sd_stx(SD_R0 + 3, 0x95);
    sd_jmp(SD_AFTER);
    sd_at(SD_SUB);
    sd_bump(4);
    sd_w(0x00000c);
    sd_at(SD_AFTER);
    sd_setx(0x85, 0xaf7e50);
    sd_save(0x3f, 0x86); sd_save(0x3b, 0x87); sd_save(0x39, 0x8c); sd_save(0x3e, 0x8d);
    sd_stx(SD_R0 + 3, 0x80);
    sd_stx(SD_R0 + 4, 0x81);
    sd_jmp(SD_END);
    sd_at(SD_RUNAWAY);
    sd_setx(0x8e, 1);
    sd_jmp(SD_AFTER);
    sd_at(0x100);
    unsigned loop_at = 0, inner_at = 0;
    if (variant == SDL_RTS_LA) { // the loop inside a subroutine
        sd_w(0x0d0110); // jsr $110
        sd_jmp(SD_AFTER);
        sd_at(0x110);
    }
    if (variant == SDL_REP_ZERO) { // rep x:$22 (0) of move (r4)+, no loop
        sd_w(0x062220);
        sd_bump(4);
        sd_jmp(SD_AFTER);
        sd_at(0x180);
        return 1;
    }
    if (variant == SDL_FOREVER) { sd_w2(0x000203, 0); loop_at = sd_n - 1; } // do forever
    else if (variant == SDL_ZERO) { sd_w2(0x062200, 0); loop_at = sd_n - 1; } // do x:$22 (0)
    else { sd_w2(0x060580, 0); loop_at = sd_n - 1; } // do #5
    const unsigned top = sd_n;
    sd_bump(3);
    if (variant == SDL_ONE_WORD) goto close;
    sd_mv(SD_A, SD_R0 + 3);
    sd_cmpi(12);
    sd_j(SD_GT, SD_RUNAWAY); // below: LT true
    sd_w(0);
    switch (variant) {
    case SDL_JGE_LA: sd_j(SD_GE, SD_SIDE); break;
    case SDL_JLT_LA: sd_j(SD_LT, SD_SIDE); break;
    case SDL_JMP_LA: sd_jmp(SD_SIDE); break;
    case SDL_JMP_LA1: sd_jmp(SD_SIDE); sd_w(0); break;
    case SDL_JMP_LA2: sd_jmp(SD_SIDE); sd_w(0); sd_w(0); break;
    case SDL_JLT_LA1: sd_j(SD_LT, SD_SIDE); sd_w(0); break;
    case SDL_JMP2_LA: sd_w2(0x0af080, SD_SIDE); break;
    case SDL_JSR_LA1: sd_w(0x0d0000 | SD_SUB); sd_w(0); break;
    case SDL_JCLR_LA: sd_w2(0x0a2280, SD_SIDE); break; // jclr #0,x:$22 (0)
    case SDL_JSET_LA: sd_w2(0x0a22a0, SD_SIDE); break;
    case SDL_ENDDO_LA: sd_w(0x00008c); break;
    case SDL_ENDDO_LA1: sd_w(0x00008c); sd_w(0); break;
    case SDL_ENDDO_LA2: sd_w(0x00008c); sd_w(0); sd_w(0); break;
    case SDL_REP_LA1: sd_w(0x0603a0); sd_bump(4); break;
    case SDL_REP_LA: sd_w(0x0603a0); break;
    case SDL_BRK_LA: sd_w(0x000219); break; // brklt
    case SDL_BRK_LA1: sd_w(0x000219); sd_w(0); break;
    case SDL_NEST_LA: sd_w2(0x060380, 0); inner_at = sd_n - 1; sd_bump(4); sd_to[inner_at] = sd_n - 1; break;
    case SDL_NEST_LA1: sd_w2(0x060380, 0); inner_at = sd_n - 1; sd_bump(4); sd_to[inner_at] = sd_n - 1; sd_w(0); break;
    case SDL_LC_LA1: sd_w2(0x05f43f, 1); sd_w(0); break;
    case SDL_LC_LA: sd_w2(0x05f43f, 1); break;
    case SDL_BLT_LA: { // blt, one word
        const uint32_t d = (SD_SIDE - sd_n) & 0x1ff;
        sd_w(0x059400 | ((d >> 5) & 15) << 6 | (d & 31));
        break;
    }
    case SDL_IMM_LA: sd_imm(SD_X0, 0x123456); break;
    case SDL_RTS_LA: sd_w(0x00000c); break;
    case SDL_INTO_LA: sd_jmp(sd_n + 2); sd_w(0); sd_bump(4); break;
    case SDL_TOP_LA: sd_jmp(top); break;
    case SDL_FOREVER: sd_w2(0x0140c5, 5); sd_w(0x000217); sd_w(0); break; // cmp #5,a / brkgt / nop
    case SDL_ZERO: sd_w(0); break;
    case SDL_SSH_LA1: sd_w(0x044484 | 0); sd_w(0); break; // patched below
    }
    if (variant == SDL_SSH_LA1) { sd_n -= 2; sd_save(0x3c, 0x83); sd_w(0); } // movec ssh,x:$83 at LA-2,LA-1
close:
    sd_to[loop_at] = sd_n - 1;
    if (variant == SDL_REP_LA) sd_bump(4);
    if (variant == SDL_ENDDO_LA || variant == SDL_ENDDO_LA1 || variant == SDL_ENDDO_LA2) sd_w(0);
    sd_jmp(SD_AFTER);
    sd_at(0x180);
    return 1;
}
static void sd_g10(void)
{
    if (!section_begin("snd_G10")) return;
    sd_recording = 0;
    int ended = 0;
    for (int variant = 0; variant < SDL_COUNT; variant++) {
        sd_l_program(variant);
        sd_n = 0x800; // the fill is in the image already
        if (!sd_run(0)) continue;
        for (uint32_t a = 0x80; a < 0xa0; a++) sd_xw(0, a, 0);
        sd_token(0);
        const int ok = sd_wait_x(0, 0x9f, 0xd0d0d0, 20, 10) != 0;
        uint32_t x[32];
        for (unsigned k = 0; k < 32; k++) x[k] = dsp_x(0, 0x80 + k);
        ended += ok;
        data("G10 %s: %s\r\n", sd_l_names[variant], ok ? "ended" : "NO END");
        sd_dump("  X:80", x, 32);
    }
    dsp_reset(0, 0);
    out("sound G10: %d of %d loop-end cases ended", ended, SDL_COUNT);
    section_end("snd_G10");
}
// G11: WAIT and STOP. The program counts its way: X:12 1 before, 2 past the instruction, then frames in X:11
// with the instruction in place of the wait (variant 2).
static void sd_g11(void)
{
    if (!section_begin("snd_G11")) return;
    static const char *const names[] = {"WAIT once", "RESET once", "WAIT as the frame wait", "STOP once"};
    static const uint32_t words[] = {0x000086, 0x000084, 0x000086, 0x000087};
    for (int variant = 0; variant < 4; variant++) {
        sd_recording = 0;
        sd_begin(0, 0);
        sd_setx(0x12, 1);
        if (variant != 2) sd_w(words[variant]);
        else {
            sd_movep(2, SD_C5);
            sd_w(0x000086);
        }
        sd_w(0);
        sd_setx(0x12, 2);
        const unsigned top = sd_n;
        sd_frame();
        sd_incx(0x11);
        sd_done();
        if (variant == 2) { sd_w(0x000086); sd_w(0); sd_incx(0x13); }
        sd_jmp(top);
        if (!sd_run(0)) continue;
        timed_sleep(20);
        data("G11 %s: X:12 %X frames %X woken %X P:40 %06X X:1D %X RST %X\r\n", names[variant], (unsigned)dsp_x(0, 0x12),
             (unsigned)dsp_x(0, 0x11), (unsigned)dsp_x(0, 0x13), (unsigned)dsp_p(0, 0x40), (unsigned)dsp_x(0, 0x1d), (unsigned)rd(0x3fffc));
        sd_window("  ", 20, -1);
        dsp_reset(0, 0);
    }
    data("G11 after: frames %s\r\n", sd_frames_ok() ? "come" : "do not come");
    section_end("snd_G11");
}
// G9: what each core reads at X and Y:FFFF80-FFFFFF, one word at a time.
static void sd_g9_core(int ep)
{
    sd_service_program(ep, 1);
    if (!sd_run(0)) return;
    int hung = 0;
    for (uint32_t space = 0; space < 2; space++) {
        uint32_t words[128];
        for (uint32_t k = 0; k < 128; k++) {
            const uint32_t a = 0xffff80 + k;
            words[k] = 0;
#ifdef PROBE_EMULATOR
            if (space == 0 ? ep != 0 : !((a >= 0xffffb0 && a <= 0xffffb3) || a == 0xffffc5 || (a >= 0xffffd4 && a <= 0xffffd7))) continue;
#endif
            if (hung > 4) { words[k] = 0xbad000; continue; }
            if (!sd_copy(ep, space, a, 1, &words[k])) {
                words[k] = 0xbad000 | k;
                hung++;
                sd_service_program(ep, 1);
                if (!sd_run(0)) return;
            }
        }
        char label[32];
        snprintf(label, sizeof label, "G9 %s %c:FFFF80", dsp_name(ep), space ? 'X' : 'Y');
        sd_dump(label, words, 128);
    }
    data("G9 %s: %d reads did not end\r\n", dsp_name(ep), hung);
}
static void sd_g9(void)
{
    if (!section_begin("snd_G9")) return;
    sd_g9_core(0);
    sd_set_ep_tables();
    sd_g9_core(1);
#ifndef PROBE_EMULATOR // what an emulator may not model and stop at
    memset(sd_rom, 0, sizeof sd_rom);
    sd_service_program(1, 1);
    if (sd_run(0)) {
        sd_dump_space(1, "EP P", 2, 0x1000, 0x2000);
        memset(sd_rom, 0, sizeof sd_rom);
        sd_dump_space(1, "EP X", 1, 0xc00, 0x1800);
    }
#endif
    dsp_reset(1, 1);
    data("G9 after: frames %s\r\n", sd_frames_ok() ? "come" : "do not come");
    section_end("snd_G9");
}
// snd_regs (lines labeled A13): what the register space holds (reads only), and the front end halted.
static void sd_regs_risk(void)
{
    if (!section_begin("snd_regs")) return;
#ifndef PROBE_EMULATOR // what an emulator may not model and stop at
    if (sd_frames_ok()) {
        static const uint32_t ranges[][2] = {{0x1000, 0x1600}, {0x2000, 0x2200}, {0x3000, 0x3100}, {0x4000, 0x4100}, {0x20000, 0x20020}};
        for (unsigned r = 0; r < sizeof ranges / sizeof ranges[0]; r++) {
            data("A13 %05X:", (unsigned)ranges[r][0]);
            unsigned shown = 0;
            for (uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4) {
                const uint32_t v = rd(a);
                if (!v) continue;
                data(" %X=%X", (unsigned)a, (unsigned)v);
                if (++shown % 16 == 0) data("\r\n ");
            }
            data("\r\n");
        }
        wr(0x1100, (rd(0x1100) & ~0xe0u) | 0x80);
        timed_sleep(3);
        sd_regs("front end halted");
        wr(0x1100, rd(0x1100) & ~0xe0u);
        data("A13 regs after: frames %s\r\n", sd_frames_ok() ? "come" : "do not come");
    }
#endif
    section_end("snd_regs");
}
// snd_A13_modes: the sample counter's modes (SECTL 4:3); the normal one is put back after each.
static void sd_a13_risk(void)
{
    if (!section_begin("snd_A13_modes")) return;
    if (sd_frames_ok()) {
        for (uint32_t mode = 0; mode < 2; mode++) { // modes 0 and 1 only: no driver sets 2 or 3
#ifdef PROBE_EMULATOR
            if (mode > 1) continue;
#endif
            wr(0x2000, (rd(0x2000) & ~0x18u) | mode << 3);
            char label[24];
            snprintf(label, sizeof label, "A13 SECTL mode %u", (unsigned)mode);
            sd_window(label, 30, -1);
            wr(0x2000, (rd(0x2000) & ~0x18u) | 8);
            timed_sleep(3);
        }
        sd_window("A13 mode 1 again", 30, -1);
        data("A13 after: frames %s\r\n", sd_frames_ok() ? "come" : "do not come");
    }
    section_end("snd_A13_modes");
}

// ---------------------------------------------------------------- snd_voice_off: a voice turned off or paused
// A steady DC voice (SRC_DC_LONG into bin 9) is stopped with VOICE_OFF (128h) or paused with VOICE_PAUSE (140h, bit
// 18 set), `into` samples into a frame (the sample counter XGSCNT, 32 samples a frame), and bin 9 of the mix is read
// in the frames around it. Run from main.c's sound_tests() before the other sound sections, only when the baseline
// voice was heard in the mix.
static int32_t mix_word(int bin, int n) // a mix bin's word n, sign-extended from 24 bits
{
    uint32_t v = rd(0x35000 + (bin * 32 + n) * 4) & 0xffffff;
    return (int32_t)(v ^ 0x800000) - 0x800000;
}
static voice_t dc_voice(int bin) // the 1024-sample DC loop, full volume on route 0 into the bin
{
    voice_t v = voice_new(0, SRC_DC_LONG, FMT_S16);
    v.end = 1023;
    vol_route(&v, 0, 0);
    bin_route(&v, 0, bin);
    return v;
}
static uint32_t vo_frame; // the sample counter's frame (XGSCNT / 32) last waited for

// The next frame once `into` samples of it have played (the voice processor has written the frame's mix by then).
static void vo_next_frame(unsigned into)
{
    for (;;) {
        const uint32_t now = rd(0x200c);
        if ((now >> 5) == vo_frame || (now & 31) < into) continue;
        vo_frame = now >> 5;
        return;
    }
}
static void vo_take(int32_t frame[32])
{
    for (int n = 0; n < 32; n++) frame[n] = mix_word(9, n);
}
static void vo_report(const char *name, const char *what, int32_t frames[][32], int count, int marked)
{
    group();
    out("%s %s", name, what);
    for (int g = 0; g < count; g++)
        out(" %c%06X %06X %06X %06X %06X", g == marked ? '>' : ' ', (unsigned)frames[g][0] & 0xffffff,
            (unsigned)frames[g][8] & 0xffffff, (unsigned)frames[g][16] & 0xffffff, (unsigned)frames[g][24] & 0xffffff,
            (unsigned)frames[g][31] & 0xffffff);
    for (int g = 0; g < count; g++) {
        data("%s frame %d%s:", name, g, g == marked ? " (method sent in this one)" : "");
        for (int n = 0; n < 32; n++) data(" %06X", (unsigned)frames[g][n] & 0xffffff);
        data("\r\n");
    }
}
// A steady voice, then `method` (128h off or 140h pause) sent `into` samples into a frame: the frame before the
// one it is sent in and the frames after.
static void vo_stop(const char *name, uint32_t att, unsigned into, int pause)
{
    live("%s", name);
    voice_t v = dc_voice(9);
    vol_route(&v, 0, att);
    const int h = voice_start(&v);
    Sleep(30); // past the first frame's fade-in and any envelope
    int32_t frames[16][32];
    vo_frame = rd(0x200c) >> 5;
    vo_next_frame(into);
    vo_take(frames[0]);
    vo_next_frame(into);
    if (pause) fe(0x140, 0x40000u | (uint32_t)h);
    else fe(0x128, (uint32_t)h);
    vo_take(frames[1]);
    int got = 2;
    for (; got < (pause ? 6 : 9); got++) {
        vo_next_frame(into);
        vo_take(frames[got]);
    }
    if (pause) {
        fe(0x140, (uint32_t)h); // resume: pause bit clear
        const int resumed = got;
        vo_take(frames[got++]);
        for (; got < resumed + 6; got++) {
            vo_next_frame(into);
            vo_take(frames[got]);
        }
        voice_stop(h);
        Sleep(20);
        vo_report(name, "pause 4 frames, resume (> = paused):", frames, got, 1);
        group();
        out("  resumed in frame %d", resumed);
        data("%s resumed in frame %d\r\n", name, resumed);
        return;
    }
    Sleep(20);
    char what[80];
    snprintf(what, sizeof what, "VOICE_OFF %u in, att %03Xh (> = sent):", into, (unsigned)att);
    vo_report(name, what, frames, got, 1);
}
static void snd_voice_off(int mix_heard)
{
    if (!section_begin("snd_voice_off")) return;
    if (!mix_heard) out("snd_voice_off: no mix heard, so not run");
    else {
        // The block's header goes onto the page with its first line.
        snprintf(pending_header, sizeof pending_header, "%s", "-- a voice turned off or paused: samples 0 8 16 24 31 --");
        vo_stop("O1", 0, 8, 0);
        vo_stop("O2", 0x280, 8, 0);
        vo_stop("P1", 0, 8, 1);
        vo_stop("O3", 0, 24, 0);
    }
    section_end("snd_voice_off");
}

static void sound_sections(void)
{
    if (!sd_alloc() || !sd_samples()) { out("sound: no memory"); return; }
    const DWORD began = GetTickCount();
    sd_fe0 = fe_timeouts;
    sd_frames();
    sd_set_tables(); // again, should that section have been skipped
    sd_recording = 0;
    sd_time();
    sd_g1();
    sd_g3();
    sd_g2();
    sd_ep_section();
    sd_g7();
    sd_a13();
    sd_rings();
    sd_g10();
    sd_regs_risk();
    sd_g9();
    sd_a13_risk();
    sd_g11();
    dsp_reset(1, 1);
    dsp_reset(0, 0);
    out("sound: %u s, front end timeouts %d", (unsigned)((GetTickCount() - began) / 1000), fe_timeouts);
}
