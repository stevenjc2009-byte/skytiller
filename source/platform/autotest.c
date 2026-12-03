// autotest.c - see autotest.h
#include "autotest.h"

#ifdef AUTOTEST

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../gfx/draw.h"
#include "input.h"
#include "log.h"
#include "save.h"
#include "shot.h"
#include "timing.h"

#define SCRIPT_PATH SAVE_ROOT "/autotest.txt"
#define LOG_PATH SAVE_ROOT "/autotest.log"
#define MAX_HANDLERS 24
#define MAX_TIMED 8

static char *s_script;          // whole file, lines split in place
static char *s_next;            // next unread line
static bool s_loaded, s_done, s_quit;
static FILE *s_log;
static int s_wait;
static u32 s_persist;
static struct { u32 key; int frames; } s_timed[MAX_TIMED];
static int s_touch_frames, s_touch_total;
static float s_tx0, s_ty0, s_tx1, s_ty1;
static int s_touch_i;
static char s_shot[64];
static AutotestCmdFn s_handlers[MAX_HANDLERS];
static int s_nhandlers;
static bool (*s_hold)(void);

static void logf_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_line(const char *fmt, ...)
{
    if (!s_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(s_log, fmt, ap);
    va_end(ap);
    fputc('\n', s_log);
    fflush(s_log);
}

static void log_cmd(const char *line)
{
    logf_line("f=%lu %s | fps %.1f cpu %.2fms max %.2fms obj %d mode %d",
              (unsigned long)timing_frame(), line, (double)timing_fps(),
              (double)timing_cpu_ms(), (double)timing_cpu_ms_max(), draw_count(),
              timing_mode());
}

static void sink(const char *line)
{
    logf_line("f=%lu   [log] %s", (unsigned long)timing_frame(), line);
}

void autotest_init(void)
{
    save_init_dirs();
    s_log = fopen(LOG_PATH, "w");
    log_set_sink(sink);
    size_t n = 0;
    s_script = save_read_file(SCRIPT_PATH, &n);
    if (!s_script) {
        logf_line("no script at %s - using hardware input", SCRIPT_PATH);
        return;
    }
    s_next = s_script;
    s_loaded = true;
    logf_line("autotest: script %s (%u bytes)", SCRIPT_PATH, (unsigned)n);
}

static char *next_line(void)
{
    while (s_next && *s_next) {
        char *line = s_next;
        char *nl = strpbrk(line, "\r\n");
        if (nl) {
            *nl = '\0';
            s_next = nl + 1;
        } else {
            s_next = line + strlen(line);
        }
        while (isspace((unsigned char)*line)) line++;
        if (*line && *line != '#') return line;
    }
    return NULL;
}

static void add_timed(u32 key, int frames)
{
    for (int i = 0; i < MAX_TIMED; i++)
        if (s_timed[i].frames <= 0) {
            s_timed[i].key = key;
            s_timed[i].frames = frames;
            return;
        }
}

static void do_quit(const char *why)
{
    logf_line("QUIT f=%lu (%s) fps %.1f cpu %.2fms", (unsigned long)timing_frame(), why,
              (double)timing_fps(), (double)timing_cpu_ms());
    s_done = s_quit = true;
}

static u32 parse_key(const char *name)
{
    u32 k = input_key_from_name(name);
    if (!k) logf_line("  ERROR unknown key '%s'", name);
    return k;
}

static void run_line(char *line)
{
    char copy[192];
    snprintf(copy, sizeof copy, "%s", line);
    log_cmd(copy);
    char *verb = strtok(line, " \t");
    char *rest = strtok(NULL, "");
    while (rest && isspace((unsigned char)*rest)) rest++;
    char a[32] = "";
    int n1 = 0, n2 = 0, n3 = 0, n4 = 0, n5 = 0, n6 = 0;
    if (!strcasecmp(verb, "wait")) {
        s_wait = rest ? atoi(rest) : 1;
    } else if (!strcasecmp(verb, "press")) {
        int got = rest ? sscanf(rest, "%31s %d", a, &n1) : 0;
        int f = got >= 2 && n1 > 0 ? n1 : 1;
        add_timed(parse_key(a), f);
        s_wait = f + 1;
    } else if (!strcasecmp(verb, "hold")) {
        if (rest && sscanf(rest, "%31s %d", a, &n1) >= 1) s_persist |= parse_key(a);
        s_wait = n1 > 0 ? n1 : 0;
    } else if (!strcasecmp(verb, "release")) {
        if (rest && sscanf(rest, "%31s", a) == 1)
            s_persist &= !strcasecmp(a, "ALL") ? 0u : ~parse_key(a);
    } else if (!strcasecmp(verb, "touch")) {
        int got = rest ? sscanf(rest, "%d %d %d", &n1, &n2, &n3) : 0;
        int f = got >= 3 && n3 > 0 ? n3 : 1;
        s_tx0 = s_tx1 = (float)n1;
        s_ty0 = s_ty1 = (float)n2;
        s_touch_frames = s_touch_total = f;
        s_touch_i = 0;
        s_wait = f + 1;
    } else if (!strcasecmp(verb, "drag")) {
        if (rest && sscanf(rest, "%d %d %d %d %d", &n1, &n2, &n3, &n4, &n5) == 5) {
            int f = n5 > 0 ? n5 : 1;
            s_tx0 = (float)n1; s_ty0 = (float)n2; s_tx1 = (float)n3; s_ty1 = (float)n4;
            s_touch_frames = s_touch_total = f + 1;
            s_touch_i = 0;
            s_wait = f + 2;
        } else {
            logf_line("  ERROR drag needs X1 Y1 X2 Y2 N");
        }
    } else if (!strcasecmp(verb, "pull")) {   // a drag that then stays down H frames, not waited for
        if (rest && sscanf(rest, "%d %d %d %d %d %d", &n1, &n2, &n3, &n4, &n5, &n6) == 6) {
            s_tx0 = (float)n1; s_ty0 = (float)n2; s_tx1 = (float)n3; s_ty1 = (float)n4;
            s_touch_total = (n5 > 0 ? n5 : 1) + 1;
            s_touch_frames = s_touch_total + (n6 > 0 ? n6 : 0);
            s_touch_i = 0;
            s_wait = s_touch_total;
        } else {
            logf_line("  ERROR pull needs X1 Y1 X2 Y2 N H");
        }
    } else if (!strcasecmp(verb, "shot")) {
        snprintf(s_shot, sizeof s_shot, "%s", rest && *rest ? rest : "shot");
    } else if (!strcasecmp(verb, "cmd")) {
        bool ok = false;
        for (int i = s_nhandlers - 1; i >= 0 && !ok && rest; i--) ok = s_handlers[i](rest);
        logf_line("  cmd %s", ok ? "handled" : "NOT HANDLED");
    } else if (!strcasecmp(verb, "log")) {
        logf_line("  %s", rest ? rest : "");
    } else if (!strcasecmp(verb, "quit")) {
        do_quit("quit command");
    } else {
        logf_line("  ERROR unknown command '%s'", verb);
    }
}

void autotest_frame(void)
{
    if (!s_loaded || s_done) return;
    // Age the timed input left over from the previous frame.
    for (int i = 0; i < MAX_TIMED; i++)
        if (s_timed[i].frames > 0) s_timed[i].frames--;
    if (s_touch_frames > 0) {
        s_touch_frames--;
        s_touch_i++;
    }
    if (s_wait > 0) s_wait--;
    while (s_wait == 0 && !s_shot[0] && !s_done && !(s_hold && s_hold())) {
        char *line = next_line();
        if (!line) {
            do_quit("end of script");
            break;
        }
        run_line(line);
    }
}

bool autotest_get_input(AutotestInput *out)
{
    if (!s_loaded) return false;
    out->keys = s_persist;
    for (int i = 0; i < MAX_TIMED; i++)
        if (s_timed[i].frames > 0) out->keys |= s_timed[i].key;
    out->touching = s_touch_frames > 0;
    if (out->touching) {
        int span = s_touch_total > 1 ? s_touch_total - 1 : 1;
        float t = (float)s_touch_i / (float)span;
        if (t > 1.0f) t = 1.0f;
        out->tx = (int)(s_tx0 + (s_tx1 - s_tx0) * t + 0.5f);
        out->ty = (int)(s_ty0 + (s_ty1 - s_ty0) * t + 0.5f);
    } else {
        out->tx = out->ty = 0;
    }
    return true;
}

void autotest_after_frame(void)
{
    if (!s_shot[0]) return;
    shot_capture(s_shot);
    logf_line("f=%lu   shot %s taken", (unsigned long)timing_frame(), s_shot);
    s_shot[0] = '\0';
}

bool autotest_quit_requested(void) { return s_quit; }

void autotest_set_cmd_handler(AutotestCmdFn fn)
{
    if (fn && s_nhandlers < MAX_HANDLERS) s_handlers[s_nhandlers++] = fn;
}

void autotest_set_hold(bool (*busy)(void)) { s_hold = busy; }

void autotest_shutdown(void)
{
    log_set_sink(NULL);
    if (s_log) fclose(s_log);
    s_log = NULL;
    free(s_script);
    s_script = NULL;
}

#else  // release build: no-ops

void autotest_init(void) {}
void autotest_frame(void) {}
bool autotest_get_input(AutotestInput *out) { (void)out; return false; }
void autotest_after_frame(void) {}
bool autotest_quit_requested(void) { return false; }
void autotest_set_cmd_handler(AutotestCmdFn fn) { (void)fn; }
void autotest_set_hold(bool (*busy)(void)) { (void)busy; }
void autotest_shutdown(void) {}

#endif
