// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// What the processor's instructions cost, in TSC ticks (one a clock at 733 MHz): string moves and stores against
// count and alignment, the x87 divider and square root under each precision control, taken and not-taken branches,
// the integer divider beside the x87 one, and an INT n with its IRETD. Uses system.h's helpers. None of these
// sections has been run on a console yet; reference/ has nothing for them.
//
// Every kernel runs between CPUID; RDTSC and CPUID; RDTSC, with interrupts off, from instructions in assembly (the
// build is not optimized), and each number is the least of 16 runs, so caches and branch predictors are warm. A cost
// per instruction is the difference between the same kernel with N2 and with N1 copies of the instruction, divided by
// N2 - N1, so the frame's own cost drops out; it is written with two decimals ("38.00"). The raw least ticks follow
// as "N1:T1 N2:T2". Nothing is written but the probe's own memory; tm_int loads its own IDT for a moment (below).
//
// tm_rep: "counts 0 1 2 ..." (elements), "empty E" and "empty_std E" (the frame with the same register loads and no
//   string instruction; the second also runs STD and CLD), then one line a case, "NAME D/S" then the least ticks
//   for each count minus the empty frame, then "per P start S": P ticks a further element (from the two largest
//   counts), S the ticks at count 0 that line would give. NAME: movsb, movsw, movsd, stosb, stosw, stosd with REP and
//   the direction flag clear, movsd_down and movsb_down with it set (STD before, CLD after); D and S the destination's
//   and source's byte offsets from 64-byte aligned buffers (S 0 for the stores). Counts above 64 KB of bytes are left
//   out. The buffers are cached memory: copies up to 16 KB each way stay in the first-level cache.
// tm_fpu: under each precision control ("pc24", "pc53", "pc64": control words 007Fh, 027Fh, 037Fh), "pcP fdiv A/B
//   ind per X ..." a further FDIV when each divides the same A by B (FLD ST(0); FDIV ST(0), ST(2); FSTP ST(0)), "pcP
//   fdiv A/B dep per X ..." when each divides B by the one before (FDIVR: the operand goes A, B/A, A, ...); "pcP fsqrt
//   A ind per X ..." (FLD ST(0); FSQRT; FSTP ST(0)); "pcP fadd dep per X ..." (FADD ST(0), ST(1) in a chain: the
//   adder's latency, a check of the method). Then sy_fpu_end's "cw sw tags" line.
// tm_branch: "jmp", "jz_taken" and "jnz_not_taken" (each to the next instruction, unrolled), "nop" (unrolled, for
//   comparison), "dec_jnz" (a loop of DEC ECX; JNZ), "nop2_dec_jnz" (two NOPs in that loop) and "loop" (the LOOP
//   instruction), then "jmp16" and "jz_taken16" (the same taken jumps 16 bytes apart, each over 14 bytes that do not
//   run: the rows above have a jump every 2 bytes, eight in each 16 bytes of code, which may cost what the branch
//   target buffer does with so many and not what a taken jump does), each "NAME per X N1:T1 N2:T2" (unrolled
//   copies, or loop iterations).
// tm_div: "div8", "div16", "div32" (DIV CL, CX, ECX of 1000 by 7, the dividend loaded again before each), then under
//   precision controls 64 and 24 bits "pcP fdiv", "pcP div32+fdiv" (one of each in turn: a pair), "pcP fsqrt",
//   "pcP div32+fsqrt", each "per X N1:T1 N2:T2". If the integer and x87 dividers are one unit, a pair costs the sum of
//   its two; if they are separate, about the larger of them.
// tm_int: "idt base B limit L gate HI LO": the IDT the kernel runs with (SIDT) and its gate for vector 40h (no device
//   interrupts there: the PICs are at 30h-3Fh). The kernel's IDT is not written: with interrupts off, the probe loads
//   (LIDT) its own copy of it, 256 gates, with gate 40h an interrupt gate (ring 0, the current CS) to an IRETD in this
//   file, measures "int40 per X N1:T1 N2:T2" (INT 40h and the IRETD back, ring 0 to ring 0), and loads the kernel's
//   IDT register again as SIDT gave it, before interrupts are on again; "idt after base B limit L same" is SIDT
//   then ("DIFFERENT" if it does not give back the kernel's). An NMI meanwhile finds the kernel's own gates
//   in the copy. "not run: ..." when the kernel's IDT is not valid memory (MmIsAddressValid of its first and last
//   byte). The PROBE_EMULATOR build leaves tm_int out: an emulator whose SIDT does not give back what INT n uses (an
//   HLE kernel without an IDT of its own) may stop there.

static uint32_t tm_t;                   // the frame's result: ticks
static uint32_t tm_ecx, tm_esi, tm_edi; // loaded by the kernels after the start
static double tm_a, tm_b;               // x87 operands

// A kernel: "before" runs outside the timed frame (x87 loads), "setup" and "body" inside, "after" outside again.
// Operands: %1 tm_ecx, %2 tm_esi, %3 tm_edi, %4 tm_a, %5 tm_b.
#define TM_START "xorl %%eax, %%eax\n\tcpuid\n\trdtsc\n\tmovl %%eax, %0\n\t"
#define TM_STOP "\n\txorl %%eax, %%eax\n\tcpuid\n\trdtsc\n\tsubl %0, %%eax\n\tmovl %%eax, %0\n\t"
#define TM_KERNEL(name, before, setup, body, after) \
    static uint32_t name(void) \
    { \
        __asm__ __volatile__(before "\n\t" TM_START setup "\n\t" body TM_STOP after \
                             : "+m"(tm_t) : "m"(tm_ecx), "m"(tm_esi), "m"(tm_edi), "m"(tm_a), "m"(tm_b) \
                             : "eax", "ebx", "ecx", "edx", "esi", "edi", "cc", "memory", SY_ST); \
        return tm_t; \
    }
// The same body N1 and N2 times over.
#define TM_PAIR(name, before, setup, body, after, n1, n2) \
    TM_KERNEL(name##_n1, before, setup, ".rept " #n1 "\n\t" body "\n\t.endr", after) \
    TM_KERNEL(name##_n2, before, setup, ".rept " #n2 "\n\t" body "\n\t.endr", after)
typedef struct { const char *name; uint32_t (*n1)(void), (*n2)(void); unsigned c1, c2; } tm_pair;
#define TM_ROW(name, n1, n2) {#name, name##_n1, name##_n2, n1, n2}

// The least of 16 runs; interrupts off for each run unless the caller has them off already.
static uint32_t tm_least(uint32_t (*kernel)(void), int irq)
{
    uint32_t least = ~0u;
    for (int k = 0; k < 16; k++) {
        const uint32_t flags = irq ? sy_irq_off() : 0;
        const uint32_t t = kernel();
        if (irq) sy_irq_on(flags);
        if (t < least) least = t;
    }
    return least;
}
typedef struct { char text[16]; } tm_number;
static tm_number tm_text(int hundredths) // "-1.25"
{
    tm_number n;
    const unsigned a = (unsigned)(hundredths < 0 ? -hundredths : hundredths);
    snprintf(n.text, sizeof n.text, "%s%u.%02u", hundredths < 0 ? "-" : "", a / 100, a % 100);
    return n;
}
static void tm_put(int hundredths) { data("%s", tm_text(hundredths).text); }
// "NAME per X N1:T1 N2:T2"; returns X in hundredths.
static int tm_pair_line(const char *prefix, const tm_pair *row, int irq)
{
    const uint32_t t1 = tm_least(row->n1, irq), t2 = tm_least(row->n2, irq);
    const int per = (int)(((int64_t)t2 - (int64_t)t1) * 100 / (int64_t)(row->c2 - row->c1));
    data("%s%s per ", prefix, row->name);
    tm_put(per);
    data(" %u:%u %u:%u\r\n", row->c1, (unsigned)t1, row->c2, (unsigned)t2);
    return per;
}

// ---------------------------------------------------------------- tm_rep: REP MOVS and REP STOS
#define TM_REP_SETUP "movl %1, %%ecx\n\tmovl %2, %%esi\n\tmovl %3, %%edi\n\tmovl $0x5a5a5a5a, %%eax"
TM_KERNEL(tm_rep_empty, "", TM_REP_SETUP, "", "")
TM_KERNEL(tm_rep_empty_std, "", TM_REP_SETUP, "std\n\tcld", "")
TM_KERNEL(tm_movsb, "", TM_REP_SETUP, "rep movsb", "")
TM_KERNEL(tm_movsw, "", TM_REP_SETUP, "rep movsw", "")
TM_KERNEL(tm_movsd, "", TM_REP_SETUP, "rep movsl", "")
TM_KERNEL(tm_stosb, "", TM_REP_SETUP, "rep stosb", "")
TM_KERNEL(tm_stosw, "", TM_REP_SETUP, "rep stosw", "")
TM_KERNEL(tm_stosd, "", TM_REP_SETUP, "rep stosl", "")
TM_KERNEL(tm_movsd_down, "", TM_REP_SETUP, "std\n\trep movsl\n\tcld", "")
TM_KERNEL(tm_movsb_down, "", TM_REP_SETUP, "std\n\trep movsb\n\tcld", "")
static uint8_t tm_src[65536 + 64] __attribute__((aligned(64)));
static uint8_t tm_dst[65536 + 64] __attribute__((aligned(64)));
static void tm_rep(void)
{
    if (!section_begin("tm_rep")) return;
    static const uint32_t counts[] = {0, 1, 2, 3, 4, 8, 16, 32, 64, 128, 256, 1024, 4096, 16384};
    enum { COUNTS = sizeof counts / sizeof counts[0] };
    static const struct { const char *name; uint32_t (*kernel)(void); uint8_t size, store, down; } ops[] = {
        {"movsb", tm_movsb, 1, 0, 0}, {"movsw", tm_movsw, 2, 0, 0}, {"movsd", tm_movsd, 4, 0, 0},
        {"stosb", tm_stosb, 1, 1, 0}, {"stosw", tm_stosw, 2, 1, 0}, {"stosd", tm_stosd, 4, 1, 0},
        {"movsd_down", tm_movsd_down, 4, 0, 1}, {"movsb_down", tm_movsb_down, 1, 0, 1}};
    static const uint8_t move_offsets[][2] = {{0, 0}, {1, 1}, {4, 4}, {1, 0}, {0, 1}, {4, 0}}; // destination, source
    static const uint8_t store_offsets[][2] = {{0, 0}, {1, 0}, {2, 0}, {4, 0}};
    data("counts");
    for (unsigned c = 0; c < COUNTS; c++) data(" %u", (unsigned)counts[c]);
    data("\r\n");
    tm_ecx = 0;
    tm_esi = (uint32_t)tm_src;
    tm_edi = (uint32_t)tm_dst;
    const uint32_t empty = tm_least(tm_rep_empty, 1), empty_std = tm_least(tm_rep_empty_std, 1);
    data("empty %u empty_std %u\r\n", (unsigned)empty, (unsigned)empty_std);
    int movsd_per = 0, movsb_per = 0, movsd_start = 0;
    for (unsigned o = 0; o < sizeof ops / sizeof ops[0]; o++) {
        const unsigned cases = ops[o].down ? 1 : ops[o].store ? 4 : 6;
        for (unsigned c = 0; c < cases; c++) {
            const uint8_t *const offset = ops[o].store ? store_offsets[c] : move_offsets[c];
            int ticks[COUNTS];
            uint32_t used[COUNTS];
            unsigned n = 0;
            for (unsigned k = 0; k < COUNTS; k++) {
                const uint32_t bytes = counts[k] * ops[o].size;
                if (bytes > 65536) break;
                tm_ecx = counts[k];
                tm_esi = (uint32_t)tm_src + offset[1];
                tm_edi = (uint32_t)tm_dst + offset[0];
                if (ops[o].down && bytes) { tm_esi += bytes - ops[o].size; tm_edi += bytes - ops[o].size; }
                ticks[n] = (int)tm_least(ops[o].kernel, 1) - (int)(ops[o].down ? empty_std : empty);
                used[n++] = counts[k];
            }
            data("%s %u/%u", ops[o].name, offset[0], offset[1]);
            for (unsigned k = 0; k < n; k++) data(" %d", ticks[k]);
            const int per = (int)(((int64_t)ticks[n - 1] - ticks[n - 2]) * 100 / (int64_t)(used[n - 1] - used[n - 2]));
            const int start = ticks[n - 1] - (int)((int64_t)per * used[n - 1] / 100);
            data(" per ");
            tm_put(per);
            data(" start %d\r\n", start);
            if (!c && !strcmp(ops[o].name, "movsd")) { movsd_per = per; movsd_start = start; }
            if (!c && !strcmp(ops[o].name, "movsb")) movsb_per = per;
        }
    }
    out("tm_rep: movsd %s/element + %d, movsb %s/byte", tm_text(movsd_per).text, movsd_start, tm_text(movsb_per).text);
    section_end("tm_rep");
}

// ---------------------------------------------------------------- tm_fpu: FDIV and FSQRT under each precision control
#define TM_X87_AB "fldl %5\n\tfldl %4" // ST(0) = a, ST(1) = b
#define TM_X87_A "fldl %4"
#define TM_X87_POP2 "fstp %%st(0)\n\tfstp %%st(0)"
#define TM_X87_POP1 "fstp %%st(0)"
TM_PAIR(fdiv_ind, TM_X87_AB, "", "fld %%st(0)\n\tfdiv %%st(2), %%st\n\tfstp %%st(0)", TM_X87_POP2, 8, 40)
TM_PAIR(fdiv_dep, TM_X87_AB, "", "fdivr %%st(1), %%st", TM_X87_POP2, 8, 40)
TM_PAIR(fsqrt_ind, TM_X87_A, "", "fld %%st(0)\n\tfsqrt\n\tfstp %%st(0)", TM_X87_POP1, 8, 40)
TM_PAIR(fadd_dep, TM_X87_AB, "", "fadd %%st(1), %%st", TM_X87_POP2, 8, 40)
static void tm_fpu(void)
{
    if (!section_begin("tm_fpu")) return;
    static const struct { const char *name; double a, b; } divides[] = {
        {"1/3", 1, 3}, {"2/1", 2, 1}, {"1/1", 1, 1}, {"355/113", 355, 113}, {"1e300/7e-300", 1e300, 7e-300}, {"0/3", 0, 3}};
    static const struct { const char *name; double a; } roots[] = {{"2", 2}, {"4", 4}, {"1", 1}, {"0.75", 0.75}, {"1e300", 1e300}, {"0", 0}};
    static const uint16_t controls[] = {0x07f, 0x27f, 0x37f};
    static const char *const prefixes[] = {"pc24 ", "pc53 ", "pc64 "};
    tm_pair rows[] = {TM_ROW(fdiv_ind, 8, 40), TM_ROW(fdiv_dep, 8, 40), TM_ROW(fsqrt_ind, 8, 40), TM_ROW(fadd_dep, 8, 40)};
    rows[0].name = rows[2].name = "ind";
    rows[1].name = "dep";
    rows[3].name = "fadd dep";
    int fdiv[3] = {0}, fsqrt[3] = {0};
    sy_fpu_begin();
    for (int p = 0; p < 3; p++) {
        sy_cw(controls[p]);
        for (unsigned k = 0; k < sizeof divides / sizeof divides[0]; k++) {
            tm_a = divides[k].a;
            tm_b = divides[k].b;
            char prefix[40];
            snprintf(prefix, sizeof prefix, "%sfdiv %s ", prefixes[p], divides[k].name);
            const int per = tm_pair_line(prefix, &rows[0], 1);
            tm_pair_line(prefix, &rows[1], 1);
            if (!k) fdiv[p] = per;
        }
        for (unsigned k = 0; k < sizeof roots / sizeof roots[0]; k++) {
            tm_a = roots[k].a;
            char prefix[40];
            snprintf(prefix, sizeof prefix, "%sfsqrt %s ", prefixes[p], roots[k].name);
            const int per = tm_pair_line(prefix, &rows[2], 1);
            if (!k) fsqrt[p] = per;
        }
        tm_a = 1;
        tm_b = 1;
        tm_pair_line(prefixes[p], &rows[3], 1);
    }
    sy_fpu_end();
    out("tm_fpu: fdiv 1/3 at 24/53/64 bits %d %d %d", fdiv[0] / 100, fdiv[1] / 100, fdiv[2] / 100);
    out("tm_fpu: fsqrt 2 at 24/53/64 bits %d %d %d", fsqrt[0] / 100, fsqrt[1] / 100, fsqrt[2] / 100);
    section_end("tm_fpu");
}

// ---------------------------------------------------------------- tm_branch: taken and not-taken branches
// The short (8-bit displacement) forms, as bytes: this build's assembler writes 32-bit displacements otherwise.
TM_PAIR(jmp, "", "", ".byte 0xeb, 0x00", "", 32, 160)                            // JMP to the next instruction
TM_PAIR(jz_taken, "", "xorl %%ecx, %%ecx", ".byte 0x74, 0x00", "", 32, 160)      // JZ, ZF set
TM_PAIR(jnz_not_taken, "", "xorl %%ecx, %%ecx", ".byte 0x75, 0x00", "", 32, 160) // JNZ, ZF set
TM_PAIR(nop, "", "", "nop", "", 32, 160)
TM_KERNEL(tm_dec_jnz, "", "movl %1, %%ecx", "decl %%ecx\n\t.byte 0x75, 0xfd", "")                     // back to the DEC
TM_KERNEL(tm_nop2_dec_jnz, "", "movl %1, %%ecx", "nop\n\tnop\n\tdecl %%ecx\n\t.byte 0x75, 0xfb", "") // back to the first NOP
TM_KERNEL(tm_loop, "", "movl %1, %%ecx", "1:\n\tloop 1b", "")
#define TM_LOOPS(name) \
    static uint32_t name##_n1(void) { tm_ecx = 32; return tm_##name(); } \
    static uint32_t name##_n2(void) { tm_ecx = 160; return tm_##name(); }
TM_LOOPS(dec_jnz)
TM_LOOPS(nop2_dec_jnz)
TM_LOOPS(loop)
// The taken jumps again, one in every 16 bytes: each jumps over 14 bytes of NOPs to the next.
TM_PAIR(jmp16, "", "", ".byte 0xeb, 0x0e\n\t.fill 14, 1, 0x90", "", 32, 160)
TM_PAIR(jz_taken16, "", "xorl %%ecx, %%ecx", ".byte 0x74, 0x0e\n\t.fill 14, 1, 0x90", "", 32, 160)
static void tm_branch(void)
{
    if (!section_begin("tm_branch")) return;
    const tm_pair rows[] = {TM_ROW(jmp, 32, 160), TM_ROW(jz_taken, 32, 160), TM_ROW(jnz_not_taken, 32, 160), TM_ROW(nop, 32, 160),
                            TM_ROW(dec_jnz, 32, 160), TM_ROW(nop2_dec_jnz, 32, 160), TM_ROW(loop, 32, 160),
                            TM_ROW(jmp16, 32, 160), TM_ROW(jz_taken16, 32, 160)};
    int per[9];
    for (int k = 0; k < 9; k++) per[k] = tm_pair_line("", &rows[k], 1);
    out("tm_branch: jmp %s jz taken %s not %s", tm_text(per[0]).text, tm_text(per[1]).text, tm_text(per[2]).text);
    out("tm_branch: dec+jnz loop %s, loop %s", tm_text(per[4]).text, tm_text(per[6]).text);
    out("tm_branch: 16 bytes apart: jmp %s jz taken %s", tm_text(per[7]).text, tm_text(per[8]).text);
    section_end("tm_branch");
}

// ---------------------------------------------------------------- tm_div: the integer divider beside the x87 one
#define TM_DIV_SETUP "movl $7, %%ecx\n\tmovl $1000, %%esi"
#define TM_DIV32 "xorl %%edx, %%edx\n\tmovl %%esi, %%eax\n\tdivl %%ecx\n\t"
#define TM_FDIV "fld %%st(0)\n\tfdiv %%st(2), %%st\n\tfstp %%st(0)\n\t"
#define TM_FSQRT "fld %%st(0)\n\tfsqrt\n\tfstp %%st(0)\n\t"
TM_PAIR(div8, "", TM_DIV_SETUP, "movl %%esi, %%eax\n\tdivb %%cl", "", 8, 40)
TM_PAIR(div16, "", TM_DIV_SETUP, "xorl %%edx, %%edx\n\tmovl %%esi, %%eax\n\tdivw %%cx", "", 8, 40)
TM_PAIR(div32, "", TM_DIV_SETUP, TM_DIV32, "", 8, 40)
TM_PAIR(fdiv, TM_X87_AB, "", TM_FDIV, TM_X87_POP2, 8, 40)
TM_PAIR(div32_fdiv, TM_X87_AB, TM_DIV_SETUP, TM_DIV32 TM_FDIV, TM_X87_POP2, 8, 40)
TM_PAIR(fsqrt, TM_X87_AB, "", TM_FSQRT, TM_X87_POP2, 8, 40)
TM_PAIR(div32_fsqrt, TM_X87_AB, TM_DIV_SETUP, TM_DIV32 TM_FSQRT, TM_X87_POP2, 8, 40)
static void tm_div(void)
{
    if (!section_begin("tm_div")) return;
    tm_pair rows[] = {TM_ROW(div8, 8, 40), TM_ROW(div16, 8, 40), TM_ROW(div32, 8, 40), TM_ROW(fdiv, 8, 40),
                            TM_ROW(div32_fdiv, 8, 40), TM_ROW(fsqrt, 8, 40), TM_ROW(div32_fsqrt, 8, 40)};
    rows[4].name = "div32+fdiv";
    rows[6].name = "div32+fsqrt";
    int per[2][7] = {{0}};
    for (int k = 0; k < 3; k++) per[0][k] = tm_pair_line("", &rows[k], 1);
    static const uint16_t controls[] = {0x37f, 0x07f};
    static const char *const prefixes[] = {"pc64 ", "pc24 "};
    sy_fpu_begin();
    tm_a = 1;
    tm_b = 3;
    for (int p = 0; p < 2; p++) {
        sy_cw(controls[p]);
        for (int k = 3; k < 7; k++) per[p][k] = tm_pair_line(prefixes[p], &rows[k], 1);
    }
    sy_fpu_end();
    out("tm_div: div32 %d, fdiv %d, both %d (64 bits)", per[0][2] / 100, per[0][3] / 100, per[0][4] / 100);
    out("tm_div: at 24 bits fdiv %d, div32+fdiv %d", per[1][3] / 100, per[1][4] / 100);
    section_end("tm_div");
}

// ---------------------------------------------------------------- tm_int: INT n and IRETD
#ifndef PROBE_EMULATOR
#define TM_VECTOR 0x40
TM_PAIR(int40, "", "", "int $0x40", "", 8, 40)
static uint32_t tm_iret_address(void) // an IRETD the gate points to
{
    uint32_t address;
    __asm__ __volatile__("movl $1f, %0\n\tjmp 2f\n1:\n\tiretl\n2:" : "=r"(address));
    return address;
}
typedef struct __attribute__((packed)) { uint16_t limit; uint32_t base; } tm_idtr;
static uint32_t tm_idt[512] __attribute__((aligned(8))); // 256 gates
#endif
static void tm_int(void)
{
    if (!section_begin("tm_int")) return;
#ifdef PROBE_EMULATOR
    data("left out of the emulator build\r\n");
    section_end("tm_int");
    return;
#else
    tm_idtr kernel;
    __asm__ __volatile__("sidt %0" : "=m"(kernel));
    const unsigned bytes = kernel.limit + 1u < sizeof tm_idt ? kernel.limit + 1u : (unsigned)sizeof tm_idt;
    const int valid = MmIsAddressValid((PVOID)kernel.base) && MmIsAddressValid((PVOID)(kernel.base + bytes - 1));
    const int has_gate = valid && kernel.limit >= TM_VECTOR * 8 + 7;
    const volatile uint32_t *const gate = (const volatile uint32_t *)(kernel.base + TM_VECTOR * 8);
    data("idt base %08X limit %X gate %08X %08X\r\n", (unsigned)kernel.base, kernel.limit, has_gate ? (unsigned)gate[1] : 0u,
         has_gate ? (unsigned)gate[0] : 0u);
    if (!valid) {
        data("not run: the IDT is not valid memory\r\n");
        out("tm_int: not run");
        section_end("tm_int");
        return;
    }
    memset(tm_idt, 0, sizeof tm_idt);
    memcpy(tm_idt, (const void *)kernel.base, bytes);
    uint16_t cs;
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    const uint32_t handler = tm_iret_address();
    tm_idt[TM_VECTOR * 2] = (uint32_t)cs << 16 | (handler & 0xffff);
    tm_idt[TM_VECTOR * 2 + 1] = (handler & 0xffff0000u) | 0x8e00; // present, ring 0, 32-bit interrupt gate
    const tm_idtr own = {sizeof tm_idt - 1, (uint32_t)tm_idt};
    const tm_pair row = TM_ROW(int40, 8, 40);
    const uint32_t flags = sy_irq_off();
    __asm__ __volatile__("lidt %0" : : "m"(own) : "memory");
    const int per = tm_pair_line("", &row, 0);
    __asm__ __volatile__("lidt %0" : : "m"(kernel) : "memory");
    tm_idtr after;
    __asm__ __volatile__("sidt %0" : "=m"(after));
    sy_irq_on(flags);
    data("idt after base %08X limit %X %s\r\n", (unsigned)after.base, after.limit,
         after.base == kernel.base && after.limit == kernel.limit ? "same" : "DIFFERENT");
    out("tm_int: INT 40h + IRETD %s", tm_text(per).text);
    section_end("tm_int");
#endif
}

static void cpu_timing_tests(void)
{
    tm_rep();
    tm_fpu();
    tm_branch();
    tm_div();
    tm_int();
}
