// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The APU for the sound tests: its registers, voices and mix readback, the front end, the DSPs' memories and tables, and
// a bring-up in the order DirectSound uses, with the probe's own GP program.
static volatile uint32_t *const apu = (volatile uint32_t *)0xFE800000u;
static uint32_t rd(uint32_t offset) { return apu[offset / 4]; }
static void wr(uint32_t offset, uint32_t value) { apu[offset / 4] = value; }

static int fe_timeouts;
static void fe(uint32_t method, uint32_t value)
{
    for (int i = 0; i < 2000000; i++) {
        if ((rd(0x20010) & ~3u) >= 0x10) {
            wr(0x20000 + method, value);
            return;
        }
    }
    fe_timeouts++;
}
static void fe_settle(void)
{
    uint32_t last = 0;
    for (int i = 0; i < 200; i++) {
        uint32_t now = rd(0x20010) & ~3u;
        if (i && now == last) break;
        last = now;
        Sleep(1);
    }
    Sleep(2);
}

static uint32_t pci_command(int enable)
{
    ULONG value = 0;
    HalReadWritePCISpace(0, 5, 4, &value, 4, FALSE); // device 5 function 0: the APU
    if (enable && (value & 6) != 6) {
        value |= 6;
        HalReadWritePCISpace(0, 5, 4, &value, 4, TRUE);
        HalReadWritePCISpace(0, 5, 4, &value, 4, FALSE);
    }
    return value;
}

// ---------------------------------------------------------------- tables and sources
static uint8_t *voices, *sge, *ssl, *hrtf_target, *hrtf_current, *notify, *samples, *silence;
static uint32_t voices_p, sge_p, ssl_p, hrtf_target_p, hrtf_current_p, notify_p, samples_p, silence_p;

// Source buffers in the sample page (SGE entry 0), as byte offsets: each is 32 samples.
enum { SRC_DC = 0x000, SRC_IMPULSE = 0x040, SRC_U8_DC = 0x080, SRC_DC_SMALL = 0x0C0,
       SRC_IMPULSE16 = 0x100, SRC_IMPULSE64 = 0x200, SRC_DC_LONG = 0x400,
       SRC_STEREO_IMPULSE = 0xC00, SRC_TONE4 = 0x280, SRC_ADPCM = 0x300,
       SRC_STEREO_SPLIT = 0xC80, SRC_DC_TINY = 0xD00, SRC_W32_TOP = 0xE00, SRC_W32_LOW = 0xE80,
       SRC_STEREO_DC = 0xF00 };
#define DC_LEVEL 0x4000 // S16 half scale: 400000h in the 24-bit mix
static void fill_sources(void)
{
    int16_t *dc = (int16_t *)(samples + SRC_DC), *impulse = (int16_t *)(samples + SRC_IMPULSE);
    int16_t *small = (int16_t *)(samples + SRC_DC_SMALL);
    for (int n = 0; n < 32; n++) {
        dc[n] = DC_LEVEL;
        impulse[n] = n == 0 ? DC_LEVEL : 0;
        small[n] = 0x0100; // 010000h in the mix: room for a 31-tap sum without saturating
        samples[SRC_U8_DC + n] = 0xC0; // unsigned 8-bit: 40h above the 80h midpoint
    }
    for (int n = 0; n < 1024; n++) ((int16_t *)(samples + SRC_DC_LONG))[n] = DC_LEVEL; // a 1024-sample loop
    ((int16_t *)(samples + SRC_IMPULSE16))[0] = DC_LEVEL; // 16-sample loop, impulse first
    ((int16_t *)(samples + SRC_IMPULSE64))[0] = DC_LEVEL; // 64-sample loop, impulse first
    ((int16_t *)(samples + SRC_STEREO_IMPULSE))[0] = DC_LEVEL; // stereo 32-frame loop, impulse in both
    ((int16_t *)(samples + SRC_STEREO_IMPULSE))[1] = DC_LEVEL;
    ((int16_t *)(samples + SRC_STEREO_SPLIT))[0] = DC_LEVEL; // stereo 32-frame loop: impulse 4000h left,
    ((int16_t *)(samples + SRC_STEREO_SPLIT))[1] = 0x1000;   // 1000h right
    for (int n = 0; n < 32; n++) ((int16_t *)(samples + SRC_DC_TINY))[n] = 0x0080; // 008000h in the mix
    for (int n = 0; n < 32; n++) { // 32-bit words: 200000h in the top three bytes, and in the low three
        ((uint32_t *)(samples + SRC_W32_TOP))[n] = 0x20000000u;
        ((uint32_t *)(samples + SRC_W32_LOW))[n] = 0x00200000u;
    }
    for (int n = 0; n < 32; n++) { // stereo DC: 4000h left, 1000h right
        ((int16_t *)(samples + SRC_STEREO_DC))[2 * n] = DC_LEVEL;
        ((int16_t *)(samples + SRC_STEREO_DC))[2 * n + 1] = 0x1000;
    }
    for (int n = 0; n < 32; n++) // a tone at a quarter of the sample rate: +, 0, -, 0
        ((int16_t *)(samples + SRC_TONE4))[n] = n % 4 == 0 ? DC_LEVEL : n % 4 == 2 ? -DC_LEVEL : 0;
    // One mono ADPCM block: header sample 1000h, step index 20, then 64 four-bit codes 0-F twice over.
    ((int16_t *)(samples + SRC_ADPCM))[0] = 0x1000;
    samples[SRC_ADPCM + 2] = 20;
    for (int n = 0; n < 32; n++) samples[SRC_ADPCM + 4 + n] = (uint8_t)(((2 * n) & 15) | (((2 * n + 1) & 15) << 4));
}

// ---------------------------------------------------------------- voices
typedef struct {
    uint32_t vol[3]; // TAR_VOLA..C
    uint32_t vbin, fmt, env0, enva, misc, fca, fcb, base, hrtf, on, end;
    uint32_t env1, envf, lfo_delay, lfo_env, lfo_mod; // ENV1, ENVF, LFO delays, release + LFO rates, LFO amounts
    int16_t pitch;
    int three_d;
} voice_t;

static void vol_route(voice_t *v, int route, uint32_t att)
{
    att &= 0xfff;
    if (route < 6) {
        uint32_t *w = &v->vol[route / 2];
        int shift = route & 1 ? 20 : 4;
        *w = (*w & ~(0xfffu << shift)) | (att << shift);
    } else {
        int shift = route == 6 ? 0 : 16;
        for (int k = 0; k < 3; k++)
            v->vol[k] = (v->vol[k] & ~(0xfu << shift)) | (((att >> (4 * k)) & 15) << shift);
    }
}
static void bin_route(voice_t *v, int route, int bin)
{
    static const int shift[6] = {0, 5, 10, 16, 21, 26};
    if (route < 6) v->vbin = (v->vbin & ~(31u << shift[route])) | ((uint32_t)bin << shift[route]);
    else v->fmt = (v->fmt & ~(31u << (route == 6 ? 0 : 5))) | ((uint32_t)bin << (route == 6 ? 0 : 5));
}

#define FMT_S16 ((1u << 30) | (1u << 28))
#define FMT_U8 0u
#define FMT_LOOP (1u << 25)
#define FMT_HEADROOM(h) ((uint32_t)(h) << 13)

// A mono looping voice, every route off, full sustain, DirectSound's voice-format headroom (7).
static voice_t voice_new(int three_d, uint32_t source, uint32_t format)
{
    voice_t v;
    memset(&v, 0, sizeof v);
    v.vol[0] = v.vol[1] = v.vol[2] = 0xffffffffu;
    v.fmt = format | FMT_LOOP | FMT_HEADROOM(7) | (31u << 5) | 31u;
    v.vbin = 0x7fffffffu & ~0x8000u;
    v.enva = 0xffu << 24; // sustain level FFh, decay 0, hold 0
    v.base = source;
    v.hrtf = 0xffff;
    v.on = 2u << 28; // amplitude envelope starts at ATTACK (rate 0), filter envelope OFF
    v.three_d = three_d;
    v.end = 31;
    return v;
}

static int next_2d = 64, next_3d = 0;
// How voices start: 0 as the v1 probe did (configure, VOICE_ON), 1 as DirectSound does (VOICE_LOCK
// around the update, then VOICE_PAUSE with the pause bit clear after VOICE_ON).
static int dsound_style = 1;
static int voice_start(const voice_t *v)
{
    int handle = v->three_d ? next_3d++ : next_2d++;
    fe(0x2f8, handle);
    if (dsound_style) fe(0x2fc, 1);
    fe(0x304, v->fmt);
    fe(0x318, v->misc);
    fe(0x308, v->env0);
    fe(0x30c, v->enva);
    fe(0x310, v->env1);
    fe(0x314, v->envf);
    fe(0x350, v->lfo_delay);
    fe(0x36c, v->lfo_env);
    fe(0x370, v->lfo_mod);
    fe(0x374, v->fca);
    fe(0x378, v->fcb);
    fe(0x300, v->vbin);
    fe(0x360, v->vol[0]);
    fe(0x364, v->vol[1]);
    fe(0x368, v->vol[2]);
    fe(0x37c, (uint32_t)(uint16_t)v->pitch << 16); // 0: 48 kHz, one source sample a mix sample
    fe(0x31c, v->hrtf);
    fe(0x3a0, v->base);
    fe(0x3a4, 0);  // loop start
    fe(0x3dc, v->end); // end: 31 for a 32-sample loop
    fe(0x3d8, 0);  // cursor
    fe(0x120, ((v->three_d ? 2u : 1u) << 16) | 0xffff); // top of the 3D or 2D list
    fe(0x124, v->on | (uint32_t)handle);
    if (dsound_style) {
        fe(0x140, (uint32_t)handle); // VOICE_PAUSE, pause bit (18) clear
        fe(0x2fc, 0);
    }
    return handle;
}
static void voice_stop(int handle) { fe(0x128, handle); }

static void headroom(int bin, int amount) { fe(0x200 + 4 * bin, amount & 7); }
static void hrtf_headroom(int amount) { fe(0x280, amount & 7); }



#define SETTLE_MS 80
static const int32_t REF = DC_LEVEL << 8;

// ---------------------------------------------------------------- bring-up
static uint32_t xgscnt_delta(void)
{
    uint32_t a = rd(0x200c);
    timed_sleep(100);
    return rd(0x200c) - a;
}

// nxdk's AC97 descriptor rings are a static global (ac97Device), handed to the controller by the
// physical address of their first entry. A ring that crosses into a page that isn't physically next
// hands the controller whatever that page holds (in v9's first build, code: descriptors 28-31 sent
// the S/PDIF DMA to 0DEB0004h). Then the controller reads rings of our own, every entry the silent
// buffer, and nxdk's later refills only move the last valid entry.
extern AC97_DEVICE ac97Device;
static int ac97_rings_contiguous(void)
{
    const ULONG s0 = MmGetPhysicalAddress((PVOID)&ac97Device.pcmSpdifDescriptor[0]);
    const ULONG s1 = MmGetPhysicalAddress((PVOID)&ac97Device.pcmSpdifDescriptor[31]);
    const ULONG p0 = MmGetPhysicalAddress((PVOID)&ac97Device.pcmOutDescriptor[0]);
    const ULONG p1 = MmGetPhysicalAddress((PVOID)&ac97Device.pcmOutDescriptor[31]);
    return s1 - s0 == 31 * 8 && p1 - p0 == 31 * 8;
}
static void ac97_own_rings(void)
{
    uint32_t ring_p;
    uint32_t *ring = alloc_aligned(0x1000, 0x1000, &ring_p);
    if (!ring) return;
    for (int k = 0; k < 64; k++) {
        ring[k * 2] = silence_p;
        ring[k * 2 + 1] = 0x80000000u | 2048; // 2048 words, interrupt on completion (as nxdk's)
    }
    volatile uint32_t *mmio = (volatile uint32_t *)0xfec00000;
    volatile uint8_t *pb = (volatile uint8_t *)0xfec00000;
    mmio[0x170 >> 2] = ring_p;         // S/PDIF descriptors
    mmio[0x110 >> 2] = ring_p + 0x100; // PCM out descriptors
    pb[0x115] = 31;                    // last valid entries
    pb[0x175] = 31;
}
static void silence_callback(void *device, void *data)
{
    (void)device;
    (void)data;
    XAudioProvideSamples(silence, 4096, 0);
}

static void apu_bring_up(void)
{
    // Halt and reset as DirectSound does before configuring.
    wr(0x1004, 0);                    // interrupts off (this probe polls)
    wr(0x1510, rd(0x1510) | 1);
    wr(0x1100, (rd(0x1100) & ~0x60u) | 0x80); // front end halted
    wr(0x2000, rd(0x2000) & ~0x18u);  // sample counter off
    for (uint32_t list = 0x2054; list <= 0x2074; list += 4) wr(list, 0xffff);
    wr(0x3fffc, 0); // GP held in reset
    wr(0x5fffc, 1);

    wr(0x1100, 0x88);
    wr(0x2000, 0);
    wr(0x1500, 0);
    wr(0x1504, 0); // no idle-voice trap (DirectSound sets 8000h and handles the trap)
    wr(0x1508, 0x800040);
    wr(0x150c, 0);
    // Setup engine and EP FIFO profile.
    wr(0x2008, 0x800);
    wr(0x200c, 0);
    wr(0x2010, 0x800);
    wr(0x2014, 0x400);
    wr(0x2018, 0x7ff);
    wr(0x201c, 0);
    wr(0x2020, 0x600);
    wr(0x2024, 0x100);
    wr(0x2028, 0x100);
    wr(0x402c, 0x600);
    wr(0x403c, 0x3800);
    // Front-end profile.
    wr(0x1104, 0xff);
    wr(0x1108, 0x3f);
    wr(0x111c, 0x7f);
    wr(0x1124, 0x1fff);
    wr(0x1138, 0x7ff);
    wr(0x1158, 0x20);
    wr(0x112c, 0);
    wr(0x1130, 0x08000000);
    wr(0x1140, 0);
    wr(0x1144, 0x08000000);
    wr(0x1150, 0);
    wr(0x1154, 0x08000000);
    wr(0x1510, rd(0x1510) & ~1u);
    wr(0x1100, rd(0x1100) & ~0xe0u); // front end free-running
    wr(0x1100, rd(0x1100) | 0x1007);
    wr(0x2000, rd(0x2000) | 7);

    // Tables.
    for (int n = 0; n < 256; n++) ((volatile uint32_t *)(voices + n * 128))[0x7c / 4] = n & 0xffff;
    wr(0x202c, voices_p);
    wr(0x2038, hrtf_target_p);
    wr(0x203c, hrtf_current_p);
    wr(0x2030, sge_p);
    wr(0x2034, ssl_p);
    wr(0x115c, notify_p);
    fe(0x2a4, 0xfff);
    fe(0x2b0, 0xfff);
    fe(0x2a0, 0xfff);
    fe(0x2a8, 0xfff);
    fe(0x2ac, 0xfff);
    fe(0x804, 0x7ff);
    fe(0x808, silence_p);
    fe(0x804, 0); // the sample page is SGE entry 0
    fe(0x808, samples_p);
    fe(0x2c0, 16 | 17 << 8 | 18 << 16 | 19u << 24); // HRTF submixes: bins 16-19
    hrtf_headroom(0);
    for (int bin = 0; bin < 32; bin++) headroom(bin, 0);
    fe_settle();
}

// ---------------------------------------------------------------- diagnostics
static int show_dumps = 1; // v9 keeps the bring-up's dumps off the pages
static void dump_state(const char *tag)
{
    if (!show_dumps) return;
    out("%s FECTL %08X ISTS %08X DEC %X/%X", tag, (unsigned)rd(0x1100), (unsigned)rd(0x1000),
        (unsigned)rd(0x1300), (unsigned)rd(0x1304));
    out(" lists %X %X %X/%X %X %X/%X %X %X CNT %X", (unsigned)rd(0x2054), (unsigned)rd(0x2058),
        (unsigned)rd(0x205c), (unsigned)rd(0x2060), (unsigned)rd(0x2064), (unsigned)rd(0x2068),
        (unsigned)rd(0x206c), (unsigned)rd(0x2070), (unsigned)rd(0x2074), (unsigned)rd(0x200c));
}
static void dump_voice(int handle, const char *tag)
{
    if (!show_dumps) return;
    volatile uint32_t *r = (volatile uint32_t *)(voices + handle * 128);
    out("%s v%02X 00 %08X 04 %08X 20 %08X 24 %08X", tag, handle, (unsigned)r[0], (unsigned)r[1],
        (unsigned)r[8], (unsigned)r[9]);
    out("  34 %08X 54 %08X 58 %08X 5C %08X", (unsigned)r[0x34 / 4], (unsigned)r[0x54 / 4],
        (unsigned)r[0x58 / 4], (unsigned)r[0x5c / 4]);
    out("  60 %08X 64 %08X 7C %08X", (unsigned)r[0x60 / 4], (unsigned)r[0x64 / 4], (unsigned)r[0x7c / 4]);
}
// Every mix bin and the X:C00 alias: how many words are nonzero, and the first.
static int scan_mix(const char *tag)
{
    int count = 0, first = -1;
    uint32_t value = 0;
    for (int n = 0; n < 1024; n++) {
        const uint32_t v = rd(0x35000 + n * 4) & 0xffffff;
        if (v) { if (first < 0) { first = n; value = v; } count++; }
    }
    if (show_dumps)
        out("%s mix nonzero %d first %d=%06X  C00 %06X %06X", tag, count, first, (unsigned)value,
            (unsigned)(rd(0x33000) & 0xffffff), (unsigned)(rd(0x33004) & 0xffffff));
    return count;
}
// Starts the baseline voice (DC into bin 0, a 1024-sample loop so its cursor visibly moves while it
// plays), dumps it twice and scans the mix; stops it.
static int baseline(const char *tag)
{
    // v10 counted nonzero words, and a console whose GP never started (held in reset, Cerbios 3.1)
    // reads AA0100h from every mix word: a mix is heard when the voice changes bin 0.
    uint32_t before[32];
    for (int n = 0; n < 32; n++) before[n] = rd(0x35000 + n * 4) & 0xffffff;
    voice_t v = voice_new(0, SRC_DC_LONG, FMT_S16);
    v.end = 1023;
    vol_route(&v, 0, 0);
    bin_route(&v, 0, 0);
    const int handle = voice_start(&v);
    timed_sleep(5);
    char label[16];
    snprintf(label, sizeof label, "%s+5", tag);
    dump_voice(handle, label);
    dump_state(label);
    timed_sleep(60);
    snprintf(label, sizeof label, "%s+65", tag);
    dump_voice(handle, label);
    scan_mix(label);
    int changed = 0;
    for (int n = 0; n < 32; n++) changed += (rd(0x35000 + n * 4) & 0xffffff) != before[n];
    out("%s: bin 0 word 0 %06X -> %06X, %d of 32 changed", tag, (unsigned)before[0],
        (unsigned)(rd(0x35000) & 0xffffff), changed);
    voice_stop(handle);
    Sleep(10);
    return changed;
}
// ---------------------------------------------------------------- DSP start
// v3 found neither DSP running the program put in its scratch pages: after the release GP P:0-2
// read 000000 and EP P:0-2 ADBEEF 112F20 909090. v4 asks what each DSP runs by having the program
// say so where the CPU can read it while the DSP runs (X memory, which v3 read back): it writes a
// mark naming the way it was loaded to X:10, then counts frames in X:11. Each frame it says the
// frame is done (X:FFFFC4 = 1), waits for the next frame's start (X:FFFFC5 bit 1) and clears it,
// as DirectSound's GP program does. A count that grows means frames reach the DSP.
#define MARK_SCRATCH 0xC0FFE1 // booted from the scratch pages, laid out as DirectSound does
#define MARK_P_HELD 0xC0FFE2  // written into P memory with the core held (RST 1), then released
#define MARK_P_RUN 0xC0FFE3   // written into P memory while running, then reset 3 -> 1 -> 3
static void program_image(volatile uint32_t *to, uint32_t mark)
{
    static const uint32_t words[] = {
        0x44f400, 0x000000, // p:0  move  #mark,x0
        0x447000, 0x000010, // p:2  move  x0,x:$10
        0x200013,           // p:4  clr   a
        0x547000, 0x000011, // p:5  move  a1,x:$11
        0x08f484, 0x000001, // p:7  movep #1,x:$ffffc4
        0x0a8581, 0x000009, // p:9  jclr  #1,x:$ffffc5,$9
        0x08f485, 0x000002, // p:b  movep #2,x:$ffffc5
        0x0140c0, 0x000001, // p:d  add   #1,a
        0x0c0005,           // p:f  jmp   $5
    };
    for (unsigned k = 0; k < sizeof words / sizeof words[0]; k++) to[k] = k == 1 ? mark : words[k];
}
// The probe's own GP program (v11), for a console whose kernel leaves no chime program in RAM
// (Cerbios 3.1 reports kernel 1.0.8008.135): first it asks what the GP's data buses answer past
// its memories, its answers in X:20-31 (gp_decode_report), then the mark in X:10 and v4's frame
// loop counting frames in X:11. The words are set by the program itself, before it reads, so a
// read that aliases RAM shows the word set there. v11 found Y:2123 reading Y:123 (Y repeats every
// 2000h words) and X:2123 reading zero; v12 asks which higher address bits each bus ignores.
#define MARK_OWN 0xC0FFE4
static const uint32_t own_sets[][3] = {{1, 0x123, 0x5a0123}, {1, 0x555, 0x5a0555}, {1, 0x556, 0x5a0556},
                                       {0, 0x123, 0x3c0123}, {0, 0x555, 0x3c0555}};
static const uint32_t own_reads[][2] = {{1, 0x1123}, {1, 0x3123}, {1, 0x4123},  {1, 0x8123},   {1, 0x10123},
                                        {1, 0x800123}, {1, 0xff0123}, {0, 0x3123}, {0, 0x4123}, {0, 0x8123},
                                        {0, 0x10123}, {0, 0x800123}, {0, 0xff0123}};
static const uint32_t own_writes[][3] = {{1, 0x4555, 0x111111}, {1, 0x2556, 0x333333}, {0, 0x4555, 0x222222}};
static const uint32_t own_rereads[][2] = {{1, 0x4555}, {1, 0x555}, {1, 0x556}, {0, 0x4555}, {0, 0x555}};
static unsigned own_program(volatile uint32_t *to)
{
    unsigned n = 0;
    // move #v,x0 (44F400 v); move x0,x:a / y:a (447000 / 4C7000 a); move x:a / y:a,x0 (44F000 / 4CF000 a)
    for (unsigned k = 0; k < sizeof own_sets / sizeof own_sets[0]; k++) {
        to[n++] = 0x44f400; to[n++] = own_sets[k][2];
        to[n++] = own_sets[k][0] ? 0x4c7000 : 0x447000; to[n++] = own_sets[k][1];
    }
    unsigned answer = 0x20;
    for (unsigned k = 0; k < sizeof own_reads / sizeof own_reads[0]; k++) {
        to[n++] = own_reads[k][0] ? 0x4cf000 : 0x44f000; to[n++] = own_reads[k][1];
        to[n++] = 0x447000; to[n++] = answer++;
    }
    for (unsigned k = 0; k < sizeof own_writes / sizeof own_writes[0]; k++) {
        to[n++] = 0x44f400; to[n++] = own_writes[k][2];
        to[n++] = own_writes[k][0] ? 0x4c7000 : 0x447000; to[n++] = own_writes[k][1];
    }
    for (unsigned k = 0; k < sizeof own_rereads / sizeof own_rereads[0]; k++) {
        to[n++] = own_rereads[k][0] ? 0x4cf000 : 0x44f000; to[n++] = own_rereads[k][1];
        to[n++] = 0x447000; to[n++] = answer++;
    }
    const unsigned loop = n; // program_image's words from its mark on, its addresses moved
    const uint32_t words[] = {0x44f400, MARK_OWN, 0x447000, 0x000010, 0x200013, 0x547000, 0x000011,
                              0x08f484, 0x000001, 0x0a8581, loop + 9,  0x08f485, 0x000002, 0x0140c0,
                              0x000001, 0x0c0000 | (loop + 5)};
    for (unsigned k = 0; k < sizeof words / sizeof words[0]; k++) to[n++] = words[k];
    return n;
}
static uint32_t dsp_base(int ep) { return ep ? 0x50000 : 0x30000; }
static uint32_t dsp_x(int ep, uint32_t a) { return rd(dsp_base(ep) + a * 4) & 0xffffff; }
static uint32_t dsp_p(int ep, uint32_t a) { return rd(dsp_base(ep) + 0xa000 + a * 4) & 0xffffff; }
static void dsp_reset(int ep, uint32_t value) { wr(dsp_base(ep) + 0xfffc, value); }
static const char *dsp_name(int ep) { return ep ? "EP" : "GP"; }

// What the DSPs hold before this probe touches them (left by the dashboard or an earlier run).
static void dsp_snapshot(void)
{
    for (int ep = 0; ep < 2; ep++)
        out("%s at start: RST %X P:0-3 %06X %06X %06X %06X", dsp_name(ep), (unsigned)rd(dsp_base(ep) + 0xfffc),
            (unsigned)dsp_p(ep, 0), (unsigned)dsp_p(ep, 1), (unsigned)dsp_p(ep, 2), (unsigned)dsp_p(ep, 3));
    out("GP at start: X:10 %06X X:11 %06X  EP X:10 %06X", (unsigned)dsp_x(0, 0x10), (unsigned)dsp_x(0, 0x11),
        (unsigned)dsp_x(1, 0x10));
}
// Which reset states let the CPU write and read the DSP's X and P memory (v2: not RST 0).
static void dsp_access(int ep, uint32_t reset)
{
    dsp_reset(ep, reset);
    const uint32_t x = 0xAAAA00 | reset, p = 0xBBBB00 | reset;
    wr(dsp_base(ep) + 0x100 * 4, x);
    wr(dsp_base(ep) + 0xa000 + 0x7f0 * 4, p);
    out("%s RST %X: X:100 %06X P:7F0 %06X (wrote %06X %06X)", dsp_name(ep), (unsigned)reset,
        (unsigned)dsp_x(ep, 0x100), (unsigned)dsp_p(ep, 0x7f0), (unsigned)x, (unsigned)p);
}

// A DSP's tables as DirectSound lays them out (its 422BC9h for the GP, 422D08h for the EP): a
// 2-page output FIFO, and the scratch pages P RAM boots from (0x800 words from offset 0) behind a
// 16 KB-aligned table, `backed` pages behind its first entries and the rest of its `max_sge` + 1
// entries on the last of them. BF2's GP: 8 pages, max SGE 8. The kernel's: max SGE 608h, its chime
// program streaming a delay line through scratch C000h-8C000h.
static volatile uint32_t *scratch_image[2];
static void dsp_tables(int ep, uint32_t backed, uint32_t max_sge)
{
    uint32_t fifo_table_p, fifo_p, scratch_table_p, scratch_p;
    uint32_t *fifo_table = alloc_phys(0x1000, &fifo_table_p);
    uint32_t *scratch_table = alloc_phys((max_sge + 1) * 8 + 0x1000, &scratch_table_p);
    uint8_t *fifo = alloc_aligned(0x2000, 0x1000, &fifo_p);
    uint32_t *scratch = alloc_phys(backed * 0x1000, &scratch_p);
    scratch_image[ep] = 0;
    if (!fifo_table || !scratch_table || !fifo || !scratch) { out("%s tables: no memory", dsp_name(ep)); return; }
    for (int page = 0; page < 2; page++) fifo_table[page * 2] = fifo_p + page * 0x1000;
    for (uint32_t entry = 0; entry <= max_sge; entry++)
        scratch_table[entry * 2] = scratch_p + (entry < backed ? entry : backed - 1) * 0x1000;
    program_image(scratch, MARK_SCRATCH);
    scratch_image[ep] = scratch;
    const uint32_t dsp = dsp_base(ep);
    wr(ep ? 0x204c : 0x2044, fifo_table_p);
    wr(dsp + 0xff00, 0);
    wr(dsp + 0xff04, 0);
    wr(ep ? 0x20e0 : 0x20d8, 1); // FIFO pages - 1
    if (!ep) {
        wr(0x1148, 1);
        wr(0x3024, 0); // output FIFO 0: base, end
        wr(0x3028, 0x2000);
        for (uint32_t page = 0; page < 2; page++) { fe(0x1800, page); fe(0x1808, fifo_p + page * 0x1000); }
        fe(0x1000, 0); // output buffer 0: base, length
        fe(0x1004, 0x2000);
        fe_settle();
    } else {
        wr(0x4024, 0);
        wr(0x4028, 0x2000);
    }
    wr(ep ? 0x2048 : 0x2040, scratch_table_p);
    wr(ep ? 0x20dc : 0x20d4, max_sge);
}
// DirectSound's release: RST 1, host registers FF10 and FF14, each FIFO's current pointer to its
// base, RST 3.
static void dsp_release(int ep)
{
    const uint32_t dsp = dsp_base(ep), fifos = ep ? 0x4000 : 0x3000;
    dsp_reset(ep, 1);
    wr(dsp + 0xff10, 1);
    wr(dsp + 0xff14, ep ? 0xffffffffu : 0xff);
    for (uint32_t f = 0; f < 4; f++) wr(fifos + 0x2c + f * 0x10, rd(fifos + 0x24 + f * 0x10));
    dsp_reset(ep, 3);
}
// Did the DSP start the program loaded with `mark`? Reports its P:0-3, X:10 and the frames it
// counted in 100 ms (1500 a second at 48 kHz: about 150).
static int dsp_check(int ep, const char *how, uint32_t mark)
{
    Sleep(20);
    const uint32_t seen = dsp_x(ep, 0x10), before = dsp_x(ep, 0x11);
    timed_sleep(100);
    const uint32_t after = dsp_x(ep, 0x11);
    out("%s %s: P:0-3 %06X %06X %06X %06X", dsp_name(ep), how, (unsigned)dsp_p(ep, 0), (unsigned)dsp_p(ep, 1),
        (unsigned)dsp_p(ep, 2), (unsigned)dsp_p(ep, 3));
    out("   RST %X X:10 %06X%s frames/100ms %d", (unsigned)rd(dsp_base(ep) + 0xfffc), (unsigned)seen,
        seen == mark ? " (the probe's)" : "", (int)((after - before) & 0xffffff));
    return seen == mark;
}

// The probe's own program (own_program), booted as kernel_gp_start boots the kernel's: the same
// tables, scratch pages and release.
static int own_gp_start(const char *how)
{
    dsp_reset(0, 0); // its host registers are set with the core in reset (the kernel's may be running)
    dsp_tables(0, 0x90, 0x608);
    if (!scratch_image[0]) return 0;
    const unsigned words = own_program(scratch_image[0]);
    for (unsigned k = words; k < 0x800; k++) scratch_image[0][k] = 0;
    dsp_reset(0, 0);
    dsp_release(0);
    return dsp_check(0, how, MARK_OWN);
}
static void fifo_moves(const char *tag)
{
    const uint32_t before = rd(0x302c);
    timed_sleep(100);
    const uint32_t after = rd(0x302c);
    out("%s: GP FIFO0 cur %X -> %X in 100 ms", tag, (unsigned)before, (unsigned)after);
}


