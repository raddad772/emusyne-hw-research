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
// Between them, "step WHAT" lines mark a section's progress, and "progress N/TOTAL NAME M:SS" at each section's start
// says how far the run got (N of the TOTAL sections this run does, M:SS since the probe started).
// A section can instead be run again past the step that stopped it: if a run's last line is "step WHAT", it is
// kept as "stopped SECTION WHAT" (carried into every later run until "complete"), and a section that calls
// section_resume(name, prefix) before its start runs again when its own latest stop was a step starting with prefix;
// it asks step_stopped(name, what) before each such step and leaves out those that stopped a run.
//
// Selecting sections:
// - build time: PROBE_ONLY=",a,b," runs only those named; PROBE_SKIP=",a,b," skips those named (commas around
//   every name, e.g. make EXTRA='-DPROBE_SKIP="\",sy_pad,sy_hdd,\""');
// - run time: a probe-select.txt beside the XBE with lines "only NAME" and/or "skip NAME" (or a prefix ending in
//   '*': "skip snd_*").
// sy_modes is not in a run unless it is asked for by name: it sets the console's other video modes, which locked a
// console in an earlier build (REMOVED.md). It runs when PROBE_ONLY or PROBE_ALSO=",sy_modes," names it at build
// time, or a probe-select.txt line "only sy_modes" or "also sy_modes" does at run time (the whole name: a prefix
// with '*' does not ask for it). "also" adds it to a run and leaves the other sections as they were; "skip" still
// leaves it out.
// A section left out writes "#### NAME skipped".
#include <nxdk/mount.h>

#define DATA_MAX (3 * 1024 * 1024)
static char *data_text; // physically contiguous, so a guest RAM dump holds it whole
static unsigned data_used, data_lost;
static char save_base[4];
#define STATE_MAX 65536
static char state_text[STATE_MAX];
static char hung[64][24];
static int hung_count;
static struct { char section[24], what[40]; } stopped[64]; // "stopped SECTION WHAT", oldest first
static int stopped_count;
static DWORD probe_started; // GetTickCount() at start-up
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
// Lines that stand in for others until those are ready (a section's progress, saved as it goes): data_mark() before
// them, data_rewind(mark) drops them again.
static inline unsigned data_mark(void) { return data_used; }
static inline void data_rewind(unsigned mark)
{
    if (!data_text || mark > data_used) return;
    data_used = mark;
    data_text[data_used] = 0;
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
    probe_started = GetTickCount();
    if (!save_base[0]) return;
    read_text("probe-select.txt", select_text, sizeof select_text);
    static char text[STATE_MAX];
    if (!read_text("probe-state.txt", text, sizeof text) || strstr(text, "complete")) return;
    // "start NAME" without "done NAME": that section stopped the machine. The last one started is where it stopped.
    const char *stopped_in = "";
    for (char *at = strstr(text, "start "); at; at = strstr(at + 6, "start ")) {
        if (at != text && at[-1] != '\n') continue;
        char name[24] = "", done[32];
        for (int k = 0; k < 23 && at[6 + k] > ' '; k++) { name[k] = at[6 + k]; name[k + 1] = 0; }
        snprintf(done, sizeof done, "done %s\r", name);
        if (strstr(text, done)) continue;
        int k = 0;
        while (k < hung_count && strcmp(hung[k], name)) k++;
        if (k == hung_count && hung_count < 64) snprintf(hung[hung_count++], sizeof hung[0], "%s", name);
        if (k < hung_count) stopped_in = hung[k];
    }
    // The steps that stopped earlier runs, then this one's: the last line, if it is a step.
    for (char *at = text; *at;) {
        char *end = at;
        while (*end && *end != '\r' && *end != '\n') end++;
        const int length = (int)(end - at);
        if (length > 8 && !strncmp(at, "stopped ", 8) && stopped_count < 64) {
            const char *name = at + 8, *what = name;
            while (what < end && *what != ' ') what++;
            if (what < end) {
                snprintf(stopped[stopped_count].section, sizeof stopped[0].section, "%.*s", (int)(what - name), name);
                snprintf(stopped[stopped_count++].what, sizeof stopped[0].what, "%.*s", (int)(end - what - 1), what + 1);
            }
        }
        while (*end == '\r' || *end == '\n') end++;
        if (!*end && length > 5 && !strncmp(at, "step ", 5) && stopped_in[0] && stopped_count < 64) {
            snprintf(stopped[stopped_count].section, sizeof stopped[0].section, "%s", stopped_in);
            snprintf(stopped[stopped_count++].what, sizeof stopped[0].what, "%.*s", length - 5, at + 5);
        }
        at = end;
    }
    for (int k = 0; k < hung_count; k++) {
        const unsigned used = (unsigned)strlen(state_text);
        snprintf(state_text + used, sizeof state_text - used, "start %s\r\n", hung[k]);
    }
    for (int k = 0; k < stopped_count; k++) {
        const unsigned used = (unsigned)strlen(state_text);
        snprintf(state_text + used, sizeof state_text - used, "stopped %s %s\r\n", stopped[k].section, stopped[k].what);
    }
}
// 1 if an earlier run stopped at section's step "what" (a "stopped" line).
static inline int step_stopped(const char *section, const char *what)
{
    for (int k = 0; k < stopped_count; k++)
        if (!strcmp(stopped[k].section, section) && !strcmp(stopped[k].what, what)) return 1;
    return 0;
}
// Called before a section's start: a section that stopped an earlier run is run again (not skipped) if its latest
// stop was at one of its own steps, those starting with prefix, which it leaves out itself (step_stopped).
static void section_resume(const char *name, const char *prefix)
{
    int latest = -1;
    for (int k = 0; k < stopped_count; k++)
        if (!strcmp(stopped[k].section, name)) latest = k;
    if (latest < 0 || strncmp(stopped[latest].what, prefix, strlen(prefix))) return;
    for (int k = 0; k < hung_count; k++)
        if (!strcmp(hung[k], name)) {
            memmove(hung[k], hung[k + 1], sizeof hung[0] * (size_t)(hung_count - k - 1));
            hung_count--;
            break;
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
// probe-select.txt: 1 if a line "WHAT NAME" (or, with prefixes, "WHAT PREFIX*") names the section; *any is set if any
// WHAT line exists.
static int select_has(const char *what, const char *name, int *any, int prefixes)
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
            if (len && n[len - 1] == '*') { if (prefixes && !strncmp(name, n, len - 1)) found = 1; }
            else if (len == strlen(name) && !strncmp(name, n, len)) found = 1;
        }
        at = *end ? end + 1 : end;
    }
    return found;
}
// A section that runs only when it is asked for by name.
static int section_by_name_only(const char *name) { return !strcmp(name, "sy_modes"); }
static int section_selected(const char *name)
{
    char key[28];
    snprintf(key, sizeof key, ",%s,", name);
    int asked = 0; // by name, at build time
#ifdef PROBE_ONLY
    if (!strstr(PROBE_ONLY, key)) return 0;
    asked = 1;
#endif
#ifdef PROBE_SKIP
    if (strstr(PROBE_SKIP, key)) return 0;
#endif
#ifdef PROBE_ALSO
    if (strstr(PROBE_ALSO, key)) asked = 1;
#endif
    (void)key;
    int any_only = 0, any_skip = 0, any = 0;
    const int only = select_has("only", name, &any_only, 1), skip = select_has("skip", name, &any_skip, 1);
    if ((any_only && !only) || skip) return 0;
    if (!section_by_name_only(name)) return 1;
    return asked || select_has("only", name, &any, 0) || select_has("also", name, &any, 0);
}
// The section that stopped an earlier run and skips this one, or 0. The texture sections share their setup, so one
// that stopped a run skips them all.
static const char *section_hung(const char *name)
{
    for (int k = 0; k < hung_count; k++)
        if (!strcmp(hung[k], name)) return hung[k];
    if (!strncmp(name, "tx_", 3))
        for (int k = 0; k < hung_count; k++)
            if (!strncmp(hung[k], "tx_", 3)) return hung[k];
    return 0;
}
// Progress: N of the sections this run does. The suite's section names are in sections.inc, which the Makefile
// makes from the sources (tools/sections.sh); the total is those selected and not skipped for an earlier stop. A
// section the list does not name, or one counted out that runs after all (section_resume), adds itself.
static const char *const section_names[] = {
#include "../sections.inc"
    "", // the end (and an array of one, when a build leaves out every area)
};
#define SECTION_NAMES (sizeof section_names / sizeof section_names[0] - 1)
static unsigned char section_counted[SECTION_NAMES];
static int sections_total = -1, sections_started;
static void sections_count(void)
{
    sections_total = 0;
    for (unsigned k = 0; k < SECTION_NAMES; k++) {
        section_counted[k] = section_selected(section_names[k]) && !section_hung(section_names[k]);
        sections_total += section_counted[k];
    }
}
static void section_progress(const char *name)
{
    if (sections_total < 0) sections_count();
    unsigned k = 0;
    while (k < SECTION_NAMES && strcmp(section_names[k], name)) k++;
    if (k == SECTION_NAMES || !section_counted[k]) sections_total++;
    if (k < SECTION_NAMES) section_counted[k] = 1;
    sections_started++;
    const unsigned seconds = (unsigned)((GetTickCount() - probe_started) / 1000);
    char line[64];
    snprintf(line, sizeof line, "%d/%d %s %u:%02u", sections_started, sections_total, name, seconds / 60, seconds % 60);
    live("[%d/%d] %s  %u:%02u", sections_started, sections_total, name, seconds / 60, seconds % 60);
    state_add("progress", line);
}
static int section_begin(const char *name)
{
    const char *hung_by = section_hung(name);
    if (hung_by && !strcmp(hung_by, name)) {
        out("%s: skipped, it stopped an earlier run", name);
        data("\r\n#### %s skipped\r\n", name);
        return 0;
    }
    if (hung_by) {
        static int said;
        if (!said++) out("texture sections: skipped, %s stopped an earlier run", hung_by);
        data("\r\n#### %s skipped\r\n", name);
        return 0;
    }
    if (!section_selected(name)) { data("\r\n#### %s skipped\r\n", name); return 0; }
    // A clear screen at each section, so a GPU error report from nxdk's pbkit fits whole (the debug screen clears
    // itself when text reaches its bottom).
    debugClearScreen();
    section_progress(name);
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
