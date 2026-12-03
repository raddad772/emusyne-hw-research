// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
// The data file, sections and the state file.
//
// A section is a named block of measurements:
//     if (!section_begin("my_section")) return;   // 0: skipped (not selected, or it stopped an earlier run)
//     data("what %u\r\n", value);                  // raw lines, at most ~500 characters a call
//     data_words("label", words, n);               // "label n" then the words in hex, 8 a line
//     section_end("my_section");                   // writes the files to disk
// Names are unique, at most 20 characters, no spaces. Lines end in "\r\n". While a section is open, every screen
// line it prints (out()) is copied into the data as "| text", so probe-data.txt alone holds all of a run.
//
// Files go beside the XBE (D:\) or, when that cannot be written, to the root of E:. Every save is written through
// and flushed before the handle closes, so a section that stops the machine loses only itself.
//
// probe-state.txt holds "start NAME" and "done NAME" lines. At start-up a "start" without its "done" names a
// section that stopped an earlier run: it is skipped. "complete" (written at the end) clears the list.
//
// Selecting sections:
// - build time: PROBE_ONLY=",a,b," runs only those named; PROBE_SKIP=",a,b," skips those named (commas around
//   every name, e.g. make EXTRA='-DPROBE_SKIP="\",sy_pad,sy_hdd,\""');
// - run time: a probe-select.txt beside the XBE with lines "only NAME" and/or "skip NAME" (or a prefix ending in
//   '*': "skip snd_*").
// A section left out writes "#### NAME skipped".
#include <nxdk/mount.h>

#define DATA_MAX (3 * 1024 * 1024)
static char *data_text; // physically contiguous, so a guest RAM dump holds it whole
static unsigned data_used, data_lost;
static char save_base[4];
#define STATE_MAX 16384
static char state_text[STATE_MAX];
static char hung[64][24];
static int hung_count;
static char select_text[4096]; // probe-select.txt
static int section_open;

static void data(const char *format, ...)
{
    if (!data_text || data_used + 512 > DATA_MAX) { data_lost++; return; }
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(data_text + data_used, 512, format, args);
    va_end(args);
    if (n > 0) data_used += n < 511 ? (unsigned)n : 511u;
}
static void data_words(const char *label, const uint32_t *w, unsigned n)
{
    data("%s %u\r\n", label, n);
    for (unsigned k = 0; k < n; k++) data("%08X%s", (unsigned)w[k], k % 8 == 7 || k + 1 == n ? "\r\n" : " ");
}
static void screen_line_to_data(const char *text)
{
    if (section_open) data("| %s\r\n", text);
}
static void path_of(char *path, unsigned size, const char *name) { snprintf(path, size, "%s%s", save_base, name); }
static int save_text(const char *name, const char *text, unsigned length)
{
    if (!save_base[0]) return 0;
    char path[48];
    path_of(path, sizeof path, name);
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD wrote = 0;
    const BOOL written = WriteFile(file, text, length, &wrote, NULL);
    IO_STATUS_BLOCK status;
    const NTSTATUS flushed = NtFlushBuffersFile(file, &status);
    const BOOL closed = CloseHandle(file);
    return written && wrote == length && NT_SUCCESS(flushed) && closed;
}
static unsigned read_text(const char *name, char *text, unsigned size) // 0 if there is none
{
    char path[48];
    path_of(path, sizeof path, name);
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    const size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = 0;
    return (unsigned)length;
}
static void data_alloc(void)
{
    if (data_text) return;
    data_text = MmAllocateContiguousMemory(DATA_MAX);
    if (data_text) memset(data_text, 0, 4096);
    data(PROBE_TITLE " data\r\n");
}
static void data_start(void)
{
    data_alloc();
    static const char *const bases[2] = {"D:\\", "E:\\"};
    for (int k = 0; k < 2 && !save_base[0]; k++) {
        if (k == 1) nxMountDrive('E', "\\Device\\Harddisk0\\Partition1\\");
        snprintf(save_base, sizeof save_base, "%s", bases[k]);
        if (!save_text("probe-data.txt", "started\r\n", 9)) save_base[0] = 0;
    }
    if (!save_base[0]) return;
    read_text("probe-select.txt", select_text, sizeof select_text);
    static char text[STATE_MAX];
    if (!read_text("probe-state.txt", text, sizeof text) || strstr(text, "complete")) return;
    // "start NAME" without "done NAME": that section stopped the machine.
    for (char *at = strstr(text, "start "); at; at = strstr(at + 6, "start ")) {
        char name[24] = "", done[32];
        for (int k = 0; k < 23 && at[6 + k] > ' '; k++) { name[k] = at[6 + k]; name[k + 1] = 0; }
        snprintf(done, sizeof done, "done %s\r", name);
        if (!strstr(text, done) && hung_count < 64) snprintf(hung[hung_count++], sizeof hung[0], "%s", name);
    }
    for (int k = 0; k < hung_count; k++) {
        const unsigned used = (unsigned)strlen(state_text);
        snprintf(state_text + used, sizeof state_text - used, "start %s\r\n", hung[k]);
    }
}
static void save_all(void);
static unsigned section_errors_logged;
static void state_add(const char *what, const char *name)
{
    const unsigned used = (unsigned)strlen(state_text);
    snprintf(state_text + used, sizeof state_text - used, "%s %s\r\n", what, name);
    save_text("probe-state.txt", state_text, (unsigned)strlen(state_text));
}
// probe-select.txt: 1 if a line "WHAT NAME" (or "WHAT PREFIX*") names the section; *any is set if any WHAT line exists.
static int select_has(const char *what, const char *name, int *any)
{
    int found = 0;
    const size_t wn = strlen(what);
    for (const char *at = select_text; *at;) {
        const char *end = at;
        while (*end && *end != '\n' && *end != '\r') end++;
        if ((size_t)(end - at) > wn + 1 && !strncmp(at, what, wn) && at[wn] == ' ') {
            *any = 1;
            const char *n = at + wn + 1;
            const size_t len = (size_t)(end - n);
            if (len && n[len - 1] == '*') { if (!strncmp(name, n, len - 1)) found = 1; }
            else if (len == strlen(name) && !strncmp(name, n, len)) found = 1;
        }
        at = *end ? end + 1 : end;
    }
    return found;
}
static int section_selected(const char *name)
{
    char key[28];
    snprintf(key, sizeof key, ",%s,", name);
#ifdef PROBE_ONLY
    if (!strstr(PROBE_ONLY, key)) return 0;
#endif
#ifdef PROBE_SKIP
    if (strstr(PROBE_SKIP, key)) return 0;
#endif
    (void)key;
    int any_only = 0, any_skip = 0;
    const int only = select_has("only", name, &any_only), skip = select_has("skip", name, &any_skip);
    if (any_only && !only) return 0;
    return !skip;
}
static int section_begin(const char *name)
{
    for (int k = 0; k < hung_count; k++)
        if (!strcmp(hung[k], name)) {
            out("%s: skipped, it stopped an earlier run", name);
            data("\r\n#### %s skipped\r\n", name);
            return 0;
        }
    // The texture sections share their setup, so one that stopped a run skips them all.
    if (!strncmp(name, "tx_", 3))
        for (int k = 0; k < hung_count; k++)
            if (!strncmp(hung[k], "tx_", 3)) {
                static int said;
                if (!said++) out("texture sections: skipped, %s stopped an earlier run", hung[k]);
                data("\r\n#### %s skipped\r\n", name);
                return 0;
            }
    if (!section_selected(name)) { data("\r\n#### %s skipped\r\n", name); return 0; }
    // A clear screen at each section, so a GPU error report from nxdk's pbkit fits whole (the debug screen clears
    // itself when text reaches its bottom).
    debugClearScreen();
    live("%s", name);
    state_add("start", name);
    section_errors_logged = 0;
    data("\r\n#### %s\r\n", name);
    section_open = 1;
    return 1;
}
static void section_end(const char *name)
{
    section_open = 0;
    data("#### end %s\r\n", name);
    save_all();
    state_add("done", name);
}
