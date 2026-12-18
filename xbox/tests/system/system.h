// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The system: the processor (CPUID, the TSC against the chip set's timers, RCPPS/RSQRTPS, x87 and SSE results), the
// chip set's clocks and registers, video timing and the encoder's field pin, what an access costs, SMBus, PCI
// configuration, power management, RTC and PIT, AC97, the pad's USB reports, the hard disk's DMA, and how far the
// pusher runs ahead of PGRAPH. Nothing here writes to EEPROM, flash, a disk, the fan or the SMC, and PCI configuration
// is only read. The I/O writes are the ones a read needs (RTC index, PIT latch, CF8, all with interrupts off and put
// back), port 80h, and registers given their own value back for timing; sy_ac97 plays silence and puts its registers
// back. main.c runs sy_dma_get among the graphics sections, then sy_tests(): sy_cpuid, sy_vblank, fields, sy_ptimer,
// sy_pci, sy_access, sy_smbus, sy_pm, sy_rtc_pit, sy_ac97, sy_pad, sy_hdd, sy_rcp, sy_trig, sy_xlog, sy_fist, sy_prec,
// sy_mxcsr. The PROBE_EMULATOR build leaves out reads an emulator may not model and stop at (some registers, PCI
// offsets, SMBus devices, ports).
//
// Each section's lines are in probe-data.txt between "#### NAME" and "#### end NAME". Numbers are hex unless said;
// word lists (data_words) are "label n" then n words, 8 a line. t, ticks and clocks are TSC ticks (733 MHz); PM is the
// ACPI timer at the PM block + 8 (3.375 MHz), the block's base read at the LPC bridge's (0:1.0) offset 84h.
//
// Preamble (lines before the first section, from main.c's calls into this file): "video before the probe's mode
//   set: ..." and sy_video("before"), main.c's "video mode: ..." line, "field before|after the video mode: t,06h,pin
//   ... reads N failed F" (the Conexant's field counter, SMBus 8Ah register 06h, and the encoder's field pin, PM C0h
//   bit 5, over 300 ms: each change, 64 at most), sy_video("after"), "field after the graphics start: ..." and "pin
//   and raster after the graphics start: reads N high H changes t,CCRRRRRR ..." (PM C0h for 100 ms: CC the byte,
//   RRRRRR the raster register's low 24 bits; H the reads with bit 5 set).
// sy_vblank (sy_video("current") with everything): "TAG mode WxHxBPP@R encoder E pack P"; GPU registers "offset=value"
//   4 a line (PCRTC 600800-600810, 600100 interrupt, 600140 enable, PRAMDAC PLLs 680500-68050C, 680600 and the
//   flat-panel timing 680800-68089C; the console build also 600830-600860); "600804 32" (here only: 16 reads back to
//   back, then 16 reads 970 us apart); "TAG raster changes N" then "dt,value" 12 a line, value the raster register
//   600808h (line in bits 10:0, bit 16 vblank), dt from the previous entry: every change over 36 ms here; over 84 ms
//   in the preamble, keeping only changes that are not to the next line, and each 64th line. "first|last tsc T pm P"
//   bracket "rise 61" (when bit 16 was first seen set, 61 vblanks, from one start), "rise_gap 61" (how long before
//   that it was last read: the error bar) and "wrap 61" (when the line number fell). Four "intr target L first F seen
//   S before R0 after R1 t T": interrupts off from 8 lines before the vblank line, R0 and R1 the raster at and after
//   the read that saw PCRTC_INTR (600100h) bit 0, F its value at the start, T from the start. "pin reads N high H
//   changes t,GGRRRRRR ..." the same as the preamble's pin line, over 150 ms, 48 changes at most.
// sy_cpuid: "cpuid LEAF eax ebx ecx edx" for leaves 0-2; "mxcsr M mask K cw C cr0 cr4 eflags"; "fxsave 8" (FXSAVE's
//   first 8 words; word 7 is MXCSR_MASK); "rdtsc_pairs 16" (back-to-back RDTSC differences); "pm_then_tsc 64" (32
//   pairs: PM, TSC from the start); five "tick tsc T pm P" 500 ms apart (the TSC just after PM ticked); "kernel
//   frequency F tick_increment I" (decimal); four "counter C pm P" (KeQueryPerformanceCounter's low word beside PM).
// fields: the raster register (600808h, line in bits 10:0) polled until its line falls 601 times, about 10 s; at
//   each fall the TSC and KeQueryPerformanceCounter (the ACPI timer, 3.375 MHz). Screen lines "fields: N, last line
//   L" (falls counted after the first, the highest line seen) and "fields: cycles C + M e6, ticks T": the TSC ticks
//   (M millions and C) and the timer's ticks from the first fall to the last. Rate N * 3375000 / T a second; the TSC
//   over the same time (C + M e6) * 3375000 / T.
// sy_ptimer: one line "offset=value" of PTIMER 9200 (numerator), 9210 (denominator), 9400/9410 (TIME_0/TIME_1),
//   9420 (alarm), 9100/9140 (interrupt, enable), PRAMDAC 680500/68050C and PMC 200; "time0_then_tsc 256" (128 pairs:
//   TIME_0, TSC from the start, back to back); six "sample time1 time0 tsc pm" 200 ms apart, just after TIME_0 changed.
// sy_pci: "B:D.F 64" then the function's 64 configuration words, for 0:0.0 0:0.3 0:1.0 0:1.1 0:2.0-0:6.0 0:8.0 0:9.0
//   0:30.0 1:0.0 (a read of 0:0.1, 0:0.2 or bus 1 beyond 1:0.0 stops a console). The PROBE_EMULATOR build leaves out
//   0:8.0 and reads only offsets 0, 8 and Ch of 0:0.0 0:0.3 0:1.0 0:1.1 (the rest written as 0).
// sy_access: "name n t1 t2 t3 t4 t5": the ticks of five passes of n accesses in a loop, interrupts off; subtract
//   "none" (the empty loop) and divide by n. _r/_8/_16/_32 reads, _w writes of the register's own value, _wr a write
//   then a read; ram_wb/uc/wc cached, uncached and write-combined memory, ram_movntps 16-byte non-temporal stores;
//   pci_cf8_cfc a CF8 write and CFC read. "name off": the device is disabled in its PCI command (or no memory).
// sy_smbus: reads as "AA:CC=value,ticks" or "AA:CC!status,ticks" (8-bit addresses): SMC (20h) 01h four times, 03h,
//   04h, 0Fh, 1Bh; the console build adds SMC 09h, 0Ah, 10h and the temperature sensor (98h) 0-3. "time" then 16
//   reads of SMC 04h, then four of an absent address (62h). Per encoder (8Ah Conexant, D4h Focus, E0h Xcalibur)
//   "encoder AA errors E ticks T" and its 256 registers, 32 a line (EE a failed read), or "encoder AA absent".
//   "field t,06h,pin,raster ... reads N" (Conexant 06h, PM C0h bit 5 and 600808h at each change over 300 ms); three
//   "smc read T status after S" (the SMBus status port after a kernel read).
// sy_pm: twice, 5 ms apart, "OO=value" for the PM block's offsets 00-08 (08h the 32-bit timer), 20-2A and 40-4E
//   (not 10h-1Fh: the processor level registers stop the clock), then "gpio" and the 26 bytes C0h-D9h; then "pic imr
//   21h A1h elcr 4D0h 4D1h" and "port61" (four reads). The PROBE_EMULATOR build reads fewer offsets, GPIO C0h only
//   and no port 61h.
// sy_rtc_pit: "rtc A B D" (registers 0Ah, 0Bh, 0Dh; not 0Ch, which a read clears); "rtc start pm P tsc T polls N:"
//   then "t,uip,changed" (register A bit 7, and whether the seconds changed since the last poll) at each change over
//   2.4 s, 24 at most; "rtc_end tsc pm"; "pit status S" (channel 0's read-back status); "pm_then_pit 320" (160 pairs:
//   PM, the latched channel 0 count, about 35 us apart); "kernel ticks N pm P" (KeTickCount and PM over a 1 s sleep,
//   decimal).
// sy_ac97: the ACI registers "OFF=value" (MMIO FEC00100h-178h; the console build reads more); "control C ready after
//   T status S"; once the codec is ready, its registers "RR=value,ticks[!]" 00-7Eh ("!": the link's read time-out,
//   130h bit 15, was set after it); "run tsc pm" as 32 buffers of 2048 samples of silence start (LVI 31, no
//   interrupts); "picb N:" each change over 60 ms, 120 at most, 16 a line: "dt/114h/118h" when CIV, LVI, SR, PIV or CR
//   changed (114h = CIV | LVI<<8 | SR<<16, 118h = PICB | PIV<<16 | CR<<24), else "dt/PICB"; five "rate civ C picb P
//   civ C2 pm P" 50 ms apart; "lvi N:" three 256-sample buffers with LVI 2, for 25 ms (logged when 114h or 118h's
//   upper half changes); "end 114h 118h sr SR"; "left control status" once put back. "off": the ACI is disabled.
// sy_pad: "ohci0 24", "ohci1 24" (OHCI registers 00-5Ch, the HCCA and list pointers 10h-30h written as 0; "ohciN off"
//   when disabled); "frame_and_remaining 32" (16 pairs HcFmNumber, HcFmRemaining); "pad type T report R" and each
//   endpoint's address, attributes, size and interval; then "alone reports N in T lengths L bad B" (the pad untouched
//   for 2 s; L a mask of 1 << report length, B reports with an error status) and "dt,frame[c]" 16 a line: dt in us
//   (decimal) from the previous report, frame HcFmNumber's low 16 bits, c the report differed; "moved ..." the same
//   while the screen asks for a stick to be turned.
// sy_hdd: "bm PORT status S command C" (the IDE bus master); five read sizes 512-131072, six reads each from 4 MB on
//   partition0 through the kernel (nothing written): "SIZE.PASS status S bytes B call C t:SS ... released R end E" -
//   C when NtReadFile returned, then each change of the bus master status (bit 0 active, bit 2 interrupt), read with
//   interrupts off until it has been still for 50 us with bit 2 set (20 ms at most), R interrupts on again, E the
//   request done, all from the call. "not opened STATUS" when the disk did not open.
// sy_dma_get: how far the pusher runs ahead of PGRAPH. Three pushes of 8 draws (12 blended full-screen rectangles
//   each) with 64 NOPs after each and 300 at the end: case 0 plain, 1 WAIT_FOR_IDLE after each draw, 2 SET_REFERENCE
//   (method 50h) 5000h+d after each. "case V base B get G idle status S end E marks ..." (E and the marks are byte
//   offsets: the end, and just after each draw's commands); "samples N logged n done T" then "dt,get,status,cache" 6
//   a line at each change of USER DMA_GET or PGRAPH's status (160 at most; get from the base, cache CACHE1
//   PUT<<16|GET, in case 2 the channel's reference 800048h; T when GET was at the end with the status 0); "status
//   values" each status seen *times; last "idle": PGRAPH's status, then PFIFO 3214h (CACHE1 status), 3220h (DMA push),
//   3228h (DMA state), 3210h and 3270h (CACHE1 PUT and GET) at rest.
// sy_rcp: "rcpps 4096", "rsqrtps 8192": RCPPS of 3F800000h + (k << 11) (1 to 2) and RSQRTPS of the same (1 to 4); up
//   to 48 "kkk+bbb=result" where 001h, 400h or 7FFh in the fraction below the top 12 bits gives another (scalar)
//   result; "rcp|rsqrt scalar differs S low bits matter L"; "eN 32" the same fractions (k << 18 | k << 2) at exponent
//   N; then 32 special inputs for RCPSS, then RSQRTSS, "in=out,flags" 4 a line (MXCSR's flag bits after, from 1F80h).
// The x87 sections (sy_trig, sy_xlog, sy_fist, sy_prec) write an 80-bit value as 20 hex digits (sign and exponent,
//   then the 64-bit significand), then ":" and the status word after the instruction (C2 0400h: argument out of
//   range). An input table's FNV-1a hash comes before its results; each section ends "cw C sw S tags T" (tags FFFF:
//   nothing left on the stack).
//   sy_trig: "KK sin:sw cos:sw tan:sw" for the 256 inputs of sy_in_trig, then FPTAN's pushed value when it is not 1.0
//   (tagged :1111), then "=:sw" when FSINCOS gave FSIN's and FCOS's results, else its two.
//   sy_xlog: F2XM1 of 256 inputs, then over 256 pairs (a, b) each FPATAN arctan(a/b), FYL2X a*log2(b), FYL2XP1
//   a*log2(b+1) and one FPREM step of a by b: "NAME hash", then 4 results a line after the first one's index.
//   sy_fist: "rc.KK i16:sw i32:sw i64:sw frndint" (FISTP to 16, 32 and 64 bits, then FRNDINT) for 48 inputs under
//   each rounding mode; then "fRC.KK float:sw double:sw" (FST of trig inputs 40h-4Fh).
//   sy_prec: "KK.p add sub mul div sqrt(a)" for 48 pairs under precision control p (0: 24 bits, 1: 53, 2: 64); then
//   "tK": FSIN, F2XM1, FYL2X and FPATAN under 24, then 53 bits, "=" where the 64-bit result was the same.
// sy_mxcsr: "mxcsr M mask K"; for MXCSR 1F80h, 3F80h, 5F80h, 7F80h (rounding 0-3), 9F80h (FZ), 1FC0h (DAZ), 9FC0h
//   (both) - or "XXXX not available" when MXCSR_MASK lacks the bit - the value, then 40 lines "KK result:flags" of
//   ADDSS SUBSS MULSS DIVSS MINSS MAXSS SQRTSS CMPLTSS (rounding 1-3 leave out MIN, MAX and CMPLT); then per rounding
//   mode "rc.KK cvtss2si:flags cvttss2si:flags" for 24 inputs, 4 a line, and "iRC" CVTSI2SS of 8 integers.

typedef struct { uint32_t lo, hi; uint16_t se, pad; } sy_x80;

// ==== inputs ====
// Fixed operand tables for the CPU sections. 80-bit values are {significand low 32 bits, high 32 bits, sign and
// exponent}; sy_in_floats (40 pairs, sy_mxcsr), sy_in_cvtf and sy_in_cvti are single-precision and integer words.
// sy_in_trig: specials (00-12h: zeros, denormals, the smallest and largest normals, infinities, NaNs, unsupported
// encodings, 1, -1), 2^63 and around it (13h-17h), tiny values, ordinary ones, values at and near multiples of pi/2
// (82h-CDh), then large ones. sy_in_atan, sy_in_log, sy_in_log1, sy_in_prem and sy_in_prec are pairs (a, b).
static const sy_x80 sy_in_trig[256] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0x00000000, 0x0000, 0}, {0x00000001, 0x00000000, 0x8000, 0},
    {0xffffffff, 0x7fffffff, 0x0000, 0}, {0x00000000, 0x80000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0xffffffff, 0xffffffff, 0x7ffe, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0xffffffff, 0xffffffff, 0xffff, 0},
    {0x00000005, 0xa0000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xffff, 0}, {0x00000000, 0x40000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x7fff, 0},
    {0x00000000, 0x40000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x403e, 0},
    {0x00000000, 0x80000000, 0xc03e, 0}, {0xffffffff, 0xffffffff, 0x403d, 0}, {0x00000000, 0x80000000, 0x403f, 0}, {0x00000001, 0x80000000, 0x403e, 0},
    {0x00000000, 0x80000000, 0x3f9b, 0}, {0x00000000, 0x80000000, 0x3faf, 0}, {0x64a070a2, 0xbee13527, 0x3fb9, 0}, {0x00000000, 0x80000000, 0xbfba, 0},
    {0x00000000, 0x80000000, 0x3fbb, 0}, {0xc4cfeefe, 0xdb727893, 0xbfbc, 0}, {0xd402025a, 0xec3433fa, 0x3fbd, 0}, {0x00000000, 0x80000000, 0xbfbe, 0},
    {0x00000000, 0x80000000, 0x3fbf, 0}, {0xcb1c2759, 0xa6b00820, 0xbfc0, 0}, {0xba1b3f96, 0xc230193f, 0x3fc1, 0}, {0xd5b8ce1d, 0x94b456fd, 0x3fcd, 0},
    {0x00000000, 0x80000000, 0x3fd7, 0}, {0xf6167e59, 0x97967bc4, 0x3fdd, 0}, {0x00000000, 0x80000000, 0xbfde, 0}, {0x00000000, 0x80000000, 0x3fdf, 0},
    {0x44bcccb0, 0xb3f2133a, 0xbfe0, 0}, {0xcdedb68e, 0xc3a0e6fe, 0x3fe1, 0}, {0x00000000, 0x80000000, 0x3fe3, 0}, {0x4b0f34cb, 0x8d66e9c7, 0x3fe5, 0},
    {0x00000000, 0x80000000, 0x3fe7, 0}, {0x00000000, 0x80000000, 0x3feb, 0}, {0x00000000, 0x80000000, 0x3fef, 0}, {0xcca8cac1, 0xc26c0dd9, 0x3ff1, 0},
    {0x00000000, 0x80000000, 0x3ff3, 0}, {0x85d38306, 0xa044d494, 0x3ff5, 0}, {0x00000000, 0x80000000, 0xbff6, 0}, {0x00000000, 0x80000000, 0x3ff7, 0},
    {0x9eb812ef, 0xa5ad99d5, 0xbff8, 0}, {0xefb7b7ea, 0x964a57c5, 0x3ff9, 0}, {0x4bc072dc, 0xebed4290, 0x4001, 0}, {0xb862fdf8, 0xda5fa7ca, 0x4001, 0},
    {0x5fc14ba4, 0xc754a988, 0x3fff, 0}, {0x4e96db12, 0x829b811a, 0x3ffa, 0}, {0x72dff559, 0xa9edbf30, 0xbffe, 0}, {0xd7c0ffd8, 0xb3c17ead, 0xbffa, 0},
    {0xbe24561c, 0xaa8b1743, 0xbffe, 0}, {0x8a8d479e, 0xe3bf9a96, 0xc000, 0}, {0x6f8266d5, 0xdd94f007, 0x3ffe, 0}, {0xabafbf07, 0xc49156f3, 0xc001, 0},
    {0x6f6b4648, 0xfee819a7, 0x3ffe, 0}, {0x95be7e2d, 0xd2609ecc, 0x3ffc, 0}, {0x00f199be, 0xc710e82e, 0xbffc, 0}, {0x5708ff7f, 0xc24266b7, 0xbffd, 0},
    {0x987d87d8, 0xcdc6b006, 0xc000, 0}, {0x0c3bb8ec, 0x97e6f46c, 0xc000, 0}, {0x26d13e0a, 0x84bdd594, 0xc002, 0}, {0xfabc2de1, 0xccdd8aee, 0xbffd, 0},
    {0x004c939f, 0xf4c82ae6, 0xc001, 0}, {0x91d0d5e3, 0xdba5c260, 0x3ffd, 0}, {0xc7626e1b, 0xc74a7f08, 0x3ffb, 0}, {0xec3b93de, 0xc29f72fc, 0xc002, 0},
    {0x363ff88f, 0xeb31e7c2, 0x3ffa, 0}, {0xad175283, 0x8d382420, 0x3ffe, 0}, {0x59c3db82, 0x9aca067e, 0xc001, 0}, {0x7fcd0367, 0xe5f73ae3, 0xc002, 0},
    {0x1aa8fec5, 0xc7cd0a00, 0x3ffb, 0}, {0x86327e1d, 0xa4f00065, 0x3ffc, 0}, {0xa7b191ca, 0xfc97f19d, 0xbffb, 0}, {0x6c3e9e2c, 0xa824709b, 0xbffc, 0},
    {0x5b40f1ca, 0xb932460f, 0xc002, 0}, {0x615e9029, 0xbfb13fc2, 0xbfff, 0}, {0x5a9a7fa8, 0xae6d532c, 0xbfff, 0}, {0xaddb2d1d, 0x94c9cccf, 0xbffe, 0},
    {0xb99fa9a2, 0xf0c2d29c, 0x3ffa, 0}, {0xf5c4461a, 0xb135f320, 0x3ffc, 0}, {0xff834ba6, 0xe68eee19, 0x4002, 0}, {0x7f0192aa, 0xbb664012, 0x3ffe, 0},
    {0x533f9320, 0xe6130755, 0xbffd, 0}, {0x66a83f56, 0xa3987466, 0x3fff, 0}, {0x4458b4a7, 0x9d3d8bfa, 0x3fff, 0}, {0x13f31071, 0xc24389d2, 0x3ffd, 0},
    {0xb16fbac3, 0xd1232d80, 0x4001, 0}, {0xbf8de54b, 0xf669aac9, 0xbffc, 0}, {0x61857daa, 0xef624c69, 0x4001, 0}, {0x4e9cfe68, 0xb5a91979, 0xbfff, 0},
    {0x86b807a9, 0x9b92e713, 0x3ffe, 0}, {0xb6b5af37, 0x918c2c37, 0xc000, 0}, {0xda2d47ee, 0x81cbd852, 0x3ffe, 0}, {0xd59f5ed3, 0xbea1dcbc, 0x4000, 0},
    {0xa3d6d2c9, 0x938247d5, 0x3ffe, 0}, {0xf368099f, 0xfa9c93de, 0x3fff, 0}, {0x412624ba, 0xdc4905df, 0x3fff, 0}, {0x45c9c937, 0xa2e73b33, 0xc002, 0},
    {0x31e97812, 0x859ae962, 0xbffc, 0}, {0x01c36b1c, 0xfe39cfcf, 0xbffb, 0}, {0x10c57871, 0xf7376743, 0x3ffe, 0}, {0xed14cbed, 0xe0b07d28, 0x4002, 0},
    {0x90a5abeb, 0xac051d4f, 0x4002, 0}, {0xa2d96927, 0xbc510750, 0xc002, 0}, {0x46862660, 0xf3c35e1a, 0x3fff, 0}, {0xef65d7f1, 0x9f25c3d9, 0x4001, 0},
    {0x1f95d99d, 0x83e9e84d, 0x4002, 0}, {0xa2aa7abc, 0xb53067f9, 0x4000, 0}, {0xdc59c73d, 0xb4312a59, 0x3ffa, 0}, {0x5281762e, 0xbfea0a7e, 0xc000, 0},
    {0x82a49f06, 0xee971e10, 0xc002, 0}, {0x4fd252aa, 0xe30c3a16, 0x3ffa, 0}, {0x15bb7e30, 0xd5bd2a6d, 0xbffc, 0}, {0x092cab3f, 0xcd2ace0f, 0xbffb, 0},
    {0x3767ccd1, 0x92834edb, 0xc000, 0}, {0x51add1c4, 0xe1001a78, 0x3ffc, 0}, {0xfa9ee8ac, 0x88471116, 0xc001, 0}, {0xe9ea5e28, 0xc863ab83, 0xbffc, 0},
    {0xa447b289, 0xbf75a129, 0x4000, 0}, {0x52499340, 0xa1460915, 0x3ffa, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x2168c236, 0xc90fdaa2, 0xbfff, 0},
    {0x2168c234, 0xc90fdaa2, 0x3fff, 0}, {0x2168c000, 0xc90fdaa2, 0x3fff, 0}, {0x00000000, 0xc90fdb00, 0x3fff, 0}, {0x2168c235, 0xc90fdaa2, 0x4000, 0},
    {0x2168c236, 0xc90fdaa2, 0x4000, 0}, {0x2168c234, 0xc90fdaa2, 0x4000, 0}, {0x2168c000, 0xc90fdaa2, 0x4000, 0}, {0x00000000, 0xc90fdb00, 0x4000, 0},
    {0x990e91a8, 0x96cbe3f9, 0x4001, 0}, {0x990e91a9, 0x96cbe3f9, 0xc001, 0}, {0x990e91a7, 0x96cbe3f9, 0x4001, 0}, {0x990e9000, 0x96cbe3f9, 0x4001, 0},
    {0x00000000, 0x96cbe400, 0x4001, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0}, {0x2168c236, 0xc90fdaa2, 0x4001, 0}, {0x2168c234, 0xc90fdaa2, 0x4001, 0},
    {0x2168c000, 0xc90fdaa2, 0x4001, 0}, {0x00000000, 0xc90fdb00, 0x4001, 0}, {0xa9c2f2c2, 0xfb53d14a, 0x4001, 0}, {0xa9c2f2c3, 0xfb53d14a, 0xc001, 0},
    {0xa9c2f2c1, 0xfb53d14a, 0x4001, 0}, {0xa9c2f000, 0xfb53d14a, 0x4001, 0}, {0x00000000, 0xfb53d100, 0x4001, 0}, {0x990e91a8, 0x96cbe3f9, 0x4002, 0},
    {0x990e91a9, 0x96cbe3f9, 0x4002, 0}, {0x990e91a7, 0x96cbe3f9, 0x4002, 0}, {0x990e9000, 0x96cbe3f9, 0x4002, 0}, {0x00000000, 0x96cbe400, 0x4002, 0},
    {0xdd3ba9ee, 0xafeddf4d, 0x4002, 0}, {0xdd3ba9ef, 0xafeddf4d, 0xc002, 0}, {0xdd3ba9ed, 0xafeddf4d, 0x4002, 0}, {0xdd3ba800, 0xafeddf4d, 0x4002, 0},
    {0x00000000, 0xafeddf00, 0x4002, 0}, {0x2168c235, 0xc90fdaa2, 0x4002, 0}, {0x2168c236, 0xc90fdaa2, 0x4002, 0}, {0x2168c234, 0xc90fdaa2, 0x4002, 0},
    {0x2168c000, 0xc90fdaa2, 0x4002, 0}, {0x00000000, 0xc90fdb00, 0x4002, 0}, {0x6595da7b, 0xe231d5f6, 0x4002, 0}, {0x6595da7c, 0xe231d5f6, 0xc002, 0},
    {0x6595da7a, 0xe231d5f6, 0x4002, 0}, {0x6595d800, 0xe231d5f6, 0x4002, 0}, {0x00000000, 0xe231d600, 0x4002, 0}, {0xa9c2f2c2, 0xfb53d14a, 0x4002, 0},
    {0xa9c2f2c3, 0xfb53d14a, 0x4002, 0}, {0xa9c2f2c1, 0xfb53d14a, 0x4002, 0}, {0xa9c2f000, 0xfb53d14a, 0x4002, 0}, {0x00000000, 0xfb53d100, 0x4002, 0},
    {0x76f80584, 0x8a3ae64f, 0x4003, 0}, {0x76f80585, 0x8a3ae64f, 0xc003, 0}, {0x76f80583, 0x8a3ae64f, 0x4003, 0}, {0x76f80800, 0x8a3ae64f, 0x4003, 0},
    {0x00000000, 0x8a3ae600, 0x4003, 0}, {0x990e91a8, 0x96cbe3f9, 0x4003, 0}, {0x990e91a9, 0x96cbe3f9, 0x4003, 0}, {0x990e91a7, 0x96cbe3f9, 0x4003, 0},
    {0x990e9000, 0x96cbe3f9, 0x4003, 0}, {0x00000000, 0x96cbe400, 0x4003, 0}, {0x437f4e58, 0xd5a0d84c, 0xc003, 0}, {0x437f5000, 0xd5a0d84c, 0x4003, 0},
    {0xaa19d7b9, 0x9d1462ce, 0x4006, 0}, {0xaa19d800, 0x9d1462ce, 0x4006, 0}, {0xee5ca93e, 0x9ea68283, 0xc006, 0}, {0xee5ca800, 0x9ea68283, 0x4006, 0},
    {0x54a04da8, 0xc4597b82, 0x4009, 0}, {0x54a05000, 0xc4597b82, 0x4009, 0}, {0x517452f5, 0x977ef618, 0xc00d, 0}, {0x51745000, 0x977ef618, 0x400d, 0},
    {0x3fa2f219, 0xbfbf8850, 0xc013, 0}, {0x3fa2f000, 0xbfbf8850, 0x4013, 0}, {0x94b89a4a, 0xbb40e663, 0xc01d, 0}, {0x94b89800, 0xbb40e663, 0x401d, 0},
    {0x2231d20f, 0xc90fdaa2, 0xc027, 0}, {0x2231d000, 0xc90fdaa2, 0x4027, 0}, {0xe857baf4, 0x87c30899, 0xc003, 0}, {0xbc1df400, 0x8102a03e, 0x4004, 0},
    {0x9699f7e9, 0xe7cbdcfa, 0x4005, 0}, {0x75fbee0a, 0x9175aab5, 0x4006, 0}, {0xfc96a673, 0x9527eefa, 0xc007, 0}, {0x08dc01dc, 0xfbb9f262, 0xc008, 0},
    {0xdf88f6fb, 0xefd83c31, 0xc009, 0}, {0xb57f7a7c, 0xc1d31289, 0xc00a, 0}, {0xc1172178, 0xc0cd23a5, 0xc00b, 0}, {0xec7573fc, 0x84495f60, 0xc00c, 0},
    {0xfb721e18, 0x91773892, 0x400d, 0}, {0xe5e4f96d, 0xf409b229, 0x400e, 0}, {0x3a2b90a5, 0x95351514, 0xc00f, 0}, {0x97a9a418, 0xc638da7e, 0xc010, 0},
    {0x95b07a61, 0xd154a98c, 0xc011, 0}, {0x782080ca, 0xcc4081ce, 0xc012, 0}, {0xe0618339, 0xac8fc076, 0xc013, 0}, {0xe9d0923b, 0x980d04d8, 0xc014, 0},
    {0x5753c259, 0xeb743932, 0x4015, 0}, {0xd203a5c3, 0xc6c368bd, 0x4016, 0}, {0x4ec954b9, 0x8237163b, 0x4017, 0}, {0x8c4828f1, 0x87f68aee, 0xc018, 0},
    {0xb65995b1, 0x8f4d568c, 0x4019, 0}, {0x96ca1e25, 0xc000b106, 0x401a, 0}, {0x08eab3e5, 0xc80f8742, 0x401b, 0}, {0x5ff7310a, 0xbb8bed55, 0xc01c, 0},
    {0x3df57a4d, 0xaabb0f75, 0x401d, 0}, {0x5e8d1634, 0xca776166, 0x401e, 0}, {0x673a3425, 0x9415e8f6, 0x401f, 0}, {0x2b6bd872, 0xc47ca65f, 0x4020, 0},
    {0x6fc27297, 0x954d7b1d, 0x4021, 0}, {0x7abaa48d, 0xd0e980e8, 0x4022, 0}, {0xd5651ee6, 0xd7c6745d, 0xc023, 0}, {0xdb518efe, 0xb01598c0, 0x4024, 0},
    {0x7efb33b6, 0xf04e64c1, 0xc025, 0}, {0x0c2aef0a, 0x9064b098, 0xc026, 0}, {0xe611c404, 0xdeac5bff, 0x4027, 0}, {0xa30b8a11, 0x9edfd80d, 0x4028, 0},
    {0xf896c2f8, 0x835479fb, 0xc029, 0}, {0xd3537f7e, 0xc8a13f9d, 0xc02a, 0}, {0xb7442c91, 0xc8121b13, 0x402b, 0}, {0x4f109636, 0xa2d0fc5c, 0xc02c, 0},
    {0x2170da94, 0x8992c830, 0xc02d, 0}, {0x19805053, 0xc7d46cd7, 0x402e, 0}, {0xa2ee24b7, 0xfa10d657, 0x402f, 0}, {0x0a7527cf, 0xf9261665, 0x4030, 0},
    {0x72ddc9d2, 0xfda001ff, 0x4031, 0}, {0xadf9ff63, 0xf178ee18, 0x4032, 0}, {0x4cde416a, 0xf3898209, 0x4033, 0}, {0xf601b14b, 0x8a12c9fc, 0xc034, 0},
};
static const sy_x80 sy_in_f2xm1[256] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0x00000000, 0x0000, 0}, {0x00000001, 0x00000000, 0x8000, 0},
    {0xffffffff, 0x7fffffff, 0x0000, 0}, {0x00000000, 0x80000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0xffffffff, 0xffffffff, 0x7ffe, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0xffffffff, 0xffffffff, 0xffff, 0},
    {0x00000005, 0xa0000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xffff, 0}, {0x00000000, 0x40000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x7fff, 0},
    {0x00000000, 0x40000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0xbffe, 0}, {0xffffffff, 0xffffffff, 0x3ffe, 0}, {0xffffffff, 0xffffffff, 0xbffe, 0}, {0x00000000, 0x80000000, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0xbffd, 0}, {0x00000000, 0xc0000000, 0x3ffe, 0}, {0x00000000, 0xc0000000, 0xbffe, 0}, {0x00000000, 0x80000000, 0x3f9b, 0},
    {0xcecf8806, 0xa2673604, 0xbf9b, 0}, {0x00000000, 0x80000000, 0x3faf, 0}, {0x4f08b200, 0xbd125d2c, 0xbfaf, 0}, {0xa77a079a, 0x9e962a9d, 0x3fb9, 0},
    {0x0c406257, 0xb24dec0a, 0xbfb9, 0}, {0x00000000, 0x80000000, 0x3fbb, 0}, {0x689b0a6b, 0xcdd5439a, 0xbfbb, 0}, {0x9d4e7bfe, 0xfef3c7c0, 0xbfbc, 0},
    {0xb16efe24, 0xe4d93171, 0xbfbc, 0}, {0xc8cd0044, 0xab346ca0, 0x3fbd, 0}, {0x84ab54d8, 0xe7be1c86, 0xbfbd, 0}, {0x00000000, 0x80000000, 0xbfbe, 0},
    {0x87151dfc, 0xa8a9f314, 0xbfbe, 0}, {0x00000000, 0x80000000, 0x3fbf, 0}, {0x360dce3f, 0xc705611b, 0xbfbf, 0}, {0x58963bd6, 0xffb1098d, 0xbfc0, 0},
    {0xf545ce81, 0xa2419b33, 0xbfc0, 0}, {0x64d6130c, 0xa86fb9e1, 0x3fc1, 0}, {0x5539aa37, 0xba0a2dde, 0xbfc1, 0}, {0x00000000, 0x80000000, 0x3fc3, 0},
    {0x47d8b0b1, 0x91691e9e, 0xbfc3, 0}, {0x78af47c2, 0xa721a3f5, 0x3fcd, 0}, {0xef6e9f41, 0x8c310e83, 0xbfcd, 0}, {0x00000000, 0x80000000, 0x3fd7, 0},
    {0x0e0a2b28, 0xa7e98f4b, 0xbfd7, 0}, {0xc7a91228, 0xee712f08, 0xbfdc, 0}, {0xe0eab8bc, 0x90035808, 0xbfdc, 0}, {0x35e4cd67, 0xc3ecaa3c, 0x3fdd, 0},
    {0x5982d13b, 0xb1641a3a, 0xbfdd, 0}, {0x00000000, 0x80000000, 0xbfde, 0}, {0x841bcf23, 0xf05d465c, 0xbfde, 0}, {0x00000000, 0x80000000, 0x3fdf, 0},
    {0x4ddcea8f, 0xbea519b8, 0xbfdf, 0}, {0xb7176b9e, 0xb17bce41, 0xbfe0, 0}, {0x07f432e1, 0xc6816ae6, 0xbfe0, 0}, {0x4d48931c, 0xd345d4f9, 0x3fe1, 0},
    {0xd6ecf81d, 0x88a0e0ec, 0xbfe1, 0}, {0x00000000, 0x80000000, 0xbfe6, 0}, {0x21e19993, 0x93b97ff5, 0xbfe6, 0}, {0x00000000, 0x80000000, 0x3fe7, 0},
    {0xe5be8bc0, 0xc3e18e42, 0xbfe7, 0}, {0x00000000, 0x80000000, 0x3feb, 0}, {0x599f7469, 0xd552e9e1, 0xbfeb, 0}, {0x00000000, 0x80000000, 0x3fef, 0},
    {0xca3a8762, 0xd1fcf536, 0xbfef, 0}, {0x00000000, 0x80000000, 0x3ff3, 0}, {0x555c8476, 0x9f105a00, 0xbff3, 0}, {0x515076c8, 0xa49ffbd1, 0xbff4, 0},
    {0x0141ae07, 0xe17b43a2, 0xbff4, 0}, {0x5dffbf48, 0xeb33ded1, 0x3ff5, 0}, {0xdd5cd103, 0x82479906, 0xbff5, 0}, {0xed417275, 0x94b761ec, 0xbff8, 0},
    {0x8a21d649, 0xf80cc61a, 0x3ff7, 0}, {0x7eb8807b, 0x96995ede, 0xbffb, 0}, {0x8084fcea, 0xfa2debd7, 0xbff7, 0}, {0x73f86dc8, 0xd6c16143, 0x3ffb, 0},
    {0x82daedd8, 0xb3af60cb, 0xbff7, 0}, {0xc1e06b17, 0xcbb04ae7, 0xbffe, 0}, {0xcc91ac85, 0xaa7d9f44, 0x3ffd, 0}, {0x3854ef7c, 0x8a09750c, 0x3ff6, 0},
    {0xb77408e5, 0xd2413563, 0xbffe, 0}, {0xf6aebcc7, 0xa1f6edb9, 0x3ff7, 0}, {0xb477208e, 0xf9233b1e, 0x3ffe, 0}, {0x5e20a6cc, 0x93ebe25d, 0xbffb, 0},
    {0xae753637, 0xdf790c07, 0xbff7, 0}, {0xde46942b, 0xce00b27a, 0xbffd, 0}, {0x2da009b0, 0xdaec2f82, 0x3ffc, 0}, {0x0c5c6a8d, 0xedcbc490, 0x3ff6, 0},
    {0x09734042, 0xb74ae196, 0xbffa, 0}, {0x8fb6d9a4, 0xcf1cf0a2, 0xbffc, 0}, {0xc4d18b1c, 0xf5cbf861, 0x3ffa, 0}, {0xbb63c692, 0x99b389cf, 0xbffe, 0},
    {0x1403a70c, 0xdf7f061a, 0x3ffc, 0}, {0xe77a6480, 0xc59059b7, 0xbff9, 0}, {0x59120fb1, 0xf735e135, 0x3ff7, 0}, {0x48d0f26f, 0xca238adb, 0xbffb, 0},
    {0x0378d768, 0xcc1111b7, 0x3ffe, 0}, {0xe5976cef, 0xf94fc858, 0x3ffc, 0}, {0xa9913764, 0xa92ade07, 0xbff6, 0}, {0xf9c83004, 0xc3379f1e, 0xbffa, 0},
    {0xedcdd666, 0xb4c5776c, 0x3ffb, 0}, {0x894184d8, 0xceff1905, 0xbff8, 0}, {0x014e6bf5, 0x8d57e739, 0xbffd, 0}, {0x72ca7297, 0xa8e76d12, 0x3ff8, 0},
    {0x9b5ffc14, 0x96278386, 0x3ff9, 0}, {0x71737312, 0xf630b77b, 0x3ff8, 0}, {0x97f0859f, 0xf17b579f, 0xbff9, 0}, {0xdc385407, 0xed920662, 0x3ffa, 0},
    {0x8fb3a2c3, 0xb5774d3f, 0x3ff7, 0}, {0x59810632, 0xc339503b, 0x3ff7, 0}, {0x0f62aeae, 0xdd2fb06d, 0x3ffa, 0}, {0x8d4b80b9, 0x9ddde59e, 0x3ffa, 0},
    {0x0797cd9b, 0xa8fac98a, 0x3ffa, 0}, {0x796ce40e, 0xe2ae98e2, 0x3ffb, 0}, {0x75907934, 0xc23977ba, 0x3ffd, 0}, {0x188deada, 0xc4d20ffc, 0x3ffa, 0},
    {0xb953161e, 0xf86d8ebe, 0xbff6, 0}, {0x693fb8f8, 0x8e031944, 0x3ff6, 0}, {0x593ceaa1, 0xb3619496, 0x3ffe, 0}, {0xb3585cab, 0xbb512d77, 0x3ff6, 0},
    {0xb2441007, 0x9a14205b, 0x3ff8, 0}, {0xeb39250d, 0xd53b2044, 0xbffd, 0}, {0x8cad6bb7, 0xc30675c0, 0x3ff6, 0}, {0x413460b5, 0xd4ef6872, 0x3ffd, 0},
    {0x025e2cbb, 0xecacee63, 0x3ffa, 0}, {0x67f06320, 0xbaa7da71, 0x3ffc, 0}, {0x7a86f3ac, 0xe60a2ef9, 0x3ff6, 0}, {0x596c9ea8, 0xb3c6bfe8, 0x3ff8, 0},
    {0x7dd736a2, 0xccfda6a3, 0xbffa, 0}, {0x68446f1e, 0xe6f39fed, 0x3ff9, 0}, {0x70026b15, 0xc00b835b, 0xbff7, 0}, {0xe9952e69, 0xd2f671ec, 0xbff8, 0},
    {0xf411861d, 0x9d088687, 0x3ff7, 0}, {0x7fbde9e7, 0xaf37014b, 0x3ff9, 0}, {0x97ca8678, 0xfad35378, 0x3ff6, 0}, {0x0a3dd8c9, 0xb2b73929, 0xbff6, 0},
    {0x328bc4bd, 0xbc0acfca, 0x3ff7, 0}, {0x5a5b1246, 0xc1067479, 0xbff6, 0}, {0x20dbe72c, 0x8669904a, 0x3ffb, 0}, {0x157e2620, 0x80208bae, 0xbff8, 0},
    {0x083fe670, 0x80bf624e, 0xbffe, 0}, {0x3c645998, 0xf292a2d7, 0xbff6, 0}, {0x0a03afd4, 0xbdc8bc6c, 0x3ffb, 0}, {0x5644c4ee, 0x94c25c57, 0x3ffe, 0},
    {0xf15efdd4, 0xfb6735f4, 0xbff6, 0}, {0x0985afed, 0xbb19b91c, 0x3ffa, 0}, {0xf3fbeed6, 0xd160567c, 0x3ffb, 0}, {0xe889e6d2, 0x936c37da, 0x3ffe, 0},
    {0x8e99d635, 0xe71ffbb9, 0xbff9, 0}, {0x20ab4eb7, 0xda047912, 0xbffe, 0}, {0x5794cf8d, 0xffd523b9, 0x3ffa, 0}, {0x3815af08, 0x85fefe3b, 0x3ffe, 0},
    {0xbb8d5431, 0x96471fbe, 0x3ffc, 0}, {0xcd2b5929, 0x82774e88, 0xbffc, 0}, {0xf3ade01e, 0xf2a06942, 0xbffe, 0}, {0x8821d522, 0xb3129453, 0x3ffe, 0},
    {0xe2a14154, 0xbe226a9f, 0x3ff8, 0}, {0x75279e8f, 0xe5b20d10, 0xbff8, 0}, {0x6a8ab0e7, 0xbf6db418, 0xbffc, 0}, {0x5339aeb9, 0xa8063a51, 0x3ff7, 0},
    {0x04084e59, 0xb8f9267b, 0xbffc, 0}, {0x405839cf, 0xa89f955f, 0x3ffc, 0}, {0x1ce76788, 0xfb6b008e, 0xbff7, 0}, {0x06da0b17, 0xdfafaf4e, 0xbff9, 0},
    {0x8e3b198c, 0xd5e836e0, 0xbffb, 0}, {0xbec2e0a6, 0xebf02d74, 0xbffa, 0}, {0x52305472, 0xa59d9c42, 0x3ff7, 0}, {0x30093cb3, 0xb0b040bb, 0xbffb, 0},
    {0x0deffaa7, 0xd2bca51c, 0xbffd, 0}, {0xee42fb65, 0xdad03340, 0xbffe, 0}, {0x2cdf628c, 0xe2a07978, 0x3ffc, 0}, {0x3b66e191, 0xc7681c21, 0x3ffb, 0},
    {0x69e7d802, 0x984c11d3, 0x3ffc, 0}, {0x61d4f674, 0x97903ce8, 0xbff8, 0}, {0xfead5ae1, 0xe048eedf, 0xbffb, 0}, {0xd0501136, 0xc4e30f77, 0xbff7, 0},
    {0xaa501b68, 0xeb46ae4a, 0x3ffc, 0}, {0x49d47aaa, 0x938dc9d3, 0x3ff9, 0}, {0x0a0020cd, 0x8ecb1e59, 0x3ff8, 0}, {0x86cb7837, 0xa16ca9fa, 0xbffd, 0},
    {0xedd9da72, 0xf34ae964, 0xbff7, 0}, {0x3172e413, 0xf7436019, 0x3ff9, 0}, {0x589d9810, 0xbe15cc5c, 0xbff9, 0}, {0x246d54db, 0x82a7d286, 0x3ffc, 0},
    {0x36bce41c, 0x9840dbe2, 0x3ff7, 0}, {0xa346699c, 0xc4ac090c, 0xbff9, 0}, {0xcbf17cc0, 0x8f901592, 0xbff6, 0}, {0x8047fb2f, 0xff76558c, 0xbffb, 0},
    {0x37504712, 0xab29a742, 0xbff9, 0}, {0x5da2378c, 0x8e30e4dc, 0xbff7, 0}, {0xce6f3cd5, 0xa15bcb25, 0xbff9, 0}, {0xd3464594, 0xf9662253, 0x3ff9, 0},
    {0x96235656, 0xb1126edf, 0xbffa, 0}, {0x960dcc8e, 0x88be195d, 0xbff6, 0}, {0x0372bcc5, 0xa686bacf, 0x3ffa, 0}, {0x94e4d789, 0xafddd606, 0x3ffe, 0},
    {0x18360106, 0xdc67e39c, 0xbff7, 0}, {0xb7403512, 0xb6407635, 0x3ff9, 0}, {0xe36f9301, 0xd202365f, 0xbffa, 0}, {0xb94b90a8, 0x8494fb27, 0xbff8, 0},
    {0xc5fd7a3c, 0xf9596517, 0xbff9, 0}, {0x628763b4, 0xb1f66031, 0x3ffe, 0}, {0x8d13b238, 0xfa09dea0, 0x3ffb, 0}, {0x05583d76, 0xd5dbe2ba, 0x3ffe, 0},
    {0xf5a4ad32, 0xcc1f2c52, 0x3ffb, 0}, {0x4ad2bcca, 0xcdff0984, 0x3ff6, 0}, {0x19e20453, 0xbb169a1a, 0xbffa, 0}, {0xe76fe879, 0xe342b1d3, 0xbffe, 0},
    {0xde26510f, 0xc60d8390, 0x3ffc, 0}, {0x83705e15, 0xdf1b9668, 0xbff8, 0}, {0x9ab54a88, 0xceab2022, 0x3ff6, 0}, {0x00000001, 0x80000000, 0x3fff, 0},
    {0x00000001, 0x80000000, 0xbfff, 0}, {0x00000000, 0xc0000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x4000, 0},
    {0x00000000, 0x80000000, 0xc000, 0}, {0x00000000, 0xa0000000, 0x4002, 0}, {0x00000000, 0xa0000000, 0xc002, 0}, {0x00000000, 0xc8000000, 0x4005, 0},
    {0x00000000, 0x80000000, 0x403e, 0}, {0x00000000, 0x80000000, 0xc03e, 0}, {0x00000000, 0x80000000, 0x4045, 0}, {0xf9de6484, 0xb504f333, 0x3fff, 0},
    {0xf9de6484, 0xb504f333, 0xbfff, 0}, {0xec421da7, 0xedc6d512, 0x3ffe, 0}, {0xca21a26b, 0xf4c91cd9, 0xbffe, 0}, {0x5aa92ea7, 0xc6f6d76d, 0xbffc, 0},
    {0x31bc39b7, 0xed2e7527, 0xbffd, 0}, {0x13812719, 0x88027470, 0xbffe, 0}, {0xdccf3c5a, 0x85a477a2, 0xbffe, 0}, {0x83d6d619, 0xa76b6e79, 0xbffe, 0},
    {0x9091c02b, 0xcc51b000, 0xbffe, 0}, {0x63542684, 0xf325f15b, 0x3ffc, 0}, {0xcb86a070, 0xc1d0632e, 0xbffc, 0}, {0xd3d86dce, 0xe1ca74cb, 0xbffd, 0},
    {0x56d39da9, 0x98918a7d, 0x3ffc, 0}, {0x48dc930b, 0x824ccf71, 0xbffc, 0}, {0x9023a1bd, 0xdef8943a, 0x3ffd, 0}, {0x7813a16a, 0xac3b4bb9, 0xbffc, 0},
    {0x6c63232a, 0xeeb238cd, 0xbffc, 0}, {0x3799aff3, 0xea048c1e, 0x3ffd, 0}, {0xee966f82, 0x9e1cbc9a, 0xbffe, 0}, {0xc7640999, 0x9527459d, 0xbffc, 0},
    {0xb72b4804, 0xa044c0dc, 0xbffe, 0}, {0xdc6f955e, 0xdc7eaf4a, 0x3ffe, 0}, {0x4f169f37, 0xe4cb77d6, 0x3ffd, 0}, {0xee01aaad, 0xae73c263, 0x3ffd, 0},
};
static const sy_x80 sy_in_atan[512] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0xa95df707, 0xf8d26853, 0xc009, 0}, {0xbb44d3e5, 0xcb03c1f8, 0x4009, 0}, {0xc3b9f68c, 0xf8365c10, 0xbffe, 0}, {0x24d64206, 0xcd0261e5, 0x3fff, 0},
    {0x6ccf888d, 0xd50f3d38, 0x3ff3, 0}, {0x0840f9a2, 0xdf58ac25, 0x3ff3, 0}, {0xc4dec768, 0x9d672712, 0xc00a, 0}, {0x6d1c1ee8, 0xca8837f8, 0xc00d, 0},
    {0x5eecaac4, 0xd3f393b8, 0x400f, 0}, {0x46946d39, 0xde51c893, 0x4014, 0}, {0x5002609f, 0xaf674833, 0x4016, 0}, {0xddc927db, 0xb11a6b91, 0xc012, 0},
    {0xc3490424, 0xdf431e1a, 0xbff9, 0}, {0x0374dc29, 0xa542bdf8, 0x3fff, 0}, {0x05286ceb, 0xb4469107, 0x4002, 0}, {0xa2313e63, 0x8b9026a4, 0xc000, 0},
    {0x76229c5e, 0xcbd44831, 0x3ff8, 0}, {0x3d503454, 0xe146ae00, 0x3ff5, 0}, {0xae5da5b3, 0xda1fd609, 0xbff4, 0}, {0x3ae2d5d7, 0x9d8b301b, 0xbff1, 0},
    {0x23329e04, 0xa8bcd50e, 0xc012, 0}, {0x87beeb77, 0x827c7c82, 0xc014, 0}, {0x18608de2, 0xe3298204, 0x400c, 0}, {0x7288f45c, 0x926ae712, 0xc00b, 0},
    {0x180b5105, 0xa886d1d7, 0xbff4, 0}, {0x7d926d30, 0x9d870dd1, 0x3ff4, 0}, {0x0bb3dce9, 0xd31a6bce, 0xc009, 0}, {0xa9f07dd8, 0xdbfb8dd0, 0x400c, 0},
    {0x3c6f5cfd, 0xf72f8625, 0x4010, 0}, {0xcb774be5, 0xc888a0cc, 0x400f, 0}, {0xe0c48c52, 0xfcf8054a, 0xbffd, 0}, {0xa8aeed88, 0xc0cf5e9b, 0xbffd, 0},
    {0x123f5158, 0xa5d06e54, 0xbfec, 0}, {0xd174d592, 0x884409bc, 0xbfef, 0}, {0x3cd20604, 0xba64cf32, 0x4010, 0}, {0x429294a4, 0xc22c80cd, 0xc010, 0},
    {0x20eb9d13, 0x99fb9e74, 0xc002, 0}, {0x0324d750, 0xb61e6193, 0xbffe, 0}, {0x75093313, 0x868ba483, 0xc001, 0}, {0x14c43719, 0x91df0722, 0x4000, 0},
    {0x7b65c567, 0xc4aa3160, 0xc010, 0}, {0x9653b24b, 0x87adc0dd, 0xc00a, 0}, {0xacb562dc, 0xf681ccc9, 0xc00c, 0}, {0x2e94a442, 0xcbecaf5f, 0x400f, 0},
    {0x88cb83a0, 0xfd1135ec, 0xbff5, 0}, {0x42fda551, 0xdcbd8ea4, 0x3ff5, 0}, {0x04456699, 0xb4b78ba2, 0x4001, 0}, {0xc7e98010, 0x939038b1, 0x3ffe, 0},
    {0x1cf2c6c5, 0x8d3c1b29, 0xc00b, 0}, {0xb5d3d340, 0xe16560c1, 0xc00a, 0}, {0x3bad286f, 0xebff4c1b, 0xbff2, 0}, {0x7b1bb6ba, 0xfa760605, 0x3ff1, 0},
    {0x0fae1e2c, 0xf75633ed, 0xc000, 0}, {0x5b27b6ec, 0xf73d27c6, 0xc004, 0}, {0x8f3f3efb, 0xb7e5369a, 0xc000, 0}, {0xd44b7520, 0xf2da1337, 0x4002, 0},
    {0x86c54f86, 0xf5c839da, 0x4013, 0}, {0x3b092e57, 0xa9423abc, 0xc00f, 0}, {0xce10a10b, 0x955234af, 0x3ff6, 0}, {0xd24d500b, 0x82e7499c, 0x3ff9, 0},
    {0x9e95783d, 0xe8982cb6, 0xbfff, 0}, {0xb6e7613b, 0x90dc1883, 0x4005, 0}, {0x2ce83c73, 0xef6f2c91, 0xc003, 0}, {0xe7e6d07e, 0xb1d9b354, 0xc002, 0},
    {0x3f3d8b32, 0xda25384a, 0xc005, 0}, {0xf097139f, 0x8cfbd7ef, 0x4002, 0}, {0x6660f490, 0x848a2993, 0x3ffc, 0}, {0x58bf9af5, 0xe8a4c030, 0xc001, 0},
    {0xdc46ef9f, 0xcfad2a7d, 0xc00a, 0}, {0x5185483c, 0xa05ab4f1, 0xc009, 0}, {0xda7ccaca, 0xc9143725, 0x3fed, 0}, {0xd561889d, 0xcf2ebb4c, 0x3ff2, 0},
    {0xd03b896c, 0xc537ea3b, 0x3ffb, 0}, {0x31c8f761, 0x8f802d3e, 0x3ffa, 0}, {0xb66f1bff, 0xf6aec8d9, 0x3ffa, 0}, {0x7fffe062, 0xb2b2d5ef, 0x3ff6, 0},
    {0x1f87506e, 0xbb7cb1bf, 0x3ff3, 0}, {0xac8bb2d0, 0x9a5266d7, 0xbff2, 0}, {0x278f2c42, 0xa523cad7, 0xbff8, 0}, {0x3da93a69, 0xdcbdc798, 0xbff7, 0},
    {0xbf6c3f1b, 0x807cc074, 0x4002, 0}, {0x9d8382f1, 0xf5823632, 0xbfff, 0}, {0x2966d281, 0xa307b743, 0x4001, 0}, {0xa0e79671, 0xe8d59228, 0xc005, 0},
    {0x174e9615, 0x8c21959c, 0xbff8, 0}, {0xd432822b, 0xc058c7ee, 0x3ff7, 0}, {0x829a19f6, 0xf98a3f04, 0x4002, 0}, {0x10fb4105, 0xd4773760, 0xc003, 0},
    {0x8bf08e39, 0xaff35006, 0xc001, 0}, {0xe668323f, 0xf012fac0, 0xbfff, 0}, {0x4578745c, 0xa8c2a1d2, 0x3ff6, 0}, {0x5b34f8cf, 0xbe353ad9, 0xbffc, 0},
    {0x5ea446d2, 0xffcae669, 0x3ff5, 0}, {0xd34b615b, 0xf162a5f8, 0x3ff2, 0}, {0x1edcf269, 0xf3eb0e0c, 0x3ff3, 0}, {0xd6b07dc8, 0xd59a44cc, 0xbff1, 0},
    {0x90637d60, 0xd75dd439, 0xc002, 0}, {0x0c224f89, 0xc83743f5, 0xc005, 0}, {0x2d27aff0, 0xd44996a5, 0x4001, 0}, {0x6665591e, 0xbd7ef69f, 0x3ffd, 0},
    {0x23988001, 0xb4a13883, 0xc004, 0}, {0xd131b1f1, 0xee14d318, 0xc003, 0}, {0xf973a06d, 0xa0f3a96d, 0x3ffb, 0}, {0xcae5f9e3, 0xc9cd1eda, 0xbffe, 0},
    {0x3b860632, 0x92a245ee, 0xbfed, 0}, {0xee148e2f, 0xf4b11265, 0x3fed, 0}, {0x5ef9eb56, 0xd9140bb3, 0x3ff2, 0}, {0xb4481e50, 0xa2bc6692, 0x3fef, 0},
    {0x01332899, 0xe881c43b, 0x4000, 0}, {0xc013672a, 0xfc13cffa, 0x3ffc, 0}, {0xbf4bce2a, 0xf8f23fab, 0x400e, 0}, {0x556e7bc7, 0xace1b909, 0x4010, 0},
    {0x06c06d85, 0xfb27854c, 0x4005, 0}, {0xb5f523f1, 0x9ff3f077, 0xc001, 0}, {0xc7c0f17b, 0xb12b276e, 0x400c, 0}, {0x170d977f, 0x86004e4e, 0xc00d, 0},
    {0x68bc217f, 0x8535ab41, 0x3ffa, 0}, {0x28d928c0, 0xb53c2a6b, 0xbffa, 0}, {0x85616811, 0x9e8ae49e, 0x3ff7, 0}, {0xe60ee761, 0x9805e8b4, 0xbff7, 0},
    {0xcc4998f5, 0xa2c0fca9, 0x4009, 0}, {0xf0656108, 0xa904d7a7, 0x4006, 0}, {0xd6776b9e, 0xd048dfb5, 0xbff3, 0}, {0xe5a64a2e, 0xa4c48ea8, 0x3ff5, 0},
    {0xbbc0db9f, 0xb37c2f05, 0x3ff5, 0}, {0x24258309, 0xc7668645, 0xbffa, 0}, {0x6910b579, 0xcb09f308, 0xc00f, 0}, {0x247ab6a8, 0xc3f79ad9, 0xc010, 0},
    {0xe866ec7b, 0xb08b310e, 0x3fb7, 0}, {0xaf51fb52, 0xd341477a, 0xbfff, 0}, {0xa456206d, 0xdbe6786d, 0x3fba, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x7a3bbc62, 0xdbbf8d78, 0x3fbd, 0}, {0xf1996ec4, 0xd8e7e9ec, 0xbfff, 0}, {0x56aeeee9, 0xeff09934, 0x3fc0, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x9fc21730, 0x853e521a, 0x3fc3, 0}, {0xfa9e60d2, 0x9e225a96, 0x3fff, 0}, {0x2b1ff6db, 0xb0c6e4da, 0x3fc6, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xec6dcac6, 0xd1676a39, 0x3fc9, 0}, {0x67ab61d3, 0xf2abb2a6, 0xbfff, 0}, {0x37987d06, 0xb9bf4205, 0x3fcc, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xbdbb830b, 0x828d230d, 0x3fcf, 0}, {0x4b432bdb, 0xf9f468b9, 0x3fff, 0}, {0x3d61fba7, 0xbd5bf0e1, 0x3fd2, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xfcbb8d3b, 0xbe46e3ec, 0x3fd5, 0}, {0x6ced9c75, 0xcacf28d1, 0x3fff, 0}, {0x64505e13, 0xf75631a2, 0x3fd8, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x975a3cb0, 0x9f150e1c, 0x3fdb, 0}, {0x3c639268, 0xa6c0f592, 0x3fff, 0}, {0x65eba5d8, 0x92303dd3, 0x3fde, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x982b92ac, 0x95777234, 0x3fe1, 0}, {0xaa3ddcce, 0x80403167, 0xbfff, 0}, {0x4733175d, 0xf3e9d269, 0x3fe4, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x4f487154, 0xf1665c0c, 0x3fe7, 0}, {0x3576abc7, 0xedb7574e, 0x3fff, 0}, {0x77de95d3, 0xd497f49a, 0x3fea, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x70445348, 0x966be79d, 0x3fed, 0}, {0x38028625, 0x974c9829, 0xbfff, 0}, {0x16a75742, 0xc5a47f7b, 0x3ff0, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x0cad3ab1, 0x88e56045, 0x3ff3, 0}, {0xc7d29c30, 0xfc5fe626, 0xbfff, 0}, {0x9d4224e4, 0xe5462051, 0x3ff6, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x1649273b, 0xdb71deba, 0x3ff9, 0}, {0x75fd6f8e, 0x993ed382, 0x3fff, 0}, {0xb007ced2, 0x8fedf452, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x4f205abc, 0xeb93c3e9, 0x3fff, 0}, {0x6bdcbcfd, 0xe3fda4bb, 0xbfff, 0}, {0xd03c6f7e, 0xde8dd1eb, 0x4002, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xfcc96af1, 0x8bf58ac1, 0x4005, 0}, {0x5ac7f255, 0x95276637, 0x3fff, 0}, {0x5f575dd4, 0xb7111bb5, 0x4008, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x80471c1f, 0xbc6cd54c, 0x400b, 0}, {0x7a3a0d77, 0x87331aa6, 0xbfff, 0}, {0xde7b5722, 0xa1c21401, 0x400e, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x8452b8eb, 0xb10d5e60, 0x4011, 0}, {0x3ba4ef8e, 0x9f24d192, 0xbfff, 0}, {0x0b4b7844, 0xf64138a4, 0x4014, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x5de758cb, 0x96f6ea1a, 0x4017, 0}, {0x17e44259, 0xca7e8fab, 0xbfff, 0}, {0x9da86b59, 0xe3cfc50d, 0x401a, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0xae7d1ce5, 0xed34f6b5, 0x401d, 0}, {0xd79082a5, 0x86420f07, 0xbfff, 0}, {0x69904bb5, 0xfa5ecaaa, 0x4020, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x01bc2b00, 0xd1f21a88, 0x4023, 0}, {0x1d698b2a, 0xb0b0fae5, 0x3fff, 0}, {0x45ef9030, 0xd190837e, 0x4026, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x7bca08da, 0xb4ba3fc1, 0x4029, 0}, {0x58225bca, 0xd71e1394, 0xbfff, 0}, {0x667a7596, 0xb83c4bef, 0x402c, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xe6fcbd60, 0xaa4a045e, 0x402f, 0}, {0x83eaf4e3, 0xd64b8d78, 0xbfff, 0}, {0x68c6e545, 0xc340341e, 0x4032, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x5852408b, 0x815d116c, 0x4035, 0}, {0x7e5970c2, 0xf25567ec, 0xbfff, 0}, {0xd16886ff, 0xddaf04b5, 0x4038, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x4c44f1cd, 0xc4bf02fb, 0x403b, 0}, {0x486219a2, 0x890edc35, 0xbfff, 0}, {0x1dafd5c8, 0xbd4dc2fe, 0x403e, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x9876b57e, 0xa0e8bc3e, 0x4041, 0}, {0x96c13d9c, 0xb001f240, 0x3fff, 0}, {0x7e572ee0, 0xe8997d26, 0x4044, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0xc46f5aad, 0xd5b35154, 0x3fff, 0}, {0xc46f5aad, 0xd5b35154, 0x3fff, 0}, {0xa129b4b5, 0xe7bcc001, 0x3fff, 0}, {0xa129b4b9, 0xe7bcc001, 0x3fff, 0},
    {0xab6277a4, 0xe3335168, 0x3fff, 0}, {0xab6277c4, 0xe3335168, 0x3fff, 0}, {0xfeb03029, 0xec790141, 0x3fff, 0}, {0xfeb030e9, 0xec790141, 0x3fff, 0},
    {0x45909195, 0xc86b7df1, 0x3fff, 0}, {0x45909595, 0xc86b7df1, 0x3fff, 0}, {0x851acdef, 0xd80bc726, 0x3fff, 0}, {0x851ae1ef, 0xd80bc726, 0x3fff, 0},
    {0xdafb1a72, 0x831fbc16, 0x3fff, 0}, {0xdafb7a72, 0x831fbc16, 0x3fff, 0}, {0x03210b03, 0xaa432c80, 0x3fff, 0}, {0x0322cb03, 0xaa432c80, 0x3fff, 0},
    {0x84d97529, 0xe5320751, 0x3fff, 0}, {0x84e17529, 0xe5320751, 0x3fff, 0}, {0x5045ad71, 0xf2555100, 0x3fff, 0}, {0x5069ad71, 0xf2555100, 0x3fff, 0},
    {0x8b3e07a0, 0xf12a6faa, 0x3fff, 0}, {0x8bde07a0, 0xf12a6faa, 0x3fff, 0}, {0x29918ab6, 0xc63808bf, 0x3fff, 0}, {0x2c518ab6, 0xc63808bf, 0x3fff, 0},
    {0x7ba5c976, 0xfe8091c8, 0x3fff, 0}, {0x87a5c976, 0xfe8091c8, 0x3fff, 0}, {0x9802361a, 0xcdcfbcab, 0x3fff, 0}, {0xcc02361a, 0xcdcfbcab, 0x3fff, 0},
    {0x04525f88, 0xc0b2614f, 0x3fff, 0}, {0xe4525f88, 0xc0b2614f, 0x3fff, 0}, {0x4345215f, 0xbcc272b1, 0x3fff, 0}, {0x0345215f, 0xbcc272b5, 0x3fff, 0},
    {0xc2b46e23, 0xefa26a73, 0x3fff, 0}, {0xc2b46e23, 0xefa26a83, 0x3fff, 0}, {0x14661d44, 0xe80f42b7, 0x3fff, 0}, {0x14661d44, 0xe80f42fb, 0x3fff, 0},
    {0x13ec8d0e, 0xe51428a2, 0x3fff, 0}, {0x13ec8d0e, 0xe51429c2, 0x3fff, 0}, {0x01fafb2d, 0xf49e3eda, 0x3fff, 0}, {0x01fafb2d, 0xf49e439a, 0x3fff, 0},
    {0xa1e33d77, 0xa514a739, 0x3fff, 0}, {0xa1e33d77, 0xa514bb39, 0x3fff, 0}, {0x1a6ddf23, 0x8f8ef42b, 0x3fff, 0}, {0x1a6ddf23, 0x8f8f482b, 0x3fff, 0},
    {0xf7638ab2, 0xe7a8f3b7, 0x3fff, 0}, {0xf7638ab2, 0xe7aa53b7, 0x3fff, 0}, {0x3432d5c4, 0xed4fedba, 0x3fff, 0}, {0x3432d5c4, 0xed55adba, 0x3fff, 0},
    {0x8385825c, 0xee3f54df, 0x3fff, 0}, {0x8385825c, 0xee5754df, 0x3fff, 0}, {0xfeb1dcd1, 0x91199342, 0x3fff, 0}, {0xfeb1dcd1, 0x917d9342, 0x3fff, 0},
    {0xd10705b8, 0xcbf49c5c, 0x3fff, 0}, {0xd10705b8, 0xcd949c5c, 0x3fff, 0}, {0x5d083ed4, 0xe077d2a7, 0x3fff, 0}, {0x5d083ed4, 0xe737d2a7, 0x3fff, 0},
    {0x7a8a6076, 0xdf1aa28b, 0x3fff, 0}, {0x7a8a6076, 0xfb1aa28b, 0x3fff, 0}, {0x88fdc006, 0xc7b4ec72, 0x3fff, 0}, {0xffffffff, 0xffffffff, 0x3fff, 0},
    {0x01ba8cc9, 0x89d35983, 0x3fff, 0}, {0x01ba8ce7, 0x89d35983, 0x3fff, 0}, {0x35cd0c9a, 0xe5ac7a43, 0x3fff, 0}, {0x35cd0d16, 0xe5ac7a43, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3ffa, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xc0000000, 0x3ffb, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xa0000000, 0x3ffc, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xc0000000, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xe0000000, 0x3ffc, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x90000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xa0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xb0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xc0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xd0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xe0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xf0000000, 0x3ffd, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x88000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x90000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x98000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xa0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xa8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xb0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xb8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xc0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xc8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xd0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xd8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xe0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xe8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0xf0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xf8000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0xf78611c2, 0xa9da78d9, 0xc000, 0}, {0xb5c1b6b2, 0x99351c61, 0x3ffe, 0}, {0x600e22a1, 0x8c5264f0, 0xbffe, 0}, {0xc27a2669, 0xb5694b1b, 0x4000, 0},
    {0x4267105e, 0xd7ca663b, 0x3fff, 0}, {0xe9da350c, 0x84e8645d, 0x3fff, 0}, {0xdf3b9207, 0xbb230dc5, 0xbffe, 0}, {0x245cee38, 0xf52e7cff, 0x3fff, 0},
    {0xe7ef6e9b, 0xfbafe657, 0x3ffe, 0}, {0xbcd47aff, 0xe64615e1, 0xc000, 0}, {0xda847460, 0x8d6e778f, 0xbfff, 0}, {0x8e3732d6, 0x90ff53b7, 0xbffe, 0},
    {0xfc7c8ff4, 0x8421cbc1, 0x3ffe, 0}, {0x1778d403, 0xb5437a95, 0x4000, 0}, {0x3354399d, 0xebf80ef7, 0x3fff, 0}, {0xed438e9c, 0xd289e43b, 0x3ffe, 0},
    {0xc4a585d6, 0xb1ede670, 0xc000, 0}, {0x26760d10, 0xd40453f2, 0xbffe, 0}, {0x96b76247, 0xe8479f2b, 0x3fff, 0}, {0xbb0e4b6e, 0x99a12d89, 0x3ffe, 0},
    {0xcbbdd577, 0xdae7ffee, 0xbffe, 0}, {0x8c1e6125, 0x8f558d5c, 0x4000, 0}, {0xabf12020, 0xd2720248, 0xc000, 0}, {0x4a7787db, 0xf9a53fb1, 0x3ffe, 0},
    {0x9e5e2242, 0xee1981d8, 0xbffe, 0}, {0xca5156fe, 0x8167cd24, 0xc000, 0}, {0xac5d1ee2, 0xfb187555, 0x3ffe, 0}, {0x21d857be, 0xe8cda65a, 0x3ffe, 0},
    {0x98922a60, 0x96cae8f7, 0x4000, 0}, {0x564fb35e, 0xc24646a8, 0xbfff, 0}, {0x59a3c2d2, 0x9c74ba1b, 0xbffe, 0}, {0x79f6435d, 0xb63ff780, 0xbffe, 0},
};
static const sy_x80 sy_in_log[512] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0xffff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xa0000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x88000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xf0000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x82000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfc000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80800000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xff000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80200000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffc00000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80080000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfff00000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80020000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfffc0000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80008000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffff0000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80002000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffffc000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000800, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfffff000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000200, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfffffc00, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000080, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffffff00, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000020, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffffffc0, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000008, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfffffff0, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000002, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xfffffffc, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x80000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x20000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc0000000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x08000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf0000000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x02000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfc000000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00800000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xff000000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00200000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffc00000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00080000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfff00000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00020000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfffc0000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00008000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffff0000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00002000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffffc000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000800, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfffff000, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000200, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfffffc00, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000080, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffffff00, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000020, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffffffc0, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000008, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfffffff0, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000002, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfffffffc, 0xffffffff, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xffffffff, 0xffffffff, 0x3ffe, 0}, {0xc767860e, 0xe037a458, 0x3fff, 0}, {0x00000000, 0x80000000, 0x4002, 0},
    {0xe00924c7, 0xa6cef400, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x4002, 0}, {0x6f3c0d08, 0xfbcbaed5, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3ff5, 0},
    {0x386adb51, 0xa562f74a, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x4009, 0}, {0xf5cbd592, 0x8c077a78, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x4004, 0},
    {0x3e89e4c8, 0xd73f7267, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3ff5, 0}, {0xf3a5c1ec, 0xea68f456, 0xbffe, 0}, {0x00000000, 0x80000000, 0x4063, 0},
    {0xc9a025c2, 0xbe41e683, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3ffc, 0}, {0xb08bd7c8, 0xe341be6e, 0x3fff, 0}, {0x00000000, 0x80000000, 0x4063, 0},
    {0x53f0b61f, 0x9f7da488, 0xbffd, 0}, {0x00000000, 0x80000000, 0x4004, 0}, {0xd53e06ac, 0xc83bcd4b, 0x3fff, 0}, {0x00000000, 0x80000000, 0x4002, 0},
    {0x5761670d, 0xbc53c860, 0xc000, 0}, {0x00000000, 0x80000000, 0x017f, 0}, {0x98791337, 0xfee087ef, 0x4001, 0}, {0x00000000, 0x80000000, 0x3f9b, 0},
    {0xc2dcddf6, 0xe7543080, 0xc000, 0}, {0x00000000, 0x80000000, 0x017f, 0}, {0xae9b1d60, 0x9e00392c, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3ff5, 0},
    {0x231abb70, 0xc162a9c2, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x017f, 0}, {0x3ade01ec, 0xd022eb67, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x4009, 0},
    {0x8bb5e265, 0xb6a9ff27, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x43e7, 0}, {0xb6e8fced, 0xd6190c92, 0xc001, 0}, {0x00000000, 0x80000000, 0x7e7f, 0},
    {0x512ce4d1, 0x8ab5eeac, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x4001, 0}, {0x65864630, 0xf66d77f0, 0x3fff, 0}, {0x7802642a, 0xd4e852b2, 0x3ff1, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1eaf17ea, 0xc7d00391, 0x401c, 0}, {0xb9966dba, 0xd39865c2, 0x3ffe, 0}, {0x1b0514dd, 0xd4c04eb4, 0x3ff4, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x62fe8def, 0xb17785e3, 0x3fef, 0}, {0x83db1381, 0xf5685f3f, 0x3ffc, 0}, {0xb5aa1ec0, 0xa306653b, 0x401e, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa97f4594, 0xe2aa51c6, 0x4014, 0}, {0xc37899af, 0xac5b8fa7, 0x4002, 0}, {0xe7c01e9e, 0xbfb26608, 0x4004, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe5ff22c4, 0xf9319d84, 0x3fdc, 0}, {0xca0ffca3, 0xe3d171b2, 0x4000, 0}, {0xf5249546, 0x932cf819, 0x3fea, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x2c78dd00, 0xc1f31297, 0x400e, 0}, {0x9b0925da, 0xbcaf35b4, 0xc002, 0}, {0x831b2cc1, 0x9cf8ecc6, 0x3fe7, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xae1bb3fd, 0xef63942a, 0x3ffe, 0}, {0x45a0c975, 0xf2969bbd, 0xbfff, 0}, {0x8b29e500, 0xcd76faf2, 0x4009, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x487707e3, 0x89002ca9, 0x3ff1, 0}, {0xf97321f3, 0x9bc386ee, 0x3ffe, 0}, {0x43d1e39a, 0xc5e81ea9, 0x3fd8, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd49c5b3e, 0xbe0d7392, 0x3fea, 0}, {0xbe59f8af, 0xcf8ca7b3, 0x4001, 0}, {0x80b6c694, 0xcef747ad, 0x401d, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xba50038b, 0xb2ed1716, 0x3fe3, 0}, {0xaec0be8d, 0xe8e3851c, 0xc002, 0}, {0xb80c836d, 0xd9867c07, 0x3fe5, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1601585a, 0xfe38c5bc, 0x3fdb, 0}, {0x5582041b, 0xfe1a8451, 0x4000, 0}, {0xf0f525d8, 0xe4b52841, 0x4004, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x2c0aa1c6, 0xc95ae484, 0x3fe3, 0}, {0xd4fde188, 0xfb1b76d8, 0x4003, 0}, {0x2aae7924, 0xf031424c, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x7cadff5b, 0xa3cf8acc, 0x400a, 0}, {0x3322a8b2, 0x9204337a, 0xc002, 0}, {0xcf1dcf24, 0x8132bb39, 0x4018, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe9adb9cd, 0xc4f3c96d, 0x4016, 0}, {0x487dc22f, 0xf9b6a896, 0x3ffc, 0}, {0x5ce50381, 0xcd2a8807, 0x4003, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xcef591dc, 0xf8b5a74e, 0x4026, 0}, {0x7cbde304, 0xb684089e, 0xbffd, 0}, {0x338dcd2d, 0xb401c5b6, 0x4016, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xb3f13faa, 0x84f2fa85, 0x3fd7, 0}, {0x73c7484e, 0xcd54a8ec, 0x4000, 0}, {0x4750a98f, 0xca1b2f69, 0x4013, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x907ca30c, 0xab78262f, 0x3fe5, 0}, {0x5a9dbdb3, 0xe11647f8, 0x3ffe, 0}, {0x66e41e70, 0xba2d4b7d, 0x400c, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xb2a8c3a6, 0xc9d8a05d, 0x4018, 0}, {0x25d207f1, 0xe6282b3c, 0xc002, 0}, {0x87977131, 0xcbe7c9e1, 0x3ff3, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1027732a, 0x981a695a, 0x401f, 0}, {0x1048ae95, 0x8a1d56e2, 0xbfff, 0}, {0x8a9166ca, 0xe9003fcb, 0x4004, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf87fd38c, 0x900b527e, 0x3fee, 0}, {0x181cdd4d, 0xb769c989, 0xc002, 0}, {0x907eeadf, 0xe1479e95, 0x3fe2, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x7c6fcaa5, 0x8f2ce1e1, 0x3fde, 0}, {0x40253f37, 0xb6880f28, 0x4002, 0}, {0xb1d93f70, 0x8c2c812d, 0x3fd7, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x90cec244, 0xe8535f1d, 0x3ffc, 0}, {0x5bc2a506, 0xe6259a1b, 0x4003, 0}, {0x152601c1, 0xf808cb66, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf49d67c2, 0xfb9c41dc, 0x3fde, 0}, {0xccaba906, 0x8290c523, 0xbfff, 0}, {0x05a5f18b, 0xf662bdca, 0x4013, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x50617ad2, 0xc8a5ea7a, 0x4010, 0}, {0x3646960a, 0xf16e0f99, 0xbffb, 0}, {0x652d7891, 0xa3335e19, 0x3fe0, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x264016f5, 0xa75ba813, 0x3ff5, 0}, {0x0c36d0de, 0x84b06045, 0x3ffd, 0}, {0xa133bd76, 0x9552c108, 0x3fed, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1d17b052, 0xe0fa99ae, 0x3fed, 0}, {0xec8a3c5f, 0x89cd40c8, 0xbfff, 0}, {0x826d94e7, 0xcb9d9b06, 0x4011, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf53d4fa2, 0xb99ddac3, 0x4002, 0}, {0x3ae78f63, 0xfa9d568d, 0xc002, 0}, {0xeaa1a412, 0xe902ca84, 0x4018, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x12b87fa3, 0x97d7db41, 0x4013, 0}, {0x7a33e6ff, 0xee695299, 0x3ffc, 0}, {0x9316d80b, 0xae3719ba, 0x3fde, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe1e81219, 0x8d0f14f8, 0x400d, 0}, {0x29b0fad4, 0xba6acfe9, 0x4001, 0}, {0x6f87ca1e, 0xec919a89, 0x400f, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xdf261110, 0x86d7fb4d, 0x4011, 0}, {0x12ed9402, 0xf99253ad, 0x4001, 0}, {0x2258e8b2, 0xa1223e4d, 0x4003, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc33728bb, 0x80fe5848, 0x4023, 0}, {0x129c5103, 0x9d5d300d, 0xbffe, 0}, {0xd1f549df, 0xcb49527e, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd0870a9a, 0x84dd8a97, 0x3fe9, 0}, {0xed556ade, 0xa6b8a5dc, 0x3ffc, 0}, {0x71ba2a69, 0xcdc15903, 0x4018, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe6633022, 0xda1f0399, 0x4012, 0}, {0x0465f52a, 0xaafd0b8b, 0x3ffe, 0}, {0xc037cfe1, 0xf475f34a, 0x400d, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x90f8692d, 0xeb4133f9, 0x3fe9, 0}, {0xdb3eeadc, 0xc383b9ba, 0xbffb, 0}, {0xc00a2f43, 0xdf4ef0b0, 0x4005, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x8482d825, 0x98e17dab, 0x3ff2, 0}, {0x0f65aed5, 0xcf0b2e7e, 0x3ffb, 0}, {0xa4ec1014, 0x9238d7a4, 0x4007, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe25fa9f9, 0xa04e2531, 0x4023, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x1fdeb381, 0x94a9ab8d, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc3586ccb, 0x9235b5da, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x49822d87, 0xd03d4779, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xcd000269, 0xbfb934ad, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xededb6a8, 0xecc4c584, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xff22a5f4, 0xda231fb2, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xaf392755, 0xcfbd7c24, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xda34f50d, 0xf5c76d00, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x2c8b6c0f, 0xc8a65fd5, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa38ef069, 0xe0886aaf, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xf8e40a8f, 0xf7b1bf4b, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa53a8e2e, 0xb1c4f3b1, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x9adadffa, 0xe2ba7fa2, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf5fe2376, 0xfd386b0e, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xfd868765, 0xdb8615ae, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe4c673f6, 0xc80c4141, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x20d10be7, 0x8590a175, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x98e419e4, 0xc6625d49, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x1ef23937, 0xe248cbd6, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xed058227, 0x820d22f8, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x97c270f4, 0x9bb86c1b, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x382e08d9, 0xa81154e7, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3cd18655, 0xe87d911e, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0d38be44, 0xa3f4af62, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x77268756, 0xd3fd81ca, 0x3ffe, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xb4543076, 0xfb3ca8bd, 0x4009, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xcbfcc6e2, 0xd4dbf495, 0x3ff5, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xb8f06230, 0xaeb08863, 0x4007, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x0db640b1, 0x91c38653, 0x3ffe, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xf123cf9b, 0xebf75ba1, 0x3ffd, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x7e15bde3, 0x80b76413, 0x4008, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x63e71ca0, 0xa5cfa0c6, 0x4000, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xc10ac15f, 0xaa38f63b, 0x4003, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x0454c3c6, 0xc28e2675, 0x3ff7, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xd2d79980, 0xb863fbff, 0x4005, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x4c09dd83, 0xf481cba5, 0x4004, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0xf94430e4, 0xb89aef6b, 0x3ffe, 0},
    {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x7bac2ed1, 0xdac4da69, 0x3ff8, 0}, {0xfbcff799, 0x9a209a84, 0x3ffd, 0}, {0x6f398f64, 0xf645c031, 0x3ffa, 0},
};
static const sy_x80 sy_in_log1[512] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1521a296, 0xb47ce120, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x1e5f5d67, 0xf2b2a4ad, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3ffa, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xb9201936, 0xf671c84d, 0xbff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbff8, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x770bdbf3, 0xddbb4bbf, 0xbff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbff6, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf7d055a3, 0xd892fb98, 0xbff5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbff4, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc9b88152, 0xa620ce47, 0x3ff3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbff2, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x7a7a9846, 0xa8346d47, 0x3ff1, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3ff0, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x7a58a473, 0xd27aeb3d, 0x3fef, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfee, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc152689c, 0xddd328b1, 0xbfed, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fec, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa75d4140, 0x9f8eb625, 0xbfeb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fea, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd8f67420, 0xc0ffab77, 0xbfe9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfe8, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa37494a8, 0xc7976e40, 0x3fe7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fe6, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x8ce53395, 0xf16bd986, 0xbfe5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fe4, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x3efd45e5, 0x8db1dfa0, 0xbfe3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfe2, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x503bd848, 0xfe2f1c85, 0xbfe1, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfe0, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xce785c59, 0x8abb4891, 0x3fdf, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfde, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc365ebba, 0xfad4e680, 0xbfdd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfdc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xae4bdd7a, 0xc980b222, 0x3fdb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fda, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x690526cc, 0x81d718ef, 0x3fd9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fd8, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xa7d0492d, 0xeac95b7f, 0xbfd7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfd6, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x3dbd2a8f, 0xb11b1b95, 0xbfd5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fd4, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x25029d29, 0xe98a31f3, 0xbfd3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfd2, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x6a598876, 0xf80c3e3a, 0xbfd1, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fd0, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x007f5eef, 0xa67af1dd, 0xbfcf, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fce, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x3a38ddf3, 0xfc50ac02, 0xbfcd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfcc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x59380054, 0x964531c6, 0x3fcb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fca, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfc1bbf5b, 0xb4e7cb0c, 0xbfc9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfc8, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x8b711683, 0xacd5971d, 0x3fc7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fc6, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xaecd5fab, 0xf1804ae1, 0x3fc5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fc4, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x6a12a4a9, 0x909f1953, 0xbfc3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfc2, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xbb516546, 0x88061fee, 0xbfc1, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbfc0, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x95d4cf96, 0x8c15cbd7, 0x3fbf, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fbe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x3b9923cd, 0xaac8e1e0, 0xbfbd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fbc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd3ae06d8, 0xa2b11e98, 0x3fbb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fba, 0},
    {0x02d6b784, 0x86823af3, 0xc002, 0}, {0x28ac9b65, 0x9cf58832, 0x3ff6, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x7ab44f78, 0xe0b79dfc, 0xbff8, 0},
    {0xe1c9cbf3, 0xbc685b54, 0xbffd, 0}, {0xa653e66c, 0x93aed54d, 0x3ffa, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x1fe3b6ba, 0xea40a5d6, 0xbff9, 0},
    {0x09de36b5, 0xab63b1c3, 0x4003, 0}, {0x2bd280a6, 0xe9371034, 0x3ff6, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x5c84d0ee, 0xc1368afc, 0x3ffb, 0},
    {0xdce1e732, 0xab9159cd, 0x4000, 0}, {0x08a93db4, 0x9e7f8573, 0x3ff8, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x60e2a635, 0xb4cfef4e, 0xbff4, 0},
    {0x9b0b770a, 0xdb2ab52f, 0xbffc, 0}, {0x10e49bd7, 0xc6707fce, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x85ae942c, 0xe878b233, 0x3ff8, 0},
    {0xd7a40f98, 0x8032ce46, 0xc001, 0}, {0x98909989, 0x87472de1, 0xbff5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xf290dc2f, 0xfde32298, 0xbff5, 0},
    {0x86c8ad4e, 0xeb758e0d, 0xc002, 0}, {0xd3faa368, 0xe55559ca, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x233546f0, 0xcf678b8c, 0xbff5, 0},
    {0x36467a6c, 0xf845b706, 0xbffb, 0}, {0x7ff21d90, 0xfabc754c, 0xbff4, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x19d6c446, 0xdb505488, 0xbff8, 0},
    {0x6b745683, 0xf3ecdb6b, 0xc002, 0}, {0x1d8f108c, 0x93c706c0, 0xbff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x38a3badf, 0xf0411d73, 0xbff4, 0},
    {0xf3591598, 0x97ce7105, 0x4003, 0}, {0x760f1eed, 0xf3753ac3, 0x3ff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x6a86f6a6, 0x9b9e53e6, 0x3ff5, 0},
    {0x31be92f7, 0xeae86586, 0x3ffb, 0}, {0x8546461d, 0x8f40af97, 0xbffa, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xaa26896e, 0xd73829c3, 0xbff4, 0},
    {0x3c20dbb4, 0xd91d2cdb, 0x3ffc, 0}, {0xce5c3e33, 0xe8de02ee, 0x3ff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x2066e0ed, 0xe57d1ae8, 0xbff5, 0},
    {0x9300df99, 0xbfbb1e15, 0xbfff, 0}, {0xe80efa4b, 0xe80a31e6, 0x3ff6, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x97f18c3a, 0xf3229dc8, 0xbff4, 0},
    {0xc8bf9e9a, 0x90c6b353, 0xc000, 0}, {0x90a1871b, 0xf0bc48ad, 0x3ff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x8596abae, 0x9b127b1d, 0x3ffb, 0},
    {0x699eb34e, 0xb09ba94a, 0x3fff, 0}, {0x39404d7f, 0xa500aa30, 0xbff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x90363b4b, 0xc84bf7c3, 0xbff6, 0},
    {0xac49159b, 0xf62f42a3, 0xbffd, 0}, {0x06ddf79f, 0x80a4498c, 0x3ff6, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x69be3b9d, 0xc4daf30e, 0xbff3, 0},
    {0xa702c5b4, 0x868812df, 0xbffe, 0}, {0x759b37c9, 0xc31a9c2f, 0xbffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xa7d6e8b6, 0x8cb418c6, 0x3ff3, 0},
    {0x71f45c59, 0xe50848eb, 0xc002, 0}, {0x616d6b8a, 0xc3860215, 0xbff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x699f32fb, 0xbea27878, 0x3ff7, 0},
    {0x0a3877b3, 0x9815251c, 0x4001, 0}, {0x5476f5e8, 0x821680b1, 0xbff4, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xfe2b1a7a, 0xe99962a7, 0xbffa, 0},
    {0x5c01aacd, 0xa641afdd, 0xbfff, 0}, {0xc5395f35, 0xc45732c4, 0xbff6, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x5a2bbe52, 0x98d9a89a, 0xbff6, 0},
    {0x874264c8, 0xc3e2b51d, 0xbffe, 0}, {0xeb2bba72, 0xce48b599, 0x3ff5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x27e23d5e, 0x88f75a1e, 0x3ff3, 0},
    {0xfafd11aa, 0x9fc48ed5, 0x3ffc, 0}, {0xc4999c46, 0xc3c0538c, 0x3ff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x15a336de, 0xb9475046, 0x3ffc, 0},
    {0xa3b9c3fc, 0xb6dd7f09, 0xbffc, 0}, {0x8477c174, 0xb4bbdeef, 0x3ff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x9d0ea97e, 0xb0b290cc, 0x3ff9, 0},
    {0x2e849e5b, 0xc28a8b73, 0xbfff, 0}, {0x4463e4d3, 0x9007ad82, 0x3ff3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xba8e3564, 0xb5bee7d3, 0x3ff9, 0},
    {0x2fa8d200, 0xb968c97f, 0xc002, 0}, {0x85b8beb9, 0xf2cbeebd, 0xbff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x1c121354, 0xb2acd323, 0x3ff5, 0},
    {0x5ee45157, 0x8beabfb1, 0x3fff, 0}, {0xb5d5b359, 0xc55431a1, 0x3ffa, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xd22e413a, 0xc2212dd2, 0x3ff8, 0},
    {0x1940fdd2, 0xacadf001, 0x4001, 0}, {0x55a260fb, 0xb82fa442, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3f6452e2, 0xd59304bb, 0xbff4, 0},
    {0x76e264b2, 0xe9eacfc4, 0xbffe, 0}, {0x81532552, 0x89142798, 0xbff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3a29e020, 0xed7f7df0, 0xbffa, 0},
    {0x0ab010c5, 0xfff3c726, 0x3fff, 0}, {0xfecae068, 0x84f91907, 0x3ff9, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x9273ba1d, 0x9e90dac2, 0x3ffb, 0},
    {0xcc53f4bb, 0xd8cf60d6, 0xbffc, 0}, {0x2bdca00d, 0xf36642c0, 0x3ff7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x9e4bd68a, 0xe3a83a43, 0xbffb, 0},
    {0xda79b3a8, 0xca7061e5, 0xc002, 0}, {0xa8e293c9, 0xc657cffc, 0xbff5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xfc04f18a, 0xafff1fa2, 0x3ff7, 0},
    {0xb6489d6e, 0xd240bbe4, 0xc000, 0}, {0x8c108117, 0x9d948d77, 0x3ff5, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3510a5df, 0xeb080c09, 0x3ff8, 0},
    {0xf66c9dcd, 0xeecb21d4, 0x3ffc, 0}, {0x18cf7bbf, 0xae9067e8, 0xbff3, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xb9b2e742, 0x9f624f18, 0x3ffa, 0},
    {0x7bb00969, 0xfc1a0371, 0x3ffb, 0}, {0x8b090ec2, 0xaf6c0c98, 0x3ffa, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x5b62187a, 0x9418593f, 0xbff7, 0},
    {0xfa4ded90, 0xebc7ccff, 0xc001, 0}, {0x274c8ce2, 0xa9fb0a13, 0x3ff8, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xce9d621c, 0xab3087e0, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0c4336f7, 0x95f61998, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xe7799211, 0xd413cccf, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0x3ffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x2a5113a6, 0xb2d42a0b, 0x4003, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x5e398967, 0xcf0034c2, 0x4013, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x0c4336f7, 0x95f61998, 0xbffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xe7799211, 0xd413cccf, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xbffe, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0xbffe, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0xbfff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0xc000, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xbc2214ff, 0xac47efcc, 0xc003, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x61be5030, 0xc62efdf5, 0xc013, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x82bc26a1, 0x815e29c6, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x556b5c79, 0xc44deb5a, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x6d5d4af7, 0x8fb8ebf4, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x2d6ed23a, 0xc67519cd, 0xbffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd1ebc265, 0xca4455a3, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x625eb34e, 0xe58971c5, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xcde8bcf0, 0xb6995dfd, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xc1e465ec, 0xd3607130, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x90fe8f15, 0x820f0267, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x44da322b, 0xef20e20c, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x73b885bc, 0xb1d5e2fb, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xe29fff00, 0xec910525, 0xbffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0ddc8aa8, 0xe45d34b4, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xecce58a1, 0x829030ff, 0xbffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x2471786f, 0xc0361204, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xfafc0afe, 0x89d860b8, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xfe2b294b, 0xd44438df, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xdd79dcdd, 0x92ecb072, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0b64d635, 0x823e570d, 0xbffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x8716b716, 0xd117d1f1, 0xbffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x052a6a02, 0xd9324b8e, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x28752c0f, 0xf01ac7b4, 0xbffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xd1ff1f5c, 0xb3fbce38, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x0a4061c8, 0xb6dc224d, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0e63d04e, 0xae6245a1, 0xbffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xf08d3a52, 0xbac32776, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xaf5b7491, 0xea9e26f1, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xc84ab071, 0xcb0b266e, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc848ca68, 0xc3c141a7, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x53f0ba51, 0xdec3b61c, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x843bc7a4, 0x89d44040, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x7558b514, 0x8ff112a6, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xcb17aec6, 0xb27c7a77, 0xbffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x9858e529, 0xd89f45b6, 0x3ffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x0de6bb83, 0x9ccad79f, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x16b6b2e4, 0xd8e376d9, 0x3ffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xc01eb7d3, 0x87076c92, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x1177fc76, 0xf5708759, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x88336509, 0xe961d84b, 0xbffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x04055006, 0xae1cbe5c, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xbf569e00, 0x921f0b9c, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3bf91c36, 0xe5947b9b, 0x3ffd, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x23073642, 0x9f88a9a0, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x3d195506, 0xb6475ddb, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x29a79c50, 0xcf353e43, 0x3ffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x6b877b94, 0xea3fcc6d, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x117f2597, 0xdf52ef84, 0xbffc, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xb4451bd7, 0xbe315faa, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x711fe9fd, 0xc7f4c869, 0xbffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x5cc493bb, 0xc0b4159e, 0x3ffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xf53dcada, 0x99df2326, 0x3ffd, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x4472cdae, 0xa6339a47, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x8f64704b, 0x909be08f, 0xbffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x059ca00f, 0xeaefbc5e, 0x3ffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x9af1ad95, 0xb93519f8, 0x3ffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x953437ae, 0xd26243c9, 0xbffc, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x88f275f2, 0xb62b00e2, 0xbffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0xe7046b45, 0xf8ee66f3, 0xbffb, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0xbe93b60b, 0x8303533e, 0xbffb, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x761b76d5, 0xe6253282, 0x3ffd, 0},
};
static const sy_x80 sy_in_prem[512] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0xc0000000, 0xc000, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0xc0000000, 0x4000, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0xc0000000, 0xc000, 0},
    {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0xc0000000, 0xc000, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0xc0000000, 0xc000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x7fff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x8bc6fec5, 0xb838e519, 0xbfff, 0}, {0xc4f0d940, 0x8bf63739, 0xbfff, 0},
    {0xe050b547, 0xc144da44, 0x4000, 0}, {0xc1bc97f0, 0xd28e6802, 0x3fff, 0}, {0x9a5b9036, 0xfd9274e6, 0x4001, 0}, {0x0a183d68, 0xbe7b1897, 0xbfff, 0},
    {0x5e5657c9, 0xc4168d33, 0xc002, 0}, {0x3bc1c836, 0xdb3ae50b, 0x3fff, 0}, {0x15900d31, 0xfa39ff26, 0x4003, 0}, {0xea25ef96, 0xb216d523, 0xbfff, 0},
    {0x4d324713, 0x8b53376a, 0x4004, 0}, {0x462a815f, 0xfac5bac4, 0xbfff, 0}, {0x21f72aee, 0x9337b44c, 0x4005, 0}, {0xf93feda9, 0xdd4ce9e7, 0xbfff, 0},
    {0xda1bfc3c, 0xfac6f4f8, 0x4006, 0}, {0xa0368386, 0xd561e5c6, 0x3fff, 0}, {0xd60f3a18, 0xc540de73, 0xc007, 0}, {0x4404ce55, 0x82c36a25, 0x3fff, 0},
    {0x226f365e, 0x97f92b4e, 0xc008, 0}, {0x8a61bd77, 0xfdec39bb, 0x3fff, 0}, {0xbd1cd2de, 0x8d876f43, 0x4009, 0}, {0xd531666b, 0xc9ac130d, 0x3fff, 0},
    {0x2a5387b4, 0xbef2da92, 0xc00a, 0}, {0xff4bc424, 0xf0c33ba2, 0x3fff, 0}, {0xc91d0a0c, 0xc76d282b, 0xc00b, 0}, {0x9b7709ff, 0xe1491335, 0xbfff, 0},
    {0xa1a9612f, 0xb19f78d5, 0x400c, 0}, {0x087fb7e3, 0xe51dc135, 0xbfff, 0}, {0xeee3e3cc, 0xe4eaa282, 0x400d, 0}, {0x240e8a23, 0xfbd81797, 0x3fff, 0},
    {0x0d00160c, 0xe72e44c8, 0xc00e, 0}, {0x5288caa8, 0xb5642acd, 0x3fff, 0}, {0xe0cbe027, 0xebdc1854, 0x400f, 0}, {0x08902448, 0xf135f3dc, 0x3fff, 0},
    {0x0ff82299, 0xfd803c0e, 0x4010, 0}, {0x118ae3dc, 0x910aab41, 0x3fff, 0}, {0x6d334054, 0xd84345d2, 0xc011, 0}, {0x9f474a6f, 0xa017833f, 0xbfff, 0},
    {0x604a8abe, 0xff4577ed, 0xc012, 0}, {0x04672236, 0xc55b8571, 0xbfff, 0}, {0x789f59c3, 0xd33da339, 0xc013, 0}, {0x8852fccc, 0xf0ddbd8c, 0xbfff, 0},
    {0xc408c144, 0xf3e0d438, 0xc014, 0}, {0x003daef6, 0xb06a4ae3, 0x3fff, 0}, {0x64d1f58c, 0xa71e74d0, 0x4015, 0}, {0x43ce76ba, 0xb2b6a836, 0x3fff, 0},
    {0x81591e60, 0xf5447963, 0xc016, 0}, {0x78875ab6, 0x83486b25, 0xbfff, 0}, {0x06803fd8, 0xcb904b8f, 0x4017, 0}, {0x1163b487, 0x8bb7e4aa, 0x3fff, 0},
    {0x13bdda36, 0xc0de8c6b, 0xc018, 0}, {0xe67ca42a, 0xc8dc71cf, 0xbfff, 0}, {0xf720b956, 0xe8ab9205, 0x4019, 0}, {0x5c60f9e3, 0xc69a276c, 0xbfff, 0},
    {0x863639b4, 0x9b000b11, 0xc01a, 0}, {0x0cd577a6, 0xa014f9a7, 0xbfff, 0}, {0x06066a66, 0xa64a9dff, 0xc01b, 0}, {0x0aeba774, 0xe371fa1c, 0x3fff, 0},
    {0xc2afeaa7, 0x84bb7dbb, 0x401c, 0}, {0x4bf0deab, 0x90dc0472, 0xbfff, 0}, {0xc6ef439e, 0xfd949194, 0xc01d, 0}, {0x2416777e, 0xda77d489, 0xbfff, 0},
    {0x0af785b8, 0xfd6b6854, 0xc01e, 0}, {0xc0895a9a, 0xf0d7649e, 0x3fff, 0}, {0xc2d369e5, 0xfe87c8dd, 0xc01f, 0}, {0x317ffc58, 0xfc2a7717, 0xbfff, 0},
    {0x8ee7fe7b, 0xc86e3d23, 0x4020, 0}, {0x6b9b25a6, 0xca8ba14d, 0x3fff, 0}, {0x0268fd65, 0xae12bc1c, 0x4021, 0}, {0xf242a74b, 0xdea5055f, 0x3fff, 0},
    {0x6a94e492, 0xe0830b9c, 0xc022, 0}, {0xf4cd2049, 0xc142fdcc, 0x3fff, 0}, {0xe3818b5f, 0xc32a2691, 0x4023, 0}, {0x33f1f0fe, 0xafabdef6, 0xbfff, 0},
    {0xe90a3c32, 0x9c20b6d9, 0xc024, 0}, {0xb33c3a19, 0xb9340c3e, 0xbfff, 0}, {0xd6590dae, 0xc05de1f6, 0x4025, 0}, {0x2b37a4a7, 0xe177a035, 0x3fff, 0},
    {0x4ab9b9e7, 0xc9a972ad, 0xc026, 0}, {0x001ee538, 0x923f078b, 0x3fff, 0}, {0xba51a923, 0xb512c0fb, 0x4027, 0}, {0x0d851661, 0xff60532f, 0xbfff, 0},
    {0xa8b21cdf, 0x9ef3a55f, 0x4028, 0}, {0x4b314d4b, 0x9b446130, 0xbfff, 0}, {0xe3d07eba, 0xb97225b7, 0x4029, 0}, {0x0d55447f, 0xd2cbc655, 0xbfff, 0},
    {0x2a2e4075, 0xc2510953, 0xc02a, 0}, {0xccdcbee2, 0xb1cc4dd5, 0x3fff, 0}, {0x42ae6865, 0x86b2e448, 0x402b, 0}, {0x02220f52, 0xf45fd902, 0x3fff, 0},
    {0xd89a94c5, 0xf5812c9a, 0xc02c, 0}, {0xa7f52a3d, 0xa3bf5b5e, 0x3fff, 0}, {0x5513b464, 0xf508a12f, 0x402d, 0}, {0xed6c821b, 0xdda6f43b, 0x3fff, 0},
    {0x1d8321cf, 0xad30057d, 0xc02e, 0}, {0x75442af8, 0xa1489070, 0xbfff, 0}, {0x8c2ee05a, 0xa4c11e3d, 0xc02f, 0}, {0x1b0c4f28, 0x98e94a52, 0xbfff, 0},
    {0x7043d66c, 0xd0c46482, 0xc030, 0}, {0x9d179d95, 0x878ed0e7, 0x3fff, 0}, {0x50db91f5, 0xa5165274, 0x4031, 0}, {0xc6e64b5f, 0x91411b4b, 0xbfff, 0},
    {0x019489e4, 0xb14ae4e1, 0x4032, 0}, {0xd8ebea0e, 0xd31c3157, 0xbfff, 0}, {0x3763643c, 0x8be57de5, 0x4033, 0}, {0x1594fa46, 0xf83450b5, 0x3fff, 0},
    {0x14f59e0c, 0xb67d4d49, 0xc034, 0}, {0x2d67f9a7, 0x92148e46, 0xbfff, 0}, {0x87356a0d, 0x936672c8, 0xc035, 0}, {0x28be060b, 0xd13835e8, 0xbfff, 0},
    {0xa79905ec, 0xd62ce38f, 0x4036, 0}, {0x62a7ef08, 0xbc53f969, 0xbfff, 0}, {0x36e8e70d, 0xf1cf1b70, 0xc037, 0}, {0x3cfbdee6, 0x86eac6fb, 0xbfff, 0},
    {0x7d1c57a8, 0xa87b7063, 0xc038, 0}, {0xaf2aee9d, 0x90c83446, 0x3fff, 0}, {0x1ab42388, 0xbca193ad, 0x4039, 0}, {0x80d42826, 0xbc7b6417, 0xbfff, 0},
    {0xdf2501b7, 0x9a8b0335, 0x403a, 0}, {0xee4bab07, 0xfeb8da0b, 0xbfff, 0}, {0x57e2ab5e, 0x9743101b, 0xc03b, 0}, {0x98452088, 0xc8debd94, 0x3fff, 0},
    {0x6f9217ac, 0x9a0f1962, 0x403c, 0}, {0x1ece1c7d, 0xea1aaf96, 0x3fff, 0}, {0xe23274e3, 0xb214436f, 0xc03d, 0}, {0x3e1cc295, 0xa42c8890, 0x3fff, 0},
    {0x323c0c95, 0xdbbe5b76, 0xc03e, 0}, {0x88171866, 0xa7df19bd, 0x3fff, 0}, {0xa553e1f3, 0x8d1be1ec, 0x403f, 0}, {0x0b398aa6, 0xf2a50883, 0xbfff, 0},
    {0x7d9e9265, 0xacc91739, 0xc040, 0}, {0x2c8135e8, 0xb1ac5a28, 0xbfff, 0}, {0xed43ea8c, 0xb2ea8959, 0xc041, 0}, {0x51601210, 0xbc8a8d19, 0xbfff, 0},
    {0x9babbb93, 0xa649fcce, 0xc042, 0}, {0x821ae3f0, 0xafa60eb2, 0xbfff, 0}, {0xd05d3c2b, 0x97a28aea, 0xc043, 0}, {0xa16b32dd, 0x95d38c09, 0xbfff, 0},
    {0x3122d6db, 0xada8ff56, 0xc044, 0}, {0xf341b44a, 0x85f590cc, 0xbfff, 0}, {0xce4ed8c0, 0x9805ae9b, 0xc045, 0}, {0x881966c5, 0x915c04a5, 0xbfff, 0},
    {0xc450fe16, 0xb583f2e3, 0x4046, 0}, {0x08a2547b, 0x978adc4d, 0x3fff, 0}, {0xd306699e, 0xc403d7b6, 0x3ffe, 0}, {0x1ea4976d, 0x97829cd1, 0x3fff, 0},
    {0xf5ba2b2e, 0x8cfba7f3, 0x3ffd, 0}, {0xcfd79c12, 0xb95dc9df, 0x3fff, 0}, {0xacfdc229, 0xfb44decc, 0x3ff5, 0}, {0xa9347c6b, 0xa9a3306d, 0x3fff, 0},
    {0x663e62a9, 0xaba34624, 0x3fbf, 0}, {0xab4d70c8, 0x966030ff, 0x3fff, 0}, {0x004ff948, 0x8e5b0f67, 0x3f9b, 0}, {0xaf3406d3, 0xe3bc99b0, 0x3fff, 0},
    {0xed752695, 0xeb0e9b6e, 0x403e, 0}, {0x4aeb4bf6, 0xca599d31, 0x3fff, 0}, {0xd4b52b80, 0x936348b6, 0x403f, 0}, {0x5049d535, 0xb3d7f7f9, 0x3fff, 0},
    {0xd88f678c, 0xa6e1b628, 0x4040, 0}, {0xc9697fd3, 0xe364fad8, 0x3fff, 0}, {0xb72e211f, 0xbf9bb6fe, 0x404f, 0}, {0x9abf6ea7, 0x97a71505, 0x3fff, 0},
    {0x23eefbac, 0xdb7bb5cf, 0x405e, 0}, {0x774589db, 0xfbb2c09a, 0x3fff, 0}, {0xb7663f75, 0x951a8596, 0x405f, 0}, {0x8b01f93a, 0xba6948d5, 0x3fff, 0},
    {0x502c43a2, 0xdb4861dd, 0x4063, 0}, {0x7dbc667a, 0xa9908bd4, 0x3fff, 0}, {0x7f36a111, 0xa7220bb3, 0x407e, 0}, {0x9b8be67b, 0x9bfa9dcb, 0x3fff, 0},
    {0x24cc5a25, 0xf8e88bee, 0x407f, 0}, {0xecefadad, 0xfe2c9364, 0x3fff, 0}, {0x8b07781e, 0x9bdefa58, 0x40c7, 0}, {0x5d2350ad, 0x9a4b96b6, 0x3fff, 0},
    {0xddb19153, 0xda547d98, 0x41f3, 0}, {0x58b108ee, 0x94be0268, 0x3fff, 0}, {0x23aba43f, 0xe6646698, 0x43e7, 0}, {0x91fe5e2b, 0xa1962ca7, 0x3fff, 0},
    {0x0b3e7ca6, 0xfb54da28, 0x5387, 0}, {0xaadd5478, 0xed8fd097, 0x3fff, 0}, {0x5143b286, 0xa7f89a41, 0x7ffe, 0}, {0x8d5a98e1, 0xda00a5de, 0x0001, 0},
    {0xac2ba580, 0xc973cc09, 0x4004, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x2de61985, 0xecf738d5, 0xc009, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x80385d1d, 0xd38a732d, 0xc015, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xfaa46302, 0xbc5f6bbe, 0x4006, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xcdc4c04d, 0xfca5b38b, 0xc00c, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x9fe5a88d, 0xb9641503, 0xbfff, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x0165f8d0, 0xc1a3881e, 0xc00a, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x64824736, 0xc5921e21, 0x4018, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x6193d39d, 0x880bdff5, 0x4014, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xb4c7e31e, 0x9d757956, 0x4000, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xbd3c3275, 0xf5f6bb3c, 0xc007, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x7d839e5c, 0xec743ca1, 0x4010, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x7a41807e, 0x8f91971d, 0x4003, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x4a95d0cb, 0xac7c5441, 0xc018, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x05b13e3f, 0x991851db, 0x4004, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x34feca44, 0xe5da81fd, 0x4017, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x0441383c, 0x848c1679, 0xc012, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xdb705caf, 0x97ae90a8, 0xc019, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x93e59004, 0x94e296ab, 0xc00e, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x42ee8a4a, 0xbf4cc977, 0xc014, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xd4a47d04, 0xff70a47f, 0xc010, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x89503ecb, 0xd0f24a81, 0xc015, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x7439b5fe, 0x948a6218, 0xc011, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x03269bf8, 0xc97f1bcb, 0x401a, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xb3e83674, 0xc4bcd22b, 0xc003, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x6b3a2a66, 0xa455550b, 0x4018, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xe4dfb702, 0xda97a3ce, 0x4002, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xed4f154a, 0xf3d71cfd, 0x400a, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x6481f899, 0xe1ae532b, 0x4007, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xe75061ae, 0xd997a1de, 0xc002, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xae6251c1, 0xa75f9dc1, 0xc017, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x832fd315, 0x881abdc2, 0x401a, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xf80c50ce, 0xab0a34ba, 0x4013, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x2e033174, 0xb169d059, 0xc003, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x6c91ab02, 0xf74861c7, 0x400d, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xe3be77d0, 0xf9fc911d, 0x4002, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xc59b34c2, 0xcaedc947, 0x4014, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0xd93219e7, 0xc1205f5b, 0x4015, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x0e0526cf, 0x8e3daa32, 0xc00b, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x19704091, 0xa8b389e3, 0xc002, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x1105189c, 0xdae3e41b, 0xc016, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x988c6986, 0xf27697c1, 0x400b, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x96e5a925, 0xab8f3f5f, 0x401c, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x9a6d5f55, 0xc470e087, 0xc01b, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x01cf8c82, 0xdc60b542, 0x4006, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x604a5280, 0xad79ed23, 0xc00e, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0xad06444a, 0xa9fb4a5a, 0xc014, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x0417ccb8, 0xaa4a8711, 0xc019, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x2f97a4b7, 0xa7b4cf9f, 0x4012, 0}, {0x2168c235, 0xc90fdaa2, 0x3fff, 0}, {0x3691207f, 0xdb416c36, 0xc002, 0}, {0x2168c235, 0xc90fdaa2, 0x4001, 0},
    {0x00000000, 0xa6f00000, 0xc00a, 0}, {0x00000000, 0xd8000000, 0x4004, 0}, {0x00000000, 0xa8e00000, 0xc009, 0}, {0x00000000, 0xe4000000, 0x4004, 0},
    {0x00000000, 0xb0500000, 0xc00a, 0}, {0x00000000, 0xd0000000, 0x4003, 0}, {0x00000000, 0x9b700000, 0x400a, 0}, {0x00000000, 0xc8000000, 0x4004, 0},
    {0x00000000, 0x8ec00000, 0x4008, 0}, {0x00000000, 0x98000000, 0x4003, 0}, {0x00000000, 0xe4900000, 0x400a, 0}, {0x00000000, 0xd0000000, 0x4002, 0},
    {0x00000000, 0xbd900000, 0xc00a, 0}, {0x00000000, 0x80000000, 0x4003, 0}, {0x00000000, 0xe2e00000, 0x400a, 0}, {0x00000000, 0xd0000000, 0x4002, 0},
    {0x00000000, 0xb2800000, 0xc008, 0}, {0x00000000, 0xd4000000, 0x4004, 0}, {0x00000000, 0xf0c00000, 0xc009, 0}, {0x00000000, 0x80000000, 0x4002, 0},
    {0x00000000, 0xc1c00000, 0x4008, 0}, {0x00000000, 0xcc000000, 0x4004, 0}, {0x00000000, 0xe3f00000, 0xc00a, 0}, {0x00000000, 0x80000000, 0x4001, 0},
    {0x00000000, 0xe3c00000, 0xc00a, 0}, {0x00000000, 0x84000000, 0x4004, 0}, {0x00000000, 0xc9900000, 0xc00a, 0}, {0x00000000, 0x80000000, 0x4004, 0},
    {0x00000000, 0xd7600000, 0xc009, 0}, {0x00000000, 0xa4000000, 0x4004, 0}, {0x00000000, 0xcae00000, 0x4009, 0}, {0x00000000, 0xf8000000, 0x4003, 0},
    {0x00000000, 0xe3a00000, 0x400a, 0}, {0x00000000, 0xa0000000, 0x4002, 0}, {0x00000000, 0xcb000000, 0xc008, 0}, {0x00000000, 0xc0000000, 0x4004, 0},
    {0x00000000, 0xa4e00000, 0xc00a, 0}, {0x00000000, 0xe4000000, 0x4004, 0}, {0x00000000, 0x9fc00000, 0x400a, 0}, {0x00000000, 0x90000000, 0x4004, 0},
    {0x00000000, 0xf9400000, 0xc008, 0}, {0x00000000, 0x80000000, 0x4001, 0}, {0x00000000, 0xa8400000, 0xc009, 0}, {0x00000000, 0xb8000000, 0x4004, 0},
    {0x00000000, 0xd9400000, 0x400a, 0}, {0x00000000, 0xf0000000, 0x4002, 0}, {0x00000000, 0x92600000, 0xc009, 0}, {0x00000000, 0xb0000000, 0x4004, 0},
    {0x00000000, 0x9c000000, 0xc009, 0}, {0x00000000, 0xc0000000, 0x4004, 0}, {0x00000000, 0xb2200000, 0x400a, 0}, {0x00000000, 0x80000000, 0x4003, 0},
    {0x00000000, 0xd3b00000, 0x400a, 0}, {0x00000000, 0xf0000000, 0x4002, 0}, {0x00000000, 0xcae00000, 0x400a, 0}, {0x00000000, 0xa0000000, 0x4004, 0},
    {0x00000000, 0xce100000, 0x400a, 0}, {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0xa9a00000, 0xc00a, 0}, {0x00000000, 0xb8000000, 0x4004, 0},
    {0x5449aa9c, 0x83ab0b66, 0x0000, 0}, {0x7be7e45d, 0x00009c45, 0x0001, 0}, {0x83c8af7f, 0x0d27bc8b, 0x0003, 0}, {0x9c9d5b45, 0x00006c6e, 0x0000, 0},
    {0x39bbae0c, 0x9dc599fd, 0x0003, 0}, {0xfdbd9c3f, 0x0002c5a5, 0x0000, 0}, {0x991e9b5b, 0x38b0b3b8, 0x0003, 0}, {0x1ae1b4a1, 0x00030588, 0x0001, 0},
    {0x2b98b0e9, 0xa54c9969, 0x0002, 0}, {0xbd5804d3, 0x000372b0, 0x0002, 0}, {0x19a401ff, 0x2a301e84, 0x0003, 0}, {0xbac61751, 0x00036079, 0x0002, 0},
    {0x3f82ba4e, 0xb434627c, 0x0002, 0}, {0xd7ba45b1, 0x0000792e, 0x0001, 0}, {0x1c3c305f, 0x173d4749, 0x0000, 0}, {0xec70ee13, 0x0003ae99, 0x0001, 0},
    {0x92f7fae9, 0xb3746faf, 0x0002, 0}, {0x6852ee43, 0x00030d68, 0x0000, 0}, {0xcb341687, 0x29871194, 0x0000, 0}, {0x37fe4fd1, 0x0000515c, 0x0001, 0},
    {0x34462baa, 0x991ba9a9, 0x0001, 0}, {0x30dbcf7d, 0x00004396, 0x0000, 0}, {0x9d2ec316, 0x07fdb41e, 0x0002, 0}, {0xf04d0fdd, 0x0000ef88, 0x0001, 0},
    {0xa9edaa8e, 0xa67e0a27, 0x0002, 0}, {0x62226301, 0x000357fc, 0x0002, 0}, {0x73f955f5, 0x3b9f3bf6, 0x0003, 0}, {0xa9e26457, 0x0001245e, 0x0002, 0},
    {0x087a25f5, 0xa955c54f, 0x0001, 0}, {0xbcc99dd5, 0x0000b064, 0x0000, 0}, {0xc636c062, 0x1cd938a0, 0x0002, 0}, {0xcea17791, 0x0000fb1a, 0x0000, 0},
    {0xac9aecaa, 0xd7dd1c6e, 0x4005, 0}, {0xfae170b2, 0xb536972f, 0x4004, 0}, {0x568810d8, 0x9989c553, 0x4005, 0}, {0x8f90a4c3, 0xa21ebb4a, 0x4001, 0},
    {0xf02885fe, 0x8ecd66ed, 0x3fff, 0}, {0x4df34de5, 0xf2e023f5, 0x3fff, 0}, {0xb7f0f9bd, 0xb7044740, 0x4005, 0}, {0x6d07e205, 0xf1608ef4, 0x4009, 0},
    {0x4364fe6f, 0xbb4cb7b5, 0x4005, 0}, {0xff6f8984, 0xcd8c2c76, 0x4006, 0}, {0xc81b5f0e, 0xaa2e01dc, 0x4005, 0}, {0xcecb45f3, 0x87b5adb7, 0x4005, 0},
    {0x5a9a1d2d, 0xd38cf501, 0x3fff, 0}, {0x3a1a5134, 0xf922e2c3, 0x4000, 0}, {0x6cb3ca82, 0x8c8f8aa1, 0x3fff, 0}, {0x9da379ac, 0xefeaaa2f, 0x4009, 0},
    {0x390c2d83, 0xf8ba5cc5, 0x4003, 0}, {0x1dea7d51, 0xc63ebde8, 0x4002, 0}, {0x44eaa507, 0x909092d1, 0x3fff, 0}, {0xc27635ae, 0x93fad5a4, 0x4000, 0},
    {0xc0eca3c0, 0x9499bd9b, 0x4005, 0}, {0x729b7181, 0xb90aaebb, 0x4006, 0}, {0x703d5b76, 0xb4204715, 0x4003, 0}, {0xba04d3c1, 0x8a8cbd4e, 0x4007, 0},
    {0xbfa22582, 0xbf5397cd, 0x4000, 0}, {0xfeed013e, 0x823407ff, 0x4005, 0}, {0x44fe932b, 0xe6fa72db, 0x4005, 0}, {0x0c8fd263, 0xc51241bc, 0x4009, 0},
    {0x85317550, 0xf13b1ab9, 0x4005, 0}, {0x311b4966, 0xf251e20e, 0x4009, 0}, {0x2793aa22, 0x86a40be3, 0x3fff, 0}, {0x961ba2b9, 0xfdd7677c, 0x4007, 0},
    {0xc263acbe, 0xdb55d96d, 0x4009, 0}, {0x14f60479, 0x844afd5f, 0x4001, 0}, {0xbaf5c60b, 0xcc1c630d, 0x4007, 0}, {0x93c36912, 0x950fc1f4, 0x4001, 0},
    {0x423383cf, 0xdc275936, 0x4006, 0}, {0x9df9bcf6, 0xa6270d0e, 0x4003, 0}, {0x49bb7766, 0x9606a12d, 0x4007, 0}, {0x2360ea23, 0x98a41670, 0x4003, 0},
};
static const sy_x80 sy_in_ints[48] = {
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x8000, 0}, {0x00000001, 0x00000000, 0x0000, 0}, {0x00000001, 0x00000000, 0x8000, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000005, 0xa0000000, 0x7fff, 0},
    {0x00000000, 0x40000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3ffe, 0}, {0x00000000, 0x80000000, 0xbffe, 0}, {0x00000000, 0xc0000000, 0x3fff, 0},
    {0x00000000, 0xc0000000, 0xbfff, 0}, {0x00000000, 0xa0000000, 0x4000, 0}, {0x00000000, 0xa0000000, 0xc000, 0}, {0x00000000, 0xe0000000, 0x4000, 0},
    {0x00000000, 0xe0000000, 0xc000, 0}, {0xffffffff, 0xffffffff, 0x3ffe, 0}, {0xffffffff, 0xffffffff, 0x3ffd, 0}, {0x00000001, 0x80000000, 0x3ffe, 0},
    {0x00000001, 0xc0000000, 0x3fff, 0}, {0xffffffff, 0xbfffffff, 0x3fff, 0}, {0x00000000, 0xffff0000, 0x400d, 0}, {0x00000000, 0x80008000, 0x400e, 0},
    {0x00000000, 0xfffe0000, 0x400d, 0}, {0x00000000, 0x80000000, 0x400e, 0}, {0x00000000, 0x80010000, 0x400e, 0}, {0x00000000, 0xffffffff, 0x401d, 0},
    {0x00000000, 0xfffffffe, 0x401d, 0}, {0x00000000, 0x80000000, 0x401e, 0}, {0xffffffff, 0xffffffff, 0x403d, 0}, {0x00000000, 0x80000000, 0x403e, 0},
    {0x00000001, 0x80000000, 0x403d, 0}, {0x00000000, 0xffff0000, 0xc00d, 0}, {0x00000000, 0x80008000, 0xc00e, 0}, {0x00000000, 0xfffe0000, 0xc00d, 0},
    {0x00000000, 0x80000000, 0xc00e, 0}, {0x00000000, 0x80010000, 0xc00e, 0}, {0x00000000, 0xffffffff, 0xc01d, 0}, {0x00000000, 0xfffffffe, 0xc01d, 0},
    {0x00000000, 0x80000000, 0xc01e, 0}, {0xffffffff, 0xffffffff, 0xc03d, 0}, {0x00000000, 0x80000000, 0xc03e, 0}, {0x00000001, 0x80000000, 0xc03d, 0},
    {0xffffffff, 0xffffffff, 0x403c, 0}, {0x00000005, 0x80000000, 0x403b, 0}, {0x8a534574, 0xa1d3a020, 0xc006, 0}, {0xd9a5e70c, 0xcf69decd, 0x3fff, 0},
};
static const sy_x80 sy_in_prec[96] = {
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fe7, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0x3fe7, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fca, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0x3fca, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fbf, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0x80000000, 0x3fbf, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0xc0000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x4000, 0}, {0x00000000, 0xc0000000, 0x4000, 0},
    {0x00000000, 0x80000100, 0x3fff, 0}, {0x00000000, 0x80000080, 0x3fff, 0}, {0x00000400, 0x80000000, 0x3fff, 0}, {0x00000200, 0x80000000, 0x3fff, 0},
    {0x23456789, 0x00000001, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x23456789, 0x00000001, 0x0000, 0}, {0x23456789, 0x00000001, 0x0000, 0},
    {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x80000000, 0x3ffe, 0}, {0xffffffff, 0xffffffff, 0x7ffe, 0}, {0xffffffff, 0xffffffff, 0x7ffe, 0},
    {0xffffffff, 0xffffffff, 0x7ffe, 0}, {0x00000000, 0x80000000, 0x4000, 0}, {0x00000000, 0x80000000, 0x0001, 0}, {0x00000000, 0x80000000, 0x0001, 0},
    {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xffff, 0}, {0x00000000, 0x80000000, 0x7fff, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x00000000, 0x0000, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000000, 0x00000000, 0x0000, 0},
    {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000005, 0xa0000000, 0x7fff, 0}, {0x00000005, 0xa0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x80000000, 0x3fff, 0}, {0x00000001, 0xc0000000, 0x7fff, 0}, {0x00000000, 0x80000000, 0xbfff, 0}, {0x00000000, 0x80000000, 0x3fff, 0},
    {0x00000000, 0x40000000, 0x3fff, 0}, {0x00000000, 0x80000000, 0x3fff, 0}, {0x2e032975, 0xf23610b6, 0x43fe, 0}, {0x99f0ee89, 0xaef84314, 0x4000, 0},
    {0x8d1e252a, 0xaf5a6861, 0x3c01, 0}, {0x2fabb049, 0x8b15dead, 0x4009, 0}, {0x529457e5, 0x8b1b227a, 0x407e, 0}, {0xbf3decc4, 0xf133bb77, 0x4000, 0},
    {0x6d930679, 0xb7afbbaf, 0x3f81, 0}, {0x38104d2d, 0x999e2c61, 0x4009, 0}, {0x089f912d, 0xf28ec4ec, 0xc000, 0}, {0xd69aab4c, 0xf03ad8ef, 0x4004, 0},
    {0xb92571a2, 0xebb3dbe0, 0xbffd, 0}, {0x098c461e, 0xae93000f, 0x3fff, 0}, {0x1976d077, 0xb5aabaa3, 0x4004, 0}, {0xf55cd6a5, 0xbf1829e2, 0x3ffc, 0},
    {0xd2c959d5, 0x8c4fca94, 0xc005, 0}, {0xf0caaa18, 0x8ccb8866, 0xc000, 0}, {0xe4ed35d1, 0xf4ab02a1, 0xbffa, 0}, {0xb8e2980a, 0xdde6f8d8, 0x4005, 0},
    {0x6f07b2e6, 0xad4da446, 0xbfff, 0}, {0xf0da7177, 0xe80e76b0, 0xc003, 0}, {0x6b6703fe, 0xf9fdfbef, 0x3ffe, 0}, {0xf440587d, 0xeca68ff6, 0xbff9, 0},
    {0x93c7876e, 0xd77d1751, 0x4004, 0}, {0xbc3a0c50, 0xa9697409, 0xbffd, 0}, {0xb2cbe6ed, 0xfc490569, 0x3ffd, 0}, {0xe4b4d24d, 0xd0693fdf, 0xc000, 0},
    {0xc02164bf, 0x97ff4589, 0x4001, 0}, {0x7ad680a4, 0xa8e27b66, 0xbffe, 0}, {0x0dcb48f5, 0xa83e5a8f, 0x3ffd, 0}, {0xef2b2872, 0xe377e47b, 0xc000, 0},
    {0xadb47655, 0xa23fd80a, 0xbffd, 0}, {0x7aee98bd, 0x9a9e119c, 0x3ffd, 0}, {0x92b59361, 0xacdb1503, 0xbff9, 0}, {0xc2d5c8d1, 0x9371f8b3, 0xc004, 0},
    {0xa10c7a20, 0xdfebafcf, 0xbffa, 0}, {0x5f0d82ad, 0xe29916b8, 0xbffb, 0}, {0xaf3d4241, 0x8b9aac32, 0x3ffd, 0}, {0x411651fd, 0xd0cf27ec, 0x3ffb, 0},
    {0x2dd2c4c7, 0xf609c0f1, 0x3ffb, 0}, {0xecfe277f, 0xcc06c948, 0xbff9, 0}, {0xc52cda78, 0xe4d90610, 0x3ffe, 0}, {0x61a86cf6, 0xd8c30528, 0x3ff9, 0},
    {0x822cc8ee, 0x817b1879, 0xbffd, 0}, {0x80221519, 0x8b33958a, 0xc003, 0}, {0x9d35e281, 0xde387c8d, 0xbffe, 0}, {0x61d45a7e, 0x9cfbfc0d, 0xc000, 0},
};
static const uint32_t sy_in_floats[80] = {
    0x00000001, 0x00000001, 0x007fffff, 0x00000001, 0x007fffff, 0x3f000000, 0x00800000, 0x3f000000, 0x00800000, 0x3f7fffff,
    0x00800001, 0x80800000, 0x80000001, 0x3f800000, 0x00000001, 0x7f7fffff, 0x7f7fffff, 0x7f7fffff, 0x7f7fffff, 0x73000000,
    0x7f800000, 0xff800000, 0x7f800000, 0x00000000, 0x00000000, 0x00000000, 0x80000000, 0x00000000, 0x00000000, 0x80000000,
    0x3f800000, 0x00000000, 0xbf800000, 0x80000000, 0x7fc00001, 0x7fc00002, 0x7fa00001, 0x7fc00002, 0x7fc00001, 0x7fa00002,
    0x7fa00001, 0x7fa00002, 0x3f800000, 0x7fc00003, 0xffc00004, 0x3f800000, 0x3f800000, 0x7fa00005, 0xff800001, 0x3f800000,
    0xbf800000, 0x3f800000, 0x80000000, 0x80000000, 0x3f800000, 0x33800000, 0x3f800000, 0x33800001, 0x3f800001, 0x33800000,
    0x3f800000, 0x40400000, 0x1f800000, 0x1f800000, 0x20000000, 0x1f800000, 0x00800000, 0x40000000, 0x007fffff, 0x3f800001,
    0x5f3504f3, 0x5f3504f3, 0x7f7fffff, 0x3f800001, 0xbfd8b7bd, 0x34967aa0, 0xc35cc927, 0xc1cc4968, 0xb851f629, 0xc1f99a1d,
};
static const uint32_t sy_in_cvtf[24] = {
    0x3f000000, 0xbf000000, 0x3fc00000, 0xbfc00000, 0x40200000, 0xc0200000, 0x3effffff, 0x3f000001, 0x4effffff, 0x4f000000,
    0xcf000000, 0xcf000001, 0x00000001, 0x80000000, 0x7f800000, 0x7fc00000, 0x7fa00000, 0x4b7fffff, 0x4b000001, 0xcb000001,
    0x4a800001, 0x42f6e979, 0xc2f6e979, 0x3f7fffff,
};
static const uint32_t sy_in_cvti[8] = {
    0x00000001, 0x00ffffff, 0x01000001, 0x01000003, 0x7fffffff, 0x80000000, 0xffffffff, 0xfeffffff,
};
// ==== end of inputs ====

// ---------------------------------------------------------------- ground
static volatile uint32_t *const sy_gpu = (volatile uint32_t *)0xFD000000u;
static uint32_t sy_g(uint32_t offset) { return sy_gpu[offset / 4]; }
static inline uint64_t sy_tsc(void)
{
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}
static inline uint32_t sy_t(void)
{
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    (void)hi;
    return lo;
}
#define SY_US(n) ((uint32_t)(n) * 733u) // TSC ticks
#define SY_MS(n) ((uint32_t)(n) * 733333u)
static inline uint8_t sy_in8(uint16_t port) { uint8_t v; __asm__ __volatile__("inb %%dx, %%al" : "=a"(v) : "d"(port)); return v; }
static inline uint16_t sy_in16(uint16_t port) { uint16_t v; __asm__ __volatile__("inw %%dx, %%ax" : "=a"(v) : "d"(port)); return v; }
static inline uint32_t sy_in32(uint16_t port) { uint32_t v; __asm__ __volatile__("inl %%dx, %%eax" : "=a"(v) : "d"(port)); return v; }
static inline void sy_out8(uint16_t port, uint8_t v) { __asm__ __volatile__("outb %%al, %%dx" : : "a"(v), "d"(port)); }
static inline void sy_out32(uint16_t port, uint32_t v) { __asm__ __volatile__("outl %%eax, %%dx" : : "a"(v), "d"(port)); }
static inline uint32_t sy_irq_off(void)
{
    uint32_t flags;
    __asm__ __volatile__("pushfl\n\tpopl %0\n\tcli" : "=r"(flags) : : "memory");
    return flags;
}
static inline void sy_irq_on(uint32_t flags) { __asm__ __volatile__("pushl %0\n\tpopfl" : : "r"(flags) : "memory", "cc"); }
static void sy_spin(uint32_t ticks)
{
    const uint32_t start = sy_t();
    while (sy_t() - start < ticks) {}
}
static uint32_t sy_pci(int bus, int device, int function, int offset)
{
    ULONG value = 0xffffffff;
    HalReadWritePCISpace(bus, device | function << 5, offset, &value, 4, FALSE);
    return value;
}
static uint16_t sy_pm(void) // the power management I/O block (8000h)
{
    // A console has the base at the LPC bridge's 84h and reads its BAR0 (10h) as 0; some emulators have it at 10h only.
    static uint16_t base;
    if (!base) base = (uint16_t)(sy_pci(0, 1, 0, 0x84) & 0xff00);
    if (!base) base = (uint16_t)(sy_pci(0, 1, 0, 0x10) & 0xff00);
    if (!base) base = 0x8000;
    return base;
}
// The TSC just after the PM timer (3.375 MHz) ticked.
static void sy_tick(uint64_t *tsc, uint32_t *pm)
{
    const uint16_t port = sy_pm() + 8;
    const uint32_t flags = sy_irq_off();
    const uint32_t first = sy_in32(port);
    uint32_t now = first;
    for (int n = 0; n < 100000 && now == first; n++) { now = sy_in32(port); *tsc = sy_tsc(); }
    sy_irq_on(flags);
    *pm = now;
}
static void sy_tick_line(const char *label)
{
    uint64_t tsc = 0;
    uint32_t pm;
    sy_tick(&tsc, &pm);
    data("%s tsc %08X%08X pm %08X\r\n", label, (unsigned)(tsc >> 32), (unsigned)tsc, (unsigned)pm);
}
static uint32_t sy_hash(const sy_x80 *in, int n)
{
    uint32_t h = 0x811c9dc5u;
    for (int k = 0; k < n; k++) {
        const uint32_t w[3] = {in[k].lo, in[k].hi, in[k].se};
        for (int i = 0; i < 3; i++)
            for (int b = 0; b < 32; b += 8) h = (h ^ (w[i] >> b & 255)) * 0x01000193u;
    }
    return h;
}

// ---------------------------------------------------------------- sy_cpuid: the processor
static void sy_cpuid(void)
{
    if (!section_begin("sy_cpuid")) return;
    uint32_t highest = 0;
    for (uint32_t leaf = 0; leaf <= 2; leaf++) { // 3 would be a serial number: never read
        uint32_t a, b, c, d;
        if (leaf > highest && leaf) break;
        __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(0));
        if (!leaf) highest = a;
        data("cpuid %u %08X %08X %08X %08X\r\n", (unsigned)leaf, (unsigned)a, (unsigned)b, (unsigned)c, (unsigned)d);
    }
    static uint8_t image[512 + 16];
    uint32_t *const fx = (uint32_t *)(((uintptr_t)image + 15) & ~15u);
    uint32_t cr0, cr4, flags, csr;
    uint16_t cw;
    __asm__ __volatile__("fxsave (%0)" : : "r"(fx) : "memory");
    __asm__ __volatile__("movl %%cr0, %0" : "=r"(cr0));
    __asm__ __volatile__("movl %%cr4, %0" : "=r"(cr4));
    __asm__ __volatile__("pushfl\n\tpopl %0" : "=r"(flags));
    __asm__ __volatile__("stmxcsr %0" : "=m"(csr));
    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
    data("mxcsr %08X mask %08X cw %04X cr0 %08X cr4 %08X eflags %08X\r\n", (unsigned)csr, (unsigned)fx[7], cw, (unsigned)cr0,
         (unsigned)cr4, (unsigned)flags);
    data_words("fxsave", fx, 8);
    uint32_t pairs[16], pm[64];
    const uint32_t off = sy_irq_off();
    for (int k = 0; k < 16; k++) {
        const uint32_t a = sy_t();
        pairs[k] = sy_t() - a;
    }
    const uint32_t start = sy_t();
    for (int k = 0; k < 64; k += 2) { pm[k] = sy_in32(sy_pm() + 8); pm[k + 1] = sy_t() - start; }
    sy_irq_on(off);
    data_words("rdtsc_pairs", pairs, 16);
    data_words("pm_then_tsc", pm, 64);
    for (int k = 0; k < 5; k++) {
        if (k) timed_sleep(500);
        sy_tick_line("tick");
    }
    data("kernel frequency %u tick_increment %u\r\n", (unsigned)KeQueryPerformanceFrequency(), (unsigned)KeTimeIncrement);
    for (int k = 0; k < 4; k++) {
        const uint32_t f = sy_irq_off();
        const uint32_t lo = (uint32_t)KeQueryPerformanceCounter(), p = sy_in32(sy_pm() + 8);
        sy_irq_on(f);
        data("counter %08X pm %08X\r\n", (unsigned)lo, (unsigned)p);
    }
    section_end("sy_cpuid");
}

// ---------------------------------------------------------------- sy_vblank: the display's clock
// sy_video also writes the preamble's video lines.
typedef struct { uint32_t t, v; } sy_point;
#define SY_TRACE 2048
static sy_point sy_trace[SY_TRACE];
#define SY_RASTER 0x600808u
static void sy_video_registers(void)
{
    static const uint32_t offsets[] = {
        0x600800, 0x600804, 0x600808, 0x60080c, 0x600810, 0x600100, 0x600140, 0x680500, 0x680504, 0x680508, 0x68050c, 0x680600,
        0x680800, 0x680804, 0x680808, 0x68080c, 0x680810, 0x680814, 0x680818, 0x680820, 0x680824, 0x680828, 0x68082c, 0x680830,
        0x680834, 0x680838, 0x680848, 0x68084c, 0x680880, 0x680884, 0x680888, 0x68088c, 0x680890, 0x680894, 0x680898, 0x68089c,
#ifndef PROBE_EMULATOR
        0x600830, 0x600834, 0x600838, 0x60083c, 0x600840, 0x600844, 0x600848, 0x60084c, 0x600850, 0x600854, 0x600858, 0x60085c, 0x600860,
#endif
    };
    for (unsigned k = 0; k < sizeof offsets / 4; k++)
        data("%06X=%08X%s", (unsigned)offsets[k], (unsigned)sy_g(offsets[k]), k % 4 == 3 || k + 1 == sizeof offsets / 4 ? "\r\n" : " ");
}
// tag, then the registers, the raster register's changes over two frames (all of them with "full"; else those that
// are not the next line, and each 64th line), 61 vblanks, where the vblank interrupt latches, and the field pin.
static void sy_video(const char *tag, int full)
{
    const VIDEO_MODE mode = XVideoGetMode();
    data("%s mode %dx%dx%d@%d encoder %08X pack %u\r\n", tag, mode.width, mode.height, mode.bpp, mode.refresh,
         (unsigned)XVideoGetEncoderSettings(), (unsigned)(XVideoGetEncoderSettings() & 0xff));
    sy_video_registers();
    if (full) {
        uint32_t w[32];
        for (int k = 0; k < 16; k++) w[k] = sy_g(0x600804);
        for (int k = 16; k < 32; k++) { sy_spin(SY_US(970)); w[k] = sy_g(0x600804); }
        data_words("600804", w, 32);
    }
    unsigned n = 0;
    uint32_t last = ~0u, start = sy_t();
    for (;;) {
        const uint32_t v = sy_g(SY_RASTER), t = sy_t() - start;
        if (v != last && n < SY_TRACE) { sy_trace[n].t = t; sy_trace[n++].v = v; }
        last = v;
        if (t > SY_MS(full ? 36 : 84) || n == SY_TRACE) break;
    }
    unsigned kept = 0;
    uint32_t before = 0;
    data("%s raster changes %u\r\n", tag, n);
    for (unsigned k = 0; k < n; k++) {
        if (!full && k && sy_trace[k].v == sy_trace[k - 1].v + 1 && (sy_trace[k].v & 63)) continue;
        data("%X,%X%s", (unsigned)(sy_trace[k].t - before), (unsigned)sy_trace[k].v, ++kept % 12 ? " " : "\r\n");
        before = sy_trace[k].t;
    }
    data("\r\n");
    // 61 vblanks: the TSC when bit 16 was first seen set, with how long before that it was last seen clear, and when
    // the line number was first seen to fall.
    static uint32_t rise[61], gap[61], wrap[61];
    unsigned rises = 0, wraps = 0;
    uint32_t rise_line = 0, previous = 0;
    sy_tick_line("first");
    start = sy_t();
    last = sy_g(SY_RASTER);
    for (;;) {
        const uint32_t v = sy_g(SY_RASTER), t = sy_t() - start;
        if ((v & 0x10000) && !(last & 0x10000) && rises < 61) { rise_line = v; rise[rises] = t; gap[rises++] = t - previous; }
        if ((v & 0x7ff) < (last & 0x7ff) && wraps < 61) wrap[wraps++] = t;
        last = v;
        previous = t;
        if ((rises == 61 && wraps == 61) || t > SY_MS(1400)) break;
    }
    sy_tick_line("last");
    data_words("rise", rise, rises);
    data_words("rise_gap", gap, rises);
    data_words("wrap", wrap, wraps);
    // Where the CRTC's interrupt latches: interrupts off from 8 lines before the vblank bit (from anywhere, if it
    // never rose).
    for (int k = 0; k < 4; k++) {
        const uint32_t target = ((rise_line & 0x7ff) - 8) & 0x7ff;
        start = sy_t();
        while (rises && (sy_g(SY_RASTER) & 0x7ff) != target && sy_t() - start < SY_MS(60)) {}
        uint32_t raster = 0, t = 0, after = 0;
        int seen = 0;
        const uint32_t flags = sy_irq_off();
        const uint32_t begin = sy_t();
        const uint32_t first = sy_g(0x600100);
        while (t < (rises ? SY_US(1500) : SY_MS(18))) {
            const uint32_t r = sy_g(SY_RASTER);
            const uint32_t pending = sy_g(0x600100);
            t = sy_t() - begin;
            if (pending & 1) { raster = r; after = sy_g(SY_RASTER); seen = 1; break; }
        }
        sy_irq_on(flags);
        data("intr target %X first %X seen %d before %X after %X t %X\r\n", (unsigned)target, (unsigned)first, seen, (unsigned)raster,
             (unsigned)after, (unsigned)t);
    }
    // PM C0h (GPIO 0) bit 5: the encoder's field pin.
    n = 0;
    unsigned reads = 0, high = 0;
    last = ~0u;
    start = sy_t();
    for (;;) {
        const uint32_t v = sy_in8(sy_pm() + 0xc0), r = sy_g(SY_RASTER), t = sy_t() - start;
        reads++;
        high += v >> 5 & 1;
        if (v != last && n < 48) { sy_trace[n].t = t; sy_trace[n++].v = v << 24 | (r & 0xffffff); }
        last = v;
        if (t > SY_MS(150)) break;
    }
    data("pin reads %u high %u changes", reads, high);
    for (unsigned k = 0; k < n; k++) data(" %X,%08X", (unsigned)sy_trace[k].t, (unsigned)sy_trace[k].v);
    data("\r\n");
    if (full && rises == 61) out("vblank period %u TSC ticks", (unsigned)((rise[60] - rise[0]) / 60));
}
static void sy_vblank(void)
{
    if (!section_begin("sy_vblank")) return;
    sy_video("current", 1);
    section_end("sy_vblank");
}
// fields: 600 periods of the raster line counter, against the TSC and the ACPI timer.
static void sy_fields(void)
{
    if (!section_begin("fields")) return;
    uint64_t first = 0, last = 0, first_pm = 0, last_pm = 0;
    uint32_t before = sy_g(SY_RASTER) & 0x7ff, most = 0;
    int fields = -1;
    const uint64_t start = sy_tsc();
    while (fields < 600) {
        const uint32_t line = sy_g(SY_RASTER) & 0x7ff;
        const uint64_t now = sy_tsc();
        if (line > most) most = line;
        if (line + 100 < before) { // the counter went back to the top
            fields++;
            last = now;
            last_pm = KeQueryPerformanceCounter();
            if (!fields) { first = last; first_pm = last_pm; }
        }
        before = line;
        if (now - start > 733000000ull * 20) break; // a counter that stands still
    }
    const uint64_t cycles = last - first, ticks = last_pm - first_pm;
    out("fields: %d, last line %u", fields, (unsigned)most);
    if (fields > 0)
        out("fields: cycles %u + %u e6, ticks %u", (unsigned)(cycles % 1000000), (unsigned)(cycles / 1000000), (unsigned)ticks);
    section_end("fields");
}
// Only the current video mode is measured: setting the console's other modes and back locked a console hard.

// ---------------------------------------------------------------- sy_ptimer: PTIMER
static void sy_ptimer(void)
{
    if (!section_begin("sy_ptimer")) return;
    static const uint32_t offsets[] = {0x9200, 0x9210, 0x9400, 0x9410, 0x9420, 0x9100, 0x9140, 0x680500, 0x68050c, 0x200};
    for (unsigned k = 0; k < sizeof offsets / 4; k++) data("%06X=%08X ", (unsigned)offsets[k], (unsigned)sy_g(offsets[k]));
    data("\r\n");
    static uint32_t w[256];
    uint32_t flags = sy_irq_off();
    uint32_t start = sy_t();
    for (int k = 0; k < 256; k += 2) { w[k] = sy_g(0x9400); w[k + 1] = sy_t() - start; }
    sy_irq_on(flags);
    data_words("time0_then_tsc", w, 256);
    for (int k = 0; k < 6; k++) {
        if (k) timed_sleep(200);
        uint32_t low, next, high;
        flags = sy_irq_off();
        low = next = sy_g(0x9400);
        uint64_t tsc = sy_tsc();
        for (int n = 0; n < 100000 && next == low; n++) { next = sy_g(0x9400); tsc = sy_tsc(); }
        high = sy_g(0x9410);
        const uint32_t pm = sy_in32(sy_pm() + 8);
        sy_irq_on(flags);
        data("sample time1 %08X time0 %08X tsc %08X%08X pm %08X\r\n", (unsigned)high, (unsigned)next, (unsigned)(tsc >> 32), (unsigned)tsc,
             (unsigned)pm);
    }
    section_end("sy_ptimer");
}

// ---------------------------------------------------------------- sy_access: what an access costs
enum { SY_NONE, SY_R8, SY_R16, SY_R32, SY_W8, SY_W32, SY_WR32, SY_I8, SY_I16, SY_I32, SY_O8, SY_CFG, SY_NT };
enum { SY_ALWAYS, SY_APU, SY_ACI, SY_USB0, SY_USB1, SY_NIC, SY_IDE, SY_BM, SY_SMB };
typedef struct { const char *name; uint8_t kind, gate, emulated; uint16_t n; uint32_t address; } sy_access_row;
static uint32_t sy_gate[9]; // 1: the device decodes (its PCI command enables it)
static uint16_t sy_bm_port, sy_smb_port;
static void sy_gates(void)
{
    sy_gate[SY_ALWAYS] = 1;
    sy_gate[SY_APU] = sy_pci(0, 5, 0, 4) >> 1 & 1;
    sy_gate[SY_ACI] = sy_pci(0, 6, 0, 4) >> 1 & 1;
    sy_gate[SY_USB0] = sy_pci(0, 2, 0, 4) >> 1 & 1;
    sy_gate[SY_USB1] = sy_pci(0, 3, 0, 4) >> 1 & 1;
    sy_gate[SY_NIC] = sy_pci(0, 4, 0, 4) >> 1 & 1;
    sy_gate[SY_IDE] = sy_pci(0, 9, 0, 4) & 1;
    sy_bm_port = (uint16_t)(sy_pci(0, 9, 0, 0x20) & 0xfff0);
    sy_gate[SY_BM] = sy_gate[SY_IDE] && sy_bm_port;
    sy_smb_port = (uint16_t)(sy_pci(0, 1, 1, 0x14) & 0xfff0);
    sy_gate[SY_SMB] = (sy_pci(0, 1, 1, 4) & 1) && sy_smb_port;
}
static uint32_t sy_access_time(const sy_access_row *row, uint32_t address)
{
    volatile uint32_t *const p = (volatile uint32_t *)address;
    const uint16_t port = (uint16_t)address;
    uint32_t value = 0, saved = 0;
    const unsigned n = row->n;
    switch (row->kind) { // what a write puts back, read outside the measured time
        case SY_W8: value = *(volatile uint8_t *)p; break;
        case SY_W32: case SY_WR32: value = *p; break;
        case SY_O8: value = port == 0x21 ? sy_in8(port) : port == 0x70 ? 0x0a : 0; break; // the PIC's mask; RTC index A; a PIT latch or port 80h: 0
        case SY_CFG: saved = sy_in32(0xcf8); break;
        default: break;
    }
    const uint32_t start = sy_t();
    // Loops in assembly: the build is not optimized.
#define SY_LOOP(body, ...) do { unsigned left = n; __asm__ __volatile__("1:\n\t" body "\n\tdecl %0\n\tjnz 1b" : "+r"(left) : __VA_ARGS__); } while (0)
    switch (row->kind) {
        case SY_NONE: SY_LOOP("", "r"(p) : "cc"); break;
        case SY_R8: SY_LOOP("movb (%1), %%al", "r"(p) : "eax", "cc", "memory"); break;
        case SY_R16: SY_LOOP("movw (%1), %%ax", "r"(p) : "eax", "cc", "memory"); break;
        case SY_R32: SY_LOOP("movl (%1), %%eax", "r"(p) : "eax", "cc", "memory"); break;
        case SY_W8: SY_LOOP("movb %%al, (%1)", "r"(p), "a"(value) : "cc", "memory"); break;
        case SY_W32: SY_LOOP("movl %2, (%1)", "r"(p), "r"(value) : "cc", "memory"); break;
        case SY_WR32: SY_LOOP("movl %2, (%1)\n\tmovl (%1), %%eax", "r"(p), "r"(value) : "eax", "cc", "memory"); break;
        case SY_I8: SY_LOOP("inb %%dx, %%al", "d"(port) : "eax", "cc"); break;
        case SY_I16: SY_LOOP("inw %%dx, %%ax", "d"(port) : "eax", "cc"); break;
        case SY_I32: SY_LOOP("inl %%dx, %%eax", "d"(port) : "eax", "cc"); break;
        case SY_O8: SY_LOOP("outb %%al, %%dx", "d"(port), "a"(value) : "cc"); break;
        case SY_CFG:
            SY_LOOP("movl %1, %%eax\n\tmovl $0xcf8, %%edx\n\toutl %%eax, %%dx\n\tmovb $0xfc, %%dl\n\tinl %%dx, %%eax", "r"(address) : "eax", "edx", "cc");
            break;
        case SY_NT: // 16-byte non-temporal stores over 4 KB, again and again
            SY_LOOP("movl %0, %%eax\n\tandl $255, %%eax\n\tshll $4, %%eax\n\tmovntps %%xmm0, (%1,%%eax)", "r"(p) : "eax", "cc", "memory");
            __asm__ __volatile__("sfence");
            break;
        default: break;
    }
    const uint32_t took = sy_t() - start;
    if (row->kind == SY_CFG) sy_out32(0xcf8, saved);
    if (row->kind == SY_O8 && port == 0x43) { sy_in8(0x40); sy_in8(0x40); } // the latched count
    return took;
}
static void sy_access(void)
{
    if (!section_begin("sy_access")) return;
    static uint32_t cached[8];
    uint32_t page_p, wc_p;
    volatile uint8_t *const uncached = alloc_aligned(0x1000, 0x1000, &page_p);
    volatile uint8_t *const combined = raster_alloc(0x1000, &wc_p);
    sy_gates();
    const sy_access_row rows[] = {
        // name, what, gate, also in the emulator, accesses, address
        {"none", SY_NONE, 0, 1, 1000, 0},
        {"ram_wb_r", SY_R32, 0, 1, 1000, (uint32_t)cached},
        {"ram_wb_w", SY_W32, 0, 1, 1000, (uint32_t)cached},
        {"ram_uc_r", SY_R32, 0, 1, 1000, (uint32_t)uncached},
        {"ram_uc_w", SY_W32, 0, 1, 1000, (uint32_t)uncached},
        {"ram_wc_r", SY_R32, 0, 1, 1000, (uint32_t)combined},
        {"ram_wc_w", SY_W32, 0, 1, 1000, (uint32_t)combined},
        {"ram_movntps", SY_NT, 0, 1, 1024, (uint32_t)combined},
        {"gpu_pmc", SY_R32, 0, 1, 1000, 0xfd000000},
        {"gpu_pmc_intr", SY_R32, 0, 1, 1000, 0xfd000100},
        {"gpu_ptimer", SY_R32, 0, 1, 1000, 0xfd009400},
        {"gpu_pfifo", SY_R32, 0, 1, 1000, 0xfd003214},
        {"gpu_user_get", SY_R32, 0, 1, 1000, 0xfd800044},
        {"gpu_user_ref", SY_R32, 0, 1, 1000, 0xfd800048},
        {"gpu_pgraph", SY_R32, 0, 1, 1000, 0xfd400700},
        {"gpu_pfb", SY_R32, 0, 1, 1000, 0xfd10020c},
        {"gpu_pcrtc", SY_R32, 0, 1, 1000, 0xfd600808},
        {"gpu_pcrtc_8", SY_R8, 0, 1, 1000, 0xfd600808},
        {"gpu_pramdac", SY_R32, 0, 1, 1000, 0xfd680500},
        {"gpu_prmcio_8", SY_R8, 0, 1, 1000, 0xfd6013d4},
        {"gpu_pramin", SY_R32, 0, 1, 1000, 0xfd700000},
        {"gpu_pbus_cfg", SY_R32, 0, 1, 1000, 0xfd001800},
        {"gpu_put_w", SY_W32, 0, 1, 1000, 0xfd800040},
        {"gpu_put_wr", SY_WR32, 0, 1, 1000, 0xfd800040},
        {"gpu_pcrtc_w", SY_W32, 0, 1, 1000, 0xfd60080c},
        {"gpu_pcrtc_wr", SY_WR32, 0, 1, 1000, 0xfd60080c},
        {"apu_r", SY_R32, SY_APU, 1, 1000, 0xfe801100},
        {"apu_xgscnt", SY_R32, SY_APU, 1, 1000, 0xfe80200c},
        {"apu_w", SY_W32, SY_APU, 1, 1000, 0xfe801004},
        {"apu_wr", SY_WR32, SY_APU, 1, 1000, 0xfe801004},
        {"aci_r", SY_R32, SY_ACI, 1, 1000, 0xfec00110},
        {"aci_civ_8", SY_R8, SY_ACI, 1, 1000, 0xfec00114},
        {"aci_sta", SY_R32, SY_ACI, 1, 1000, 0xfec00130},
        {"aci_w", SY_W32, SY_ACI, 1, 1000, 0xfec00110},
        {"usb0_r", SY_R32, SY_USB0, 1, 1000, 0xfed0003c},
        {"usb0_w", SY_W32, SY_USB0, 1, 1000, 0xfed00044},
        {"usb0_wr", SY_WR32, SY_USB0, 1, 1000, 0xfed00044},
        {"usb1_r", SY_R32, SY_USB1, 1, 1000, 0xfed08000},
        {"nic_r", SY_R32, SY_NIC, 1, 1000, 0xfef00000},
        {"pm_timer_32", SY_I32, 0, 1, 1000, 8},
        {"pm_status_16", SY_I16, 0, 1, 1000, 0},
        {"pm_gpio_8", SY_I8, 0, 1, 1000, 0xc0},
        {"smbus_8", SY_I8, SY_SMB, 1, 1000, 0},
        {"ide_bm_8", SY_I8, SY_BM, 1, 1000, 2},
        {"ide_bm_32", SY_I32, SY_BM, 1, 1000, 4},
        {"ide_alt_8", SY_I8, SY_IDE, 1, 1000, 0x3f6},
        {"pic_imr_8", SY_I8, 0, 1, 1000, 0x21},
        {"pic_imr_w", SY_O8, 0, 1, 1000, 0x21},
        {"pic_elcr_8", SY_I8, 0, 1, 1000, 0x4d0},
        {"pit_8", SY_I8, 0, 1, 500, 0x40}, // an even count: both bytes
        {"pit_latch_w", SY_O8, 0, 1, 500, 0x43},
        {"port61_8", SY_I8, 0, 0, 500, 0x61},
        {"rtc_index_w", SY_O8, 0, 1, 500, 0x70},
        {"rtc_8", SY_I8, 0, 1, 500, 0x71},
        {"port80_w", SY_O8, 0, 1, 500, 0x80},
        {"pci_cf8_cfc", SY_CFG, 0, 1, 500, 0x80000000},
        {"pci_cf8_cfc_gpu", SY_CFG, 0, 1, 500, 0x80010000},
    };
    for (unsigned k = 0; k < sizeof rows / sizeof rows[0]; k++) {
        const sy_access_row *const row = &rows[k];
        uint32_t address = row->address;
#ifdef PROBE_EMULATOR
        if (!row->emulated) continue;
#endif
        if (!uncached || !combined || !sy_gate[row->gate]) { data("%s off\r\n", row->name); continue; }
        if (row->gate == SY_SMB) address += sy_smb_port;
        if (row->gate == SY_BM) address += sy_bm_port;
        if (!strncmp(row->name, "pm_", 3)) address += sy_pm();
        data("%s %u", row->name, row->n);
        for (int pass = 0; pass < 5; pass++) {
            const uint32_t flags = sy_irq_off();
            if (row->address == 0x71) sy_out8(0x70, 0x0a);
            const uint32_t took = sy_access_time(row, address);
            sy_irq_on(flags);
            data(" %X", (unsigned)took);
            sy_spin(SY_US(200));
        }
        data("\r\n");
    }
    section_end("sy_access");
}

// ---------------------------------------------------------------- sy_smbus: SMBus
static void sy_smb_read(uint8_t address, uint8_t command, int word)
{
    ULONG value = 0xffffffff;
    const uint32_t start = sy_t();
    const NTSTATUS status = HalReadSMBusValue(address, command, word ? TRUE : FALSE, &value);
    const uint32_t took = sy_t() - start;
    if (NT_SUCCESS(status)) data("%02X:%02X%s=%0*X,%X ", address, command, word ? "w" : "", word ? 4 : 2, (unsigned)value, (unsigned)took);
    else data("%02X:%02X%s!%X,%X ", address, command, word ? "w" : "", (unsigned)status, (unsigned)took);
}
static void sy_smbus(void)
{
    if (!section_begin("sy_smbus")) return;
    // The SMC's state. Not 11h (reading it clears the interrupt reason) and not 1Ch-1Fh (the boot challenge).
    static const uint8_t smc[] = {0x01, 0x01, 0x01, 0x01, 0x03, 0x04, 0x0f, 0x1b};
    for (unsigned k = 0; k < sizeof smc; k++) sy_smb_read(0x20, smc[k], 0);
    data("\r\n");
#ifndef PROBE_EMULATOR
    static const uint8_t smc_more[] = {0x09, 0x0a, 0x10}; // temperatures, fan speed now
    for (unsigned k = 0; k < sizeof smc_more; k++) sy_smb_read(0x20, smc_more[k], 0);
    for (uint8_t k = 0; k < 4; k++) sy_smb_read(0x98, k, 0); // the temperature sensor
    data("\r\n");
#endif
    data("time\r\n");
    for (int k = 0; k < 16; k++) sy_smb_read(0x20, 0x04, 0);
    data("\r\n");
    for (int k = 0; k < 4; k++) sy_smb_read(0x62, 0x00, 0); // nothing answers here
    data("\r\n");
    // The TV encoder: Conexant, Focus or Xcalibur, whichever answers.
    static const uint8_t encoders[] = {0x8a, 0xd4, 0xe0};
    for (int e = 0; e < 3; e++) {
        ULONG value;
        if (!NT_SUCCESS(HalReadSMBusValue(encoders[e], 0, FALSE, &value))) { data("encoder %02X absent\r\n", encoders[e]); continue; }
        static uint8_t bytes[256];
        unsigned errors = 0;
        const uint32_t start = sy_t();
        for (int k = 0; k < 256; k++) {
            value = 0xff;
            if (!NT_SUCCESS(HalReadSMBusValue(encoders[e], (UCHAR)k, FALSE, &value))) { errors++; value = 0xee; }
            bytes[k] = (uint8_t)value;
            if (errors > 16) break;
        }
        data("encoder %02X errors %u ticks %X\r\n", encoders[e], errors, (unsigned)(sy_t() - start));
        for (int k = 0; k < 256; k++) data("%02X%s", bytes[k], k % 32 == 31 ? "\r\n" : " ");
    }
    // The Conexant's field counter (06h) with the field pin (PM C0h bit 5) and the raster: each change over 300 ms,
    // "t,06h,pin,raster".
    {
        ULONG value = 0;
        unsigned n = 0, reads = 0;
        uint32_t last = ~0u;
        const uint32_t start = sy_t();
        data("field");
        while (sy_t() - start < SY_MS(300)) {
            if (!NT_SUCCESS(HalReadSMBusValue(0x8a, 0x06, FALSE, &value))) { data(" absent"); break; }
            const uint32_t pin = sy_in8(sy_pm() + 0xc0) >> 5 & 1, r = sy_g(SY_RASTER), t = sy_t() - start;
            reads++;
            const uint32_t v = (value & 0xff) << 8 | pin;
            if (v != last && n < 64) { data(" %X,%02X,%u,%06X", (unsigned)t, (unsigned)(value & 0xff), (unsigned)pin, (unsigned)(r & 0xffffff)); n++; }
            last = v;
        }
        data(" reads %u\r\n", reads);
    }
    // One transaction's time without the kernel's own: the status port while a read runs.
    sy_gates();
    if (sy_gate[SY_SMB]) {
        ULONG value;
        for (int k = 0; k < 3; k++) {
            const uint32_t a = sy_t();
            HalReadSMBusValue(0x20, 0x04, FALSE, &value);
            const uint32_t b = sy_t();
            data("smc read %X status after %02X\r\n", (unsigned)(b - a), sy_in8(sy_smb_port));
        }
    }
    section_end("sy_smbus");
}

// ---------------------------------------------------------------- sy_pci: PCI configuration
static void sy_pci_dump(void)
{
    if (!section_begin("sy_pci")) return;
    // Only functions known to exist: a read of 0:0.1, 0:0.2 or of bus 1 beyond 1:0.0 stops a console.
    static const uint8_t list[][4] = { // bus, device, function, all offsets in the emulator
        {0, 0, 0, 0}, {0, 0, 3, 0}, {0, 1, 0, 0}, {0, 1, 1, 0}, {0, 2, 0, 1}, {0, 3, 0, 1}, {0, 4, 0, 1}, {0, 5, 0, 1}, {0, 6, 0, 1},
#ifndef PROBE_EMULATOR
        {0, 8, 0, 0},
#endif
        {0, 9, 0, 1}, {0, 30, 0, 1}, {1, 0, 0, 1}};
    for (unsigned f = 0; f < sizeof list / 4; f++) {
        static uint32_t w[64];
        const int bus = list[f][0], device = list[f][1], function = list[f][2];
        for (int k = 0; k < 64; k++) {
#ifdef PROBE_EMULATOR
            if (!list[f][3] && k != 0 && k != 2 && k != 3) { w[k] = 0; continue; }
#endif
            w[k] = sy_pci(bus, device, function, k * 4);
        }
        char label[16];
        snprintf(label, sizeof label, "%d:%d.%d", bus, device, function);
        data_words(label, w, 64);
    }
    section_end("sy_pci");
}

// ---------------------------------------------------------------- sy_pm: power management and GPIO
static void sy_pm_dump(void)
{
    if (!section_begin("sy_pm")) return;
    // Not 10h-1Fh: reading the processor level registers stops the clock.
    static const struct { uint8_t offset, width, emulated; } list[] = {
        {0x00, 2, 1}, {0x02, 2, 1}, {0x04, 2, 1}, {0x08, 4, 1}, {0x20, 2, 1}, {0x22, 2, 1}, {0x24, 2, 0}, {0x26, 2, 1}, {0x28, 2, 1}, {0x2a, 2, 0},
        {0x40, 2, 0}, {0x42, 2, 0}, {0x44, 2, 0}, {0x46, 2, 0}, {0x48, 2, 1}, {0x4a, 2, 0}, {0x4c, 2, 0}, {0x4e, 2, 0}};
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned k = 0; k < sizeof list / sizeof list[0]; k++) {
#ifdef PROBE_EMULATOR
            if (!list[k].emulated) continue;
#endif
            const uint16_t port = sy_pm() + list[k].offset;
            if (list[k].width == 4) data("%02X=%08X ", list[k].offset, (unsigned)sy_in32(port));
            else data("%02X=%04X ", list[k].offset, sy_in16(port));
        }
        data("\r\ngpio");
        for (int pin = 0; pin < 26; pin++) {
#ifdef PROBE_EMULATOR
            if (pin) break;
#endif
            data(" %02X", sy_in8(sy_pm() + 0xc0 + pin));
        }
        data("\r\n");
        timed_sleep(5);
    }
    data("pic imr %02X %02X elcr %02X %02X\r\n", sy_in8(0x21), sy_in8(0xa1), sy_in8(0x4d0), sy_in8(0x4d1));
#ifndef PROBE_EMULATOR
    data("port61 %02X %02X %02X %02X\r\n", sy_in8(0x61), sy_in8(0x61), sy_in8(0x61), sy_in8(0x61));
#endif
    section_end("sy_pm");
}

// ---------------------------------------------------------------- sy_rtc_pit: RTC and PIT
static uint8_t sy_rtc(uint8_t index)
{
    const uint32_t flags = sy_irq_off();
    sy_out8(0x70, index);
    const uint8_t value = sy_in8(0x71);
    sy_irq_on(flags);
    return value;
}
static void sy_rtc_pit(void)
{
    if (!section_begin("sy_rtc_pit")) return;
    data("rtc A %02X B %02X D %02X\r\n", sy_rtc(0x0a), sy_rtc(0x0b), sy_rtc(0x0d)); // not C: reading it clears
    // Register A bit 7 (update in progress) and whether the seconds changed, for 2.4 s: the changes' times.
    struct { uint32_t t; uint8_t uip, changed; } event[24];
    int n = 0;
    uint8_t last_uip = 2, last_second = sy_rtc(0);
    uint64_t tsc;
    uint32_t pm;
    sy_tick(&tsc, &pm);
    const uint32_t start = sy_t();
    unsigned polls = 0;
    while (sy_t() - start < SY_MS(2400) && n < 24) {
        const uint8_t uip = sy_rtc(0x0a) >> 7, second = sy_rtc(0); // the value itself is not shown
        const uint32_t t = sy_t() - start;
        polls++;
        if (uip != last_uip || second != last_second) { event[n].t = t; event[n].uip = uip; event[n++].changed = second != last_second; }
        last_uip = uip;
        last_second = second;
    }
    data("rtc start pm %08X tsc %08X polls %u:", (unsigned)pm, (unsigned)tsc, polls);
    for (int k = 0; k < n; k++) data(" %X,%d,%d", (unsigned)event[k].t, event[k].uip, event[k].changed);
    data("\r\n");
    sy_tick_line("rtc_end");
    // The PIT's channel 0, latched: its status, then 160 counts about 35 us apart with the PM timer.
    const uint32_t flags = sy_irq_off();
    sy_out8(0x43, 0xe2); // read-back: channel 0's status only
    const uint8_t status = sy_in8(0x40);
    sy_irq_on(flags);
    data("pit status %02X\r\n", status);
    static uint32_t w[320];
    for (int k = 0; k < 160; k++) {
        const uint32_t f = sy_irq_off();
        sy_out8(0x43, 0);
        const uint32_t now = sy_in32(sy_pm() + 8);
        const uint8_t low = sy_in8(0x40), high = sy_in8(0x40);
        sy_irq_on(f);
        w[k * 2] = now;
        w[k * 2 + 1] = (uint32_t)high << 8 | low;
        sy_spin(SY_US(30));
    }
    data_words("pm_then_pit", w, 320);
    // The kernel's millisecond against the PM timer.
    uint32_t ticks = KeTickCount;
    for (uint32_t t0 = sy_t(); KeTickCount == ticks && sy_t() - t0 < SY_MS(50);) {}
    uint32_t pm0 = sy_in32(sy_pm() + 8), ticks0 = KeTickCount;
    timed_sleep(1000);
    ticks = KeTickCount;
    for (uint32_t t0 = sy_t(); KeTickCount == ticks && sy_t() - t0 < SY_MS(50);) {}
    const uint32_t pm1 = sy_in32(sy_pm() + 8);
    data("kernel ticks %u pm %u\r\n", (unsigned)(KeTickCount - ticks0), (unsigned)(pm1 - pm0));
    section_end("sy_rtc_pit");
}

// ---------------------------------------------------------------- sy_ac97: AC97
// Changes of CIV, LVI, SR, PIV and CR, and of PICB too with "picb": the first and those of the others whole.
static void sy_ac97_log(volatile uint32_t *mmio, const char *label, uint32_t ms, int picb, unsigned limit)
{
    unsigned n = 0;
    uint32_t last_a = ~0u, last_b = ~0u, before = 0;
    const uint32_t start = sy_t();
    static struct { uint32_t t, a, b; } log[200];
    for (;;) {
        const uint32_t a = mmio[0x114 / 4], b = mmio[0x118 / 4], t = sy_t() - start; // CIV LVI SR; PICB PIV CR
        if ((a != last_a || (picb ? b != last_b : (b ^ last_b) >> 16)) && n < limit) { log[n].t = t; log[n].a = a; log[n++].b = b; }
        last_a = a;
        last_b = b;
        if (t > SY_MS(ms) || n == limit) break;
    }
    data("%s %u:", label, n);
    for (unsigned k = 0; k < n; k++) {
        if (!k || (log[k].a != log[k - 1].a || (log[k].b ^ log[k - 1].b) >> 16)) data(" %X/%08X/%08X", (unsigned)(log[k].t - before), (unsigned)log[k].a, (unsigned)log[k].b);
        else data(" %X/%X", (unsigned)(log[k].t - before), (unsigned)(log[k].b & 0xffff));
        before = log[k].t;
        if (k % 16 == 15) data("\r\n");
    }
    data("\r\n");
}
static void sy_ac97(void)
{
    if (!section_begin("sy_ac97")) return;
    sy_gates();
    volatile uint32_t *const mmio = (volatile uint32_t *)0xfec00000u;
    volatile uint16_t *const words = (volatile uint16_t *)0xfec00000u;
    volatile uint8_t *const pb = (volatile uint8_t *)0xfec00000u;
    uint32_t ring_p;
    uint32_t *const ring = alloc_aligned(0x1000, 0x1000, &ring_p);
    if (!sy_gate[SY_ACI] || !ring) { data("off\r\n"); section_end("sy_ac97"); return; }
    static const uint16_t offsets[] = {0x100, 0x104, 0x108, 0x110, 0x114, 0x118, 0x120, 0x124, 0x128, 0x12c, 0x130, 0x170, 0x174, 0x178,
#ifndef PROBE_EMULATOR
        0x10c, 0x11c, 0x138, 0x13c, 0x140, 0x144, 0x148, 0x14c, 0x150, 0x154, 0x158, 0x15c, 0x160, 0x164, 0x168, 0x16c, 0x17c,
#endif
    };
    for (unsigned k = 0; k < sizeof offsets / 2; k++) data("%03X=%08X ", offsets[k], (unsigned)mmio[offsets[k] / 4]);
    data("\r\n");
    const uint32_t control = mmio[0x12c / 4], base = mmio[0x110 / 4];
    const uint8_t stream = pb[0x11b];
    if (stream & 1) { data("the stream already runs\r\n"); section_end("sy_ac97"); return; }
    if (!(control & 2)) mmio[0x12c / 4] = control | 2; // out of reset, as a title's start does
    uint32_t start = sy_t();
    while (!(mmio[0x130 / 4] & 0x100) && sy_t() - start < SY_MS(300)) {}
    data("control %08X ready after %X status %08X\r\n", (unsigned)control, (unsigned)(sy_t() - start), (unsigned)mmio[0x130 / 4]);
    if (mmio[0x130 / 4] & 0x100) {
        // The codec's registers: value, the time, and whether the link's read time-out (bit 15) is set after.
        for (int r = 0; r < 0x80; r += 2) {
            start = sy_t();
            while ((pb[0x134] & 1) && sy_t() - start < SY_MS(2)) {}
            const uint32_t begin = sy_t();
            const uint16_t value = words[r / 2];
            const uint32_t took = sy_t() - begin, after = mmio[0x130 / 4];
            if (after & 0x8000) mmio[0x130 / 4] = 0x8000; // the time-out's own acknowledge
            data("%02X=%04X,%X%s%s", r, value, (unsigned)took, after & 0x8000 ? "!" : "", r % 16 == 14 ? "\r\n" : " ");
        }
        // Silence, 32 buffers of 2048 samples: how PICB falls.
        pb[0x11b] = 2; // this stream's reset
        start = sy_t();
        while ((pb[0x11b] & 2) && sy_t() - start < SY_MS(50)) {}
        for (int k = 0; k < 32; k++) { ring[k * 2] = silence_p; ring[k * 2 + 1] = 2048; } // no interrupts
        __asm__ __volatile__("sfence");
        mmio[0x110 / 4] = ring_p;
        pb[0x115] = 31;
        sy_tick_line("run");
        pb[0x11b] = 1;
        sy_ac97_log(mmio, "picb", 60, 1, 120);
        // and the rate over 200 ms: buffers and samples left
        for (int k = 0; k < 5; k++) {
            const uint32_t flags = sy_irq_off();
            const uint32_t a = mmio[0x114 / 4], b = mmio[0x118 / 4], again = mmio[0x114 / 4];
            const uint32_t pm = sy_in32(sy_pm() + 8);
            sy_irq_on(flags);
            data("rate civ %02X picb %04X civ %02X pm %08X\r\n", (unsigned)(a & 0xff), (unsigned)(b & 0xffff), (unsigned)(again & 0xff), (unsigned)pm);
            if (k < 4) timed_sleep(50);
        }
        pb[0x11b] = 0;
        // Three short buffers, last valid index 2, until past the end.
        pb[0x11b] = 2;
        start = sy_t();
        while ((pb[0x11b] & 2) && sy_t() - start < SY_MS(50)) {}
        for (int k = 0; k < 32; k++) ring[k * 2 + 1] = 256;
        __asm__ __volatile__("sfence");
        mmio[0x110 / 4] = ring_p;
        pb[0x115] = 2;
        pb[0x11b] = 1;
        sy_ac97_log(mmio, "lvi", 25, 0, 120);
        data("end %08X %08X sr %04X\r\n", (unsigned)mmio[0x114 / 4], (unsigned)mmio[0x118 / 4], words[0x116 / 2]);
        pb[0x11b] = 0;
        pb[0x11b] = 2;
        start = sy_t();
        while ((pb[0x11b] & 2) && sy_t() - start < SY_MS(50)) {}
        mmio[0x110 / 4] = base;
    }
    pb[0x11b] = stream & 0x1c;
    mmio[0x12c / 4] = control; // as it was
    data("left %08X %08X\r\n", (unsigned)mmio[0x12c / 4], (unsigned)mmio[0x130 / 4]);
    section_end("sy_ac97");
}

// ---------------------------------------------------------------- sy_pad: the pad and its controller
#define SY_REPORTS 300
static volatile unsigned sy_report_count;
static struct { uint32_t t; uint16_t frame; uint8_t changed, length; int16_t status; } sy_report[SY_REPORTS];
static uint8_t sy_report_last[32];
static void sy_pad_report(UTR_T *utr) // at DPC level
{
    pad_report(utr); // the harness's own use of the report (console.h: page turns, the return to the dashboard)
    const unsigned n = sy_report_count;
    if (n >= SY_REPORTS) return;
    const unsigned length = utr->xfer_len < sizeof sy_report_last ? utr->xfer_len : (unsigned)sizeof sy_report_last;
    sy_report[n].t = sy_t();
    sy_report[n].frame = (uint16_t)*(volatile uint32_t *)0xfed0003cu;
    sy_report[n].changed = memcmp(sy_report_last, utr->buff, length) != 0;
    sy_report[n].length = (uint8_t)utr->xfer_len;
    sy_report[n].status = (int16_t)utr->status;
    memcpy(sy_report_last, utr->buff, length);
    sy_report_count = n + 1;
}
static void sy_pad_lines(const char *label, uint32_t start)
{
    const unsigned n = sy_report_count;
    unsigned lengths = 0, bad = 0;
    for (unsigned k = 0; k < n; k++) { lengths |= 1u << (sy_report[k].length & 31); bad += sy_report[k].status != 0; }
    data("%s reports %u in %X lengths %08X bad %u\r\n", label, n, (unsigned)(sy_t() - start), lengths, bad);
    for (unsigned k = 0; k < n; k++)
        data("%u,%X%s%s", (unsigned)((sy_report[k].t - (k ? sy_report[k - 1].t : start)) / 733u), sy_report[k].frame,
             sy_report[k].changed ? "c" : "", k % 16 == 15 || k + 1 == n ? "\r\n" : " ");
    out("pad %s: %u reports in 2 s", label, n);
}
static void sy_pad(void)
{
    if (!section_begin("sy_pad")) return;
    sy_gates();
    for (int unit = 0; unit < 2; unit++) {
        if (!sy_gate[unit ? SY_USB1 : SY_USB0]) { data("ohci%d off\r\n", unit); continue; }
        volatile uint32_t *const ohci = (volatile uint32_t *)(0xfed00000u + unit * 0x8000u);
        uint32_t w[24];
        for (int k = 0; k < 24; k++) w[k] = (k >= 6 && k <= 12) || k == 4 || k == 5 ? 0 : ohci[k]; // not the list pointers
        data_words(unit ? "ohci1" : "ohci0", w, 24);
    }
    uint32_t flags = sy_irq_off();
    uint32_t frames[32];
    for (int k = 0; k < 32; k += 2) { frames[k] = *(volatile uint32_t *)0xfed0003cu; frames[k + 1] = *(volatile uint32_t *)0xfed00038u; }
    sy_irq_on(flags);
    data_words("frame_and_remaining", frames, 32);
    xid_dev_t *pad = usbh_xid_get_device_list();
    while (pad && usbh_xid_get_type(pad) >> 8 != XID_TYPE_GAMECONTROLLER) pad = pad->next;
    if (!pad || !pad->iface) { data("no pad\r\n"); section_end("sy_pad"); return; }
    data("pad type %04X report %u", (unsigned)usbh_xid_get_type(pad), pad->xid_desc.bMaxInputReportSize);
    for (int k = 0; k < pad->iface->aif->ifd->bNumEndpoints && k < 4; k++)
        data(" ep %02X attr %02X size %u interval %u", pad->iface->aif->ep[k].bEndpointAddress, pad->iface->aif->ep[k].bmAttributes,
             pad->iface->aif->ep[k].wMaxPacketSize, pad->iface->aif->ep[k].bInterval);
    data("\r\n");
    // Twice: the pad left alone, then with a stick moved (the screen asks), 2 s each.
    for (int pass = 0; pass < 2; pass++) {
        if (pass) live("turn a stick of the pad round and round for 2 seconds");
        if (pass) sy_spin(SY_MS(1500));
        sy_report_count = 0;
        const uint32_t start = sy_t();
        while (sy_t() - start < SY_MS(2000) && sy_report_count < SY_REPORTS) {
            usbh_xid_read(pad, 0, sy_pad_report); // the read the harness's polls left waiting ends first, unseen
            sy_spin(SY_US(60));
        }
        sy_pad_lines(pass ? "moved" : "alone", start);
    }
    section_end("sy_pad");
}

// ---------------------------------------------------------------- sy_hdd: the hard disk's DMA, by the kernel's reads
static void sy_hdd(void)
{
    if (!section_begin("sy_hdd")) return;
    sy_gates();
    ANSI_STRING path;
    OBJECT_ATTRIBUTES object;
    IO_STATUS_BLOCK io;
    HANDLE disc = NULL, event = NULL;
    uint32_t buffer_p;
    uint8_t *const buffer = alloc_aligned(0x20000, 0x1000, &buffer_p);
    RtlInitAnsiString(&path, "\\Device\\Harddisk0\\partition0");
    InitializeObjectAttributes(&object, &path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    NTSTATUS status = NtOpenFile(&disc, GENERIC_READ | SYNCHRONIZE, &object, &io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_NO_INTERMEDIATE_BUFFERING);
    if (!buffer || !NT_SUCCESS(status) || !sy_gate[SY_BM] || !NT_SUCCESS(NtCreateEvent(&event, NULL, SynchronizationEvent, FALSE))) {
        data("not opened %08X\r\n", (unsigned)status);
        if (disc) NtClose(disc);
        section_end("sy_hdd");
        return;
    }
    data("bm %04X status %02X command %02X\r\n", sy_bm_port, sy_in8(sy_bm_port + 2), sy_in8(sy_bm_port));
    static const uint32_t sizes[] = {512, 4096, 16384, 65536, 131072};
    LARGE_INTEGER offset;
    offset.QuadPart = 0x400000; // in the first cache partition; what is read is thrown away
    for (unsigned s = 0; s < 5; s++)
        for (int pass = 0; pass < 6; pass++) {
            struct { uint32_t t; uint8_t status; } seen[12];
            int n = 0;
            uint8_t last = 0xff;
            memset(&io, 0, sizeof io);
            const uint32_t start = sy_t();
            status = NtReadFile(disc, event, NULL, NULL, &io, buffer, sizes[s], &offset);
            // The bus master's status with interrupts off, so that it is seen before the kernel answers: until it has
            // stopped changing for 50 us with its interrupt bit set, 20 ms at most.
            const uint32_t flags = sy_irq_off();
            const uint32_t called = sy_t() - start;
            uint32_t changed = sy_t();
            while (sy_t() - start < SY_MS(20) + called) {
                const uint8_t now = sy_in8(sy_bm_port + 2);
                if (now != last) {
                    changed = sy_t();
                    if (n < 12) { seen[n].t = changed - start; seen[n++].status = now; }
                    last = now;
                }
                if ((last & 4) && sy_t() - changed > SY_US(50)) break;
                if (status != STATUS_PENDING && sy_t() - changed > SY_US(50)) break;
            }
            sy_irq_on(flags);
            const uint32_t released = sy_t() - start;
            if (status == STATUS_PENDING) {
                LARGE_INTEGER limit;
                limit.QuadPart = -10000LL * 1000; // a second
                status = NtWaitForSingleObject(event, FALSE, &limit);
            }
            const uint32_t end = sy_t() - start;
            data("%u.%d status %08X bytes %X call %X", (unsigned)sizes[s], pass, (unsigned)status, (unsigned)io.Information, (unsigned)called);
            for (int k = 0; k < n; k++) data(" %X:%02X", (unsigned)seen[k].t, seen[k].status);
            data(" released %X end %X\r\n", (unsigned)released, (unsigned)end);
            if (status != STATUS_SUCCESS) { s = 5; break; } // a request that has not ended: leave its buffer and handle alone
            offset.QuadPart += sizes[s];
            if (pass == 2) timed_sleep(20); // the drive reads ahead meanwhile
        }
    if (status == STATUS_SUCCESS) { NtClose(event); NtClose(disc); }
    section_end("sy_hdd");
}

// ---------------------------------------------------------------- sy_rcp: RCPPS and RSQRTPS
static void sy_rcp4(const uint32_t in[4], uint32_t result[4], int root)
{
    if (root) __asm__ __volatile__("movups (%0), %%xmm0\n\trsqrtps %%xmm0, %%xmm0\n\tmovups %%xmm0, (%1)" : : "r"(in), "r"(result) : "xmm0", "memory");
    else __asm__ __volatile__("movups (%0), %%xmm0\n\trcpps %%xmm0, %%xmm0\n\tmovups %%xmm0, (%1)" : : "r"(in), "r"(result) : "xmm0", "memory");
}
static uint32_t sy_rcp1(uint32_t in, int root)
{
    uint32_t r;
    if (root) __asm__ __volatile__("movss %1, %%xmm0\n\trsqrtss %%xmm0, %%xmm0\n\tmovss %%xmm0, %0" : "=m"(r) : "m"(in) : "xmm0");
    else __asm__ __volatile__("movss %1, %%xmm0\n\trcpss %%xmm0, %%xmm0\n\tmovss %%xmm0, %0" : "=m"(r) : "m"(in) : "xmm0");
    return r;
}
static uint32_t sy_rcp_table[8192];
static void sy_rcp(void)
{
    if (!section_begin("sy_rcp")) return;
    for (int root = 0; root < 2; root++) {
        const unsigned n = root ? 8192 : 4096;
        for (unsigned k = 0; k < n; k += 4) {
            uint32_t in[4];
            for (unsigned i = 0; i < 4; i++) in[i] = 0x3f800000u + ((k + i) << 11);
            sy_rcp4(in, &sy_rcp_table[k], root);
        }
        data_words(root ? "rsqrtps" : "rcpps", sy_rcp_table, n);
        // Does anything below the top 12 fraction bits matter, and is the scalar form the same?
        unsigned scalar = 0, low = 0, printed = 0;
        for (unsigned k = 0; k < n; k++) {
            const uint32_t x = 0x3f800000u + (k << 11);
            if (sy_rcp1(x, root) != sy_rcp_table[k]) scalar++;
            static const uint32_t below[3] = {0x001, 0x400, 0x7ff};
            for (int b = 0; b < 3; b++) {
                const uint32_t r = sy_rcp1(x | below[b], root);
                if (r == sy_rcp_table[k]) continue;
                low++;
                if (printed++ < 48) data("%03X+%03X=%08X%s", k, (unsigned)below[b], (unsigned)r, printed % 6 ? " " : "\r\n");
            }
        }
        data("\r\n%s scalar differs %u low bits matter %u\r\n", root ? "rsqrt" : "rcp", scalar, low);
        // The same fractions at other exponents, 32 a row.
        static const uint8_t exponents[] = {1, 2, 3, 64, 100, 126, 129, 200, 251, 252, 253, 254};
        for (unsigned e = 0; e < sizeof exponents; e++) {
            uint32_t row[32];
            for (unsigned k = 0; k < 32; k++) row[k] = sy_rcp1((uint32_t)exponents[e] << 23 | k << 18 | k << 2, root);
            char label[16];
            snprintf(label, sizeof label, "e%u", exponents[e]);
            data_words(label, row, 32);
        }
    }
    static const uint32_t special[] = {0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x003fffff, 0x00400000, 0x007fffff, 0x807fffff, 0x00800000,
        0x80800000, 0x7e7fffff, 0x7e800000, 0x7e800001, 0x7effffff, 0x7f000000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000, 0x7fc00000,
        0xffc12345, 0x7fa00001, 0xffa00001, 0xbf800000, 0xc0800000, 0x3f7fffff, 0x3f800001, 0x3fffffff, 0x407fffff, 0x7d800000, 0xfe800000, 0xfd800001};
    uint32_t csr, before, after;
    __asm__ __volatile__("stmxcsr %0" : "=m"(csr));
    for (int root = 0; root < 2; root++)
        for (unsigned k = 0; k < 32; k++) {
            before = 0x1f80;
            __asm__ __volatile__("ldmxcsr %0" : : "m"(before));
            const uint32_t r = sy_rcp1(special[k], root);
            __asm__ __volatile__("stmxcsr %0" : "=m"(after));
            data("%08X=%08X,%X%s", (unsigned)special[k], (unsigned)r, (unsigned)(after & 0x3f), k % 4 == 3 ? "\r\n" : " ");
        }
    __asm__ __volatile__("ldmxcsr %0" : : "m"(csr));
    section_end("sy_rcp");
}

// ---------------------------------------------------------------- sy_trig, sy_xlog, sy_fist, sy_prec: x87
#define SY_ST "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)"
static uint16_t sy_saved_cw;
static void sy_cw(uint16_t cw) { __asm__ __volatile__("fldcw %0" : : "m"(cw)); }
static void sy_fpu_begin(void)
{
    __asm__ __volatile__("fnstcw %0\n\tfninit" : "=m"(sy_saved_cw) : : SY_ST);
    sy_cw(0x37f);
}
static void sy_fpu_end(void) // the tag word tells whether anything was left on the stack (FFFF: no)
{
    uint32_t env[7];
    __asm__ __volatile__("fnstenv %0\n\tfninit" : "=m"(env) : : SY_ST);
    sy_cw(sy_saved_cw);
    data("cw %04X sw %04X tags %04X\r\n", (unsigned)(env[0] & 0xffff), (unsigned)(env[1] & 0xffff), (unsigned)(env[2] & 0xffff));
}
#define SY_UNARY(name, instruction) \
    static uint16_t name(const sy_x80 *a, sy_x80 *r) \
    { \
        uint16_t sw; \
        __asm__ __volatile__("fldt %2\n\tfnclex\n\t" instruction "\n\tfnstsw %%ax\n\tfstpt %1" : "=&a"(sw), "=m"(*r) : "m"(*a) : SY_ST); \
        return sw; \
    }
SY_UNARY(sy_fsin, "fsin")
SY_UNARY(sy_fcos, "fcos")
SY_UNARY(sy_f2xm1, "f2xm1")
SY_UNARY(sy_fsqrt, "fsqrt")
SY_UNARY(sy_frndint, "frndint")
// Two results unless C2 says the argument was out of range (then nothing was pushed): top, then the one below.
#define SY_PUSHING(name, instruction) \
    static uint16_t name(const sy_x80 *a, sy_x80 *below, sy_x80 *top) \
    { \
        uint16_t sw; \
        __asm__ __volatile__("fldt %3\n\tfnclex\n\t" instruction "\n\tfnstsw %%ax\n\ttestb $4, %%ah\n\tjnz 1f\n\tfstpt %2\n\tfstpt %1\n\tjmp 2f\n" \
                             "1:\tfstpt %1\n\tfldz\n\tfstpt %2\n2:" : "=&a"(sw), "=m"(*below), "=m"(*top) : "m"(*a) : "cc", SY_ST); \
        return sw; \
    }
SY_PUSHING(sy_fptan, "fptan")
SY_PUSHING(sy_fsincos, "fsincos")
// One result from ST(1) = a and ST(0) = b.
#define SY_BINARY(name, instruction) \
    static uint16_t name(const sy_x80 *a, const sy_x80 *b, sy_x80 *r) \
    { \
        uint16_t sw; \
        __asm__ __volatile__("fldt %2\n\tfldt %3\n\tfnclex\n\t" instruction "\n\tfnstsw %%ax\n\tfstpt %1" : "=&a"(sw), "=m"(*r) : "m"(*a), "m"(*b) : SY_ST); \
        return sw; \
    }
SY_BINARY(sy_fpatan, "fpatan")   // arctan(a / b)
SY_BINARY(sy_fyl2x, "fyl2x")     // a log2(b)
SY_BINARY(sy_fyl2xp1, "fyl2xp1") // a log2(b + 1)
SY_BINARY(sy_fadd, "faddp")      // a + b
SY_BINARY(sy_fmul, "fmulp")
static uint16_t sy_fsub(const sy_x80 *a, const sy_x80 *b, sy_x80 *r) // a - b: ST(0) = a, minus ST(1) = b
{
    uint16_t sw;
    __asm__ __volatile__("fldt %3\n\tfldt %2\n\tfnclex\n\tfsub %%st(1), %%st\n\tfnstsw %%ax\n\tfstpt %1\n\tfstp %%st(0)" : "=&a"(sw), "=m"(*r)
                         : "m"(*a), "m"(*b) : SY_ST);
    return sw;
}
static uint16_t sy_fdiv(const sy_x80 *a, const sy_x80 *b, sy_x80 *r) // a / b
{
    uint16_t sw;
    __asm__ __volatile__("fldt %3\n\tfldt %2\n\tfnclex\n\tfdiv %%st(1), %%st\n\tfnstsw %%ax\n\tfstpt %1\n\tfstp %%st(0)" : "=&a"(sw), "=m"(*r)
                         : "m"(*a), "m"(*b) : SY_ST);
    return sw;
}
static uint16_t sy_fprem(const sy_x80 *a, const sy_x80 *b, sy_x80 *r) // ST(0) = a by ST(1) = b, once
{
    uint16_t sw;
    __asm__ __volatile__("fldt %3\n\tfldt %2\n\tfnclex\n\tfprem\n\tfnstsw %%ax\n\tfstpt %1\n\tfstp %%st(0)" : "=&a"(sw), "=m"(*r)
                         : "m"(*a), "m"(*b) : SY_ST);
    return sw;
}
static void sy_put(const sy_x80 *v, uint16_t sw) { data(" %04X%08X%08X:%04X", v->se, (unsigned)v->hi, (unsigned)v->lo, sw); }
static int sy_same(const sy_x80 *a, const sy_x80 *b) { return a->lo == b->lo && a->hi == b->hi && a->se == b->se; }

static void sy_trig(void)
{
    if (!section_begin("sy_trig")) return;
    sy_fpu_begin();
    data("trig %08X\r\n", (unsigned)sy_hash(sy_in_trig, 256));
    for (int k = 0; k < 256; k++) {
        static const sy_x80 one = {0, 0x80000000u, 0x3fff, 0};
        const sy_x80 *const x = &sy_in_trig[k];
        sy_x80 s, c, t, pushed, s2, c2;
        const uint16_t ws = sy_fsin(x, &s), wc = sy_fcos(x, &c), wt = sy_fptan(x, &t, &pushed), w2 = sy_fsincos(x, &s2, &c2);
        data("%02X", k);
        sy_put(&s, ws);
        sy_put(&c, wc);
        sy_put(&t, wt);
        if (!(wt & 0x400) && !sy_same(&pushed, &one)) sy_put(&pushed, 0x1111);
        if (sy_same(&s, &s2) && (sy_same(&c, &c2) || (w2 & 0x400))) data(" =:%04X\r\n", w2);
        else { sy_put(&s2, w2); sy_put(&c2, w2); data("\r\n"); }
    }
    sy_fpu_end();
    section_end("sy_trig");
}
static void sy_log_group(const char *name, const sy_x80 *in, uint16_t (*run)(const sy_x80 *, const sy_x80 *, sy_x80 *), int count)
{
    data("%s %08X\r\n", name, (unsigned)sy_hash(in, count * 2));
    for (int k = 0; k < count; k++) {
        sy_x80 r;
        const uint16_t sw = run(&in[k * 2], &in[k * 2 + 1], &r);
        if (!(k & 3)) data("%02X", k);
        sy_put(&r, sw);
        if ((k & 3) == 3) data("\r\n");
    }
}
static void sy_xlog(void)
{
    if (!section_begin("sy_xlog")) return;
    sy_fpu_begin();
    data("f2xm1 %08X\r\n", (unsigned)sy_hash(sy_in_f2xm1, 256));
    for (int k = 0; k < 256; k++) {
        sy_x80 r;
        const uint16_t sw = sy_f2xm1(&sy_in_f2xm1[k], &r);
        if (!(k & 3)) data("%02X", k);
        sy_put(&r, sw);
        if ((k & 3) == 3) data("\r\n");
    }
    sy_log_group("fpatan", sy_in_atan, sy_fpatan, 256);
    sy_log_group("fyl2x", sy_in_log, sy_fyl2x, 256);
    sy_log_group("fyl2xp1", sy_in_log1, sy_fyl2xp1, 256);
    sy_log_group("fprem", sy_in_prem, sy_fprem, 256);
    sy_fpu_end();
    section_end("sy_xlog");
}
static void sy_fist(void)
{
    if (!section_begin("sy_fist")) return;
    sy_fpu_begin();
    data("ints %08X\r\n", (unsigned)sy_hash(sy_in_ints, 48));
    for (int rc = 0; rc < 4; rc++) {
        sy_cw((uint16_t)(0x37f | rc << 10));
        for (int k = 0; k < 48; k++) {
            const sy_x80 *const x = &sy_in_ints[k];
            uint16_t i16, w16, w32, w64;
            uint32_t i32, i64[2];
            sy_x80 r;
            __asm__ __volatile__("fldt %2\n\tfnclex\n\tfistps %1\n\tfnstsw %%ax" : "=&a"(w16), "=m"(i16) : "m"(*x) : SY_ST);
            __asm__ __volatile__("fldt %2\n\tfnclex\n\tfistpl %1\n\tfnstsw %%ax" : "=&a"(w32), "=m"(i32) : "m"(*x) : SY_ST);
            __asm__ __volatile__("fldt %2\n\tfnclex\n\tfistpll %1\n\tfnstsw %%ax" : "=&a"(w64), "=m"(i64) : "m"(*x) : SY_ST);
            const uint16_t wr = sy_frndint(x, &r);
            data("%d.%02X %04X:%04X %08X:%04X %08X%08X:%04X", rc, k, i16, w16, (unsigned)i32, w32, (unsigned)i64[1], (unsigned)i64[0], w64);
            sy_put(&r, wr);
            data("\r\n");
        }
    }
    // FST to float and double, rounded and not: the trig inputs 40h-4Fh.
    for (int rc = 0; rc < 4; rc++) {
        sy_cw((uint16_t)(0x37f | rc << 10));
        for (int k = 0; k < 16; k++) {
            const sy_x80 *const x = &sy_in_trig[0x40 + k];
            uint32_t f, d[2];
            uint16_t wf, wd;
            __asm__ __volatile__("fldt %2\n\tfnclex\n\tfstps %1\n\tfnstsw %%ax" : "=&a"(wf), "=m"(f) : "m"(*x) : SY_ST);
            __asm__ __volatile__("fldt %2\n\tfnclex\n\tfstpl %1\n\tfnstsw %%ax" : "=&a"(wd), "=m"(d) : "m"(*x) : SY_ST);
            data("f%d.%02X %08X:%04X %08X%08X:%04X\r\n", rc, 0x40 + k, (unsigned)f, wf, (unsigned)d[1], (unsigned)d[0], wd);
        }
    }
    sy_fpu_end();
    section_end("sy_fist");
}
static void sy_prec(void)
{
    if (!section_begin("sy_prec")) return;
    sy_fpu_begin();
    data("prec %08X\r\n", (unsigned)sy_hash(sy_in_prec, 96));
    static const uint16_t controls[] = {0x07f, 0x27f, 0x37f};
    for (int k = 0; k < 48; k++)
        for (int p = 0; p < 3; p++) {
            const sy_x80 *const a = &sy_in_prec[k * 2], *const b = &sy_in_prec[k * 2 + 1];
            sy_x80 r;
            uint16_t sw;
            sy_cw(controls[p]);
            data("%02X.%d", k, p);
            sw = sy_fadd(a, b, &r); sy_put(&r, sw);
            sw = sy_fsub(a, b, &r); sy_put(&r, sw);
            sw = sy_fmul(a, b, &r); sy_put(&r, sw);
            sw = sy_fdiv(a, b, &r); sy_put(&r, sw);
            sw = sy_fsqrt(a, &r); sy_put(&r, sw);
            data("\r\n");
        }
    // Does it reach the transcendentals? FSIN, F2XM1, FYL2X and FPATAN of 16 inputs under each, "=" where 64 bits gave
    // the same.
    for (int k = 0; k < 16; k++) {
        sy_x80 r[3][4];
        uint16_t sw[3][4];
        for (int p = 0; p < 3; p++) {
            sy_cw(controls[p]);
            sw[p][0] = sy_fsin(&sy_in_trig[0x40 + k], &r[p][0]);
            sw[p][1] = sy_f2xm1(&sy_in_f2xm1[0x60 + k], &r[p][1]);
            sw[p][2] = sy_fyl2x(&sy_in_log[(0x80 + k) * 2], &sy_in_log[(0x80 + k) * 2 + 1], &r[p][2]);
            sw[p][3] = sy_fpatan(&sy_in_atan[(0x50 + k) * 2], &sy_in_atan[(0x50 + k) * 2 + 1], &r[p][3]);
        }
        data("t%X", k);
        for (int p = 0; p < 2; p++)
            for (int i = 0; i < 4; i++)
                if (sy_same(&r[p][i], &r[2][i])) data(" =");
                else sy_put(&r[p][i], sw[p][i]);
        data("\r\n");
    }
    sy_fpu_end();
    section_end("sy_prec");
}

// ---------------------------------------------------------------- sy_mxcsr: SSE rounding, denormals, NaNs
#define SY_SSE(name, instruction) \
    static uint32_t name(uint32_t a, uint32_t b, uint32_t csr, uint32_t *after) \
    { \
        uint32_t r; \
        __asm__ __volatile__("ldmxcsr %4\n\tmovss %2, %%xmm0\n\tmovss %3, %%xmm1\n\t" instruction "\n\tmovss %%xmm0, %0\n\tstmxcsr %1" \
                             : "=m"(r), "=m"(*after) : "m"(a), "m"(b), "m"(csr) : "xmm0", "xmm1"); \
        return r; \
    }
SY_SSE(sy_addss, "addss %%xmm1, %%xmm0")
SY_SSE(sy_subss, "subss %%xmm1, %%xmm0")
SY_SSE(sy_mulss, "mulss %%xmm1, %%xmm0")
SY_SSE(sy_divss, "divss %%xmm1, %%xmm0")
SY_SSE(sy_minss, "minss %%xmm1, %%xmm0")
SY_SSE(sy_maxss, "maxss %%xmm1, %%xmm0")
SY_SSE(sy_sqrtss, "sqrtss %%xmm0, %%xmm0")
SY_SSE(sy_cmpltss, "cmpltss %%xmm1, %%xmm0")
static void sy_mxcsr(void)
{
    if (!section_begin("sy_mxcsr")) return;
    uint32_t saved;
    __asm__ __volatile__("stmxcsr %0" : "=m"(saved));
    static uint8_t image[512 + 16];
    uint32_t *const fx = (uint32_t *)(((uintptr_t)image + 15) & ~15u);
    __asm__ __volatile__("fxsave (%0)" : : "r"(fx) : "memory");
    const uint32_t mask = fx[7] ? fx[7] : 0xffbf;
    data("mxcsr %08X mask %08X\r\n", (unsigned)saved, (unsigned)mask);
    static const uint32_t controls[] = {0x1f80, 0x3f80, 0x5f80, 0x7f80, 0x9f80, 0x1fc0, 0x9fc0}; // rounding 0-3, FZ, DAZ, both
    static uint32_t (*const run[])(uint32_t, uint32_t, uint32_t, uint32_t *) = {sy_addss, sy_subss, sy_mulss, sy_divss, sy_minss, sy_maxss,
                                                                                sy_sqrtss, sy_cmpltss};
    for (unsigned c = 0; c < sizeof controls / 4; c++) {
        if (controls[c] & ~mask) { data("%04X not available\r\n", (unsigned)controls[c]); continue; } // a reserved bit would fault
        data("%04X\r\n", (unsigned)controls[c]);
        for (int k = 0; k < 40; k++) {
            data("%02X", k);
            for (int op = 0; op < 8; op++) {
                uint32_t after;
                if (c > 0 && c < 4 && (op == 4 || op == 5 || op == 7)) continue; // min, max, compare: no rounding
                const uint32_t r = run[op](sy_in_floats[k * 2], sy_in_floats[k * 2 + 1], controls[c], &after);
                data(" %08X:%02X", (unsigned)r, (unsigned)(after & 0x3f));
            }
            data("\r\n");
        }
    }
    for (int rc = 0; rc < 4; rc++) {
        const uint32_t csr = 0x1f80 | (uint32_t)rc << 13;
        for (int k = 0; k < 24; k++) {
            uint32_t near, chop, flags_near, flags_chop;
            __asm__ __volatile__("ldmxcsr %3\n\tcvtss2si %2, %0\n\tstmxcsr %1" : "=&r"(near), "=m"(flags_near) : "m"(sy_in_cvtf[k]), "m"(csr));
            __asm__ __volatile__("ldmxcsr %3\n\tcvttss2si %2, %0\n\tstmxcsr %1" : "=&r"(chop), "=m"(flags_chop) : "m"(sy_in_cvtf[k]), "m"(csr));
            data("%s%d.%02X %08X:%02X %08X:%02X", k % 4 ? " " : "", rc, k, (unsigned)near, (unsigned)(flags_near & 0x3f), (unsigned)chop,
                 (unsigned)(flags_chop & 0x3f));
            if (k % 4 == 3) data("\r\n");
        }
        data("i%d", rc);
        for (int k = 0; k < 8; k++) {
            uint32_t r, after;
            __asm__ __volatile__("ldmxcsr %3\n\tcvtsi2ss %2, %%xmm0\n\tmovss %%xmm0, %0\n\tstmxcsr %1" : "=m"(r), "=m"(after)
                                 : "m"(sy_in_cvti[k]), "m"(csr) : "xmm0");
            data(" %08X:%02X", (unsigned)r, (unsigned)(after & 0x3f));
        }
        data("\r\n");
    }
    __asm__ __volatile__("ldmxcsr %0" : : "m"(saved));
    section_end("sy_mxcsr");
}

// ---------------------------------------------------------------- sy_dma_get: the pusher ahead of PGRAPH
#define SY_SAMPLES 160
static void sy_busy_case(int variant)
{
    static struct { uint32_t t, get, status, cache; } log[SY_SAMPLES];
    static struct { uint32_t value, count; } kinds[32];
    uint32_t marks[16], kind_count = 0, samples = 0, n = 0;
    raster_idle();
    pb_reset();
    uint32_t *const base = pb_begin();
    uint32_t *p = base;
    p = pb_push1(p, NV097_SET_BLEND_ENABLE, 1);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_SFACTOR, 0x0302);
    p = pb_push1(p, NV097_SET_BLEND_FUNC_DFACTOR, 0x0303);
    p = pb_push1(p, NV097_BREAK_VERTEX_BUFFER_CACHE, 0);
    for (int d = 0; d < 8; d++) { // 12 full-screen rectangles each
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_TRIANGLES);
        p = pb_push1(p, 0x40000000 | NV097_DRAW_ARRAYS, (uint32_t)(72 - 1) << 24 | (uint32_t)(d * 72));
        p = pb_push1(p, NV097_SET_BEGIN_END, NV097_SET_BEGIN_END_OP_END);
        if (variant == 1) p = pb_push1(p, NV097_WAIT_FOR_IDLE, 0);
        if (variant == 2) p = pb_push1(p, 0x50, 0x5000 + d); // the channel's reference count
        marks[d] = (uint32_t)(p - base) * 4;
        for (int k = 0; k < 64; k++) p = pb_push1(p, NV097_NO_OPERATION, 0);
    }
    for (int k = 0; k < 300; k++) p = pb_push1(p, NV097_NO_OPERATION, 0);
    const uint32_t end = (uint32_t)(p - base) * 4, from = (uint32_t)base & 0x03ffffff;
    uint32_t last_get = sy_g(0x800044), last_status = sy_g(0x400700);
    data("case %d base %08X get %08X idle status %08X end %X marks", variant, (unsigned)from, (unsigned)last_get, (unsigned)last_status, (unsigned)end);
    for (int d = 0; d < 8; d++) data(" %X", (unsigned)marks[d]);
    data("\r\n");
    last_get = last_status = ~0u;
    pb_end(p);
    const uint32_t start = sy_t();
    uint32_t quiet = 0;
    for (;;) {
        const uint32_t get = sy_g(0x800044), status = sy_g(0x400700);
        const uint32_t cache = variant == 2 ? sy_g(0x800048) : (sy_g(0x3210) & 0xffff) << 16 | (sy_g(0x3270) & 0xffff);
        const uint32_t t = sy_t() - start;
        samples++;
        unsigned k = 0;
        while (k < kind_count && kinds[k].value != status) k++;
        if (k < 32) {
            if (k == kind_count) { kinds[k].value = status; kinds[k].count = 0; kind_count++; }
            kinds[k].count++;
        }
        if ((get != last_get || status != last_status) && n < SY_SAMPLES) {
            log[n].t = t; log[n].get = get; log[n].status = status; log[n++].cache = cache;
        }
        last_get = get;
        last_status = status;
        if (get - from == end && !status) { if (!quiet) quiet = t ? t : 1; }
        else quiet = 0;
        if ((quiet && t - quiet > SY_US(100)) || t > SY_MS(500)) break;
    }
    data("samples %u logged %u done %X\r\n", (unsigned)samples, (unsigned)n, (unsigned)quiet);
    uint32_t before = 0;
    for (unsigned k = 0; k < n; k++) {
        data("%X,%X,%X,%X%s", (unsigned)(log[k].t - before), (unsigned)(log[k].get - from), (unsigned)log[k].status, (unsigned)log[k].cache,
             k % 6 == 5 || k + 1 == n ? "\r\n" : " ");
        before = log[k].t;
    }
    data("status values");
    for (unsigned k = 0; k < kind_count; k++) data(" %08X*%u", (unsigned)kinds[k].value, (unsigned)kinds[k].count);
    data("\r\n");
    raster_idle();
    pb_reset();
}
static void sy_gpu_busy(void)
{
    if (!section_begin("sy_dma_get")) return;
    if (!gpu_ready("sy_dma_get")) { section_end("sy_dma_get"); return; } // a GPU that runs, its errors taken
    gpu_mask();
    raster_setup(0);
    raster_texturing(TEXTURE_NONE, 0);
    raster_depth(NV097_SET_DEPTH_FUNC_V_ALWAYS, 0);
    raster_clear(1, 1, 0);
    raster_idle();
    raster_begin();
    for (int k = 0; k < 96; k++) raster_flat(0, 0, SURFACE_W, SURFACE_H, 1000, 0.25f);
    __asm__ __volatile__("sfence");
    for (int variant = 0; variant < 3 && raster_timeouts < 3; variant++) sy_busy_case(variant);
    // The registers at rest.
    data("idle %08X %08X %08X %08X %08X %08X\r\n", (unsigned)sy_g(0x400700), (unsigned)sy_g(0x3214), (unsigned)sy_g(0x3220), (unsigned)sy_g(0x3228),
         (unsigned)sy_g(0x3210), (unsigned)sy_g(0x3270));
    gpu_base();
    gpu_unmask();
    section_end("sy_dma_get");
}

static void sy_tests(void)
{
    sy_cpuid();
    sy_vblank();
    sy_fields();
    sy_ptimer();
    sy_pci_dump();
    sy_access();
    sy_smbus();
    sy_pm_dump();
    sy_rtc_pit();
    sy_ac97();
    sy_pad();
    sy_hdd();
    sy_rcp();
    sy_trig();
    sy_xlog();
    sy_fist();
    sy_prec();
    sy_mxcsr();
}


// ---------------------------------------------------------------- preamble: called by main.c before the first section
// The Conexant's field counter (06h) and the encoder's field pin (PM C0h bit 5) over 300 ms at three points: before
// the video mode is set, after it, and after the graphics start. Published console testing found the counter counting
// 0-3 without Direct3D-like setup and the encoder's SMBus reads wrong once it has run. Each change as "t,06h,pin", t in
// TSC ticks from the start.
typedef struct { uint32_t t; uint8_t value, pin; } field_change;
static field_change field_log[3][64];
static unsigned field_changes[3], field_reads[3], field_failed[3];
static void field_sample(int k)
{
    unsigned last = ~0u;
    const uint32_t start = sy_t();
    while (sy_t() - start < SY_MS(300)) {
        ULONG value = 0;
        if (!NT_SUCCESS(HalReadSMBusValue(0x8a, 0x06, FALSE, &value))) {
            if (++field_failed[k] > 16) break;
            continue;
        }
        const unsigned pin = sy_in8(sy_pm() + 0xc0) >> 5 & 1, v = (value & 0xff) << 8 | pin;
        field_reads[k]++;
        if (v != last && field_changes[k] < 64)
            field_log[k][field_changes[k]++] = (field_change){sy_t() - start, (uint8_t)value, (uint8_t)pin};
        last = v;
    }
}
static void field_report(int k)
{
    static const char *const when[3] = {"before the video mode", "after the video mode", "after the graphics start"};
    data("field %s:", when[k]);
    for (unsigned n = 0; n < field_changes[k]; n++)
        data(" %X,%02X,%u", (unsigned)field_log[k][n].t, field_log[k][n].value, field_log[k][n].pin);
    data(" reads %u failed %u\r\n", field_reads[k], field_failed[k]);
    out("field %s: %u changes in %u reads", when[k], field_changes[k], field_reads[k]);
}
// PM C0h (bit 5: the encoder's field pin) with the raster register, 100 ms at a read every ~2 us: each change of
// C0h as "t,CCRRRRRR" (t in TSC ticks from the start, CC the byte, RRRRRR the raster register's low 24 bits).
static void pin_raster(const char *tag)
{
    static uint32_t when[64], what[64];
    unsigned n = 0, reads = 0, high = 0;
    uint32_t last = ~0u;
    const uint32_t start = sy_t();
    for (;;) {
        const uint32_t v = sy_in8(sy_pm() + 0xc0), r = sy_g(SY_RASTER), t = sy_t() - start;
        reads++;
        high += v >> 5 & 1;
        if (v != last && n < 64) { when[n] = t; what[n++] = v << 24 | (r & 0xffffff); }
        last = v;
        if (t > SY_MS(100)) break;
    }
    data("pin and raster %s: reads %u high %u changes", tag, reads, high);
    for (unsigned k = 0; k < n; k++) data(" %X,%08X", (unsigned)when[k], (unsigned)what[k]);
    data("\r\n");
}
