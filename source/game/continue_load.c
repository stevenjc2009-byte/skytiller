// continue_load.c - see continue_load.h. The order logic is continue_pick.h (host-tested, tests/test_audit_auui3.c).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "continue_load.h"
#include "continue_pick.h"
#include "worldsave.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../render/fx.h"

_Static_assert(CP_SLOTS == WORLDSAVE_FILES && CP_AUTO == WORLDSAVE_AUTO && CP_QUICK == WORLDSAVE_QUICK,
               "continue_pick.h slot numbers = worldsave.h");

static int s_run[CP_SLOTS], s_nRun;     // slots saved since boot, newest first
static int s_file[CP_SLOTS], s_nFile;   // what recent.idx held (and what this run folded into it)
static int s_fileState;                 // 0 not asked, 1 reading, 2 known (empty if it could not be read)
static int s_active, s_waitIdx;         // a start is running / it waits for recent.idx
static int s_order[CP_SLOTS], s_n, s_pos;
static int s_empty;                     // a start found nothing loadable
static ContDoneFn s_done;

static void idx_path(char *out, size_t n) {
    char p[96];
    char *cut;
    worldsave_path(0, p, sizeof p);   // ".../slot0.sav": the index lives beside it
    cut = strrchr(p, '/');
    if (cut) *cut = 0;
    snprintf(out, n, "%s/recent.idx", p);
}

static void write_idx(void) {
    int merged[CP_SLOTS], n = cp_merge(s_run, s_nRun, s_file, s_nFile, merged);
    char path[112];
    char *txt = malloc(64);
    int len;
    if (!txt) return;
    len = cp_format(merged, n, txt, 64);
    if (len <= 0) { free(txt); return; }
    memcpy(s_file, merged, (size_t)n * sizeof merged[0]);   // the file now holds the run's saves too
    s_nFile = n;
    s_nRun = 0;
    idx_path(path, sizeof path);
    if (save_write_async(path, txt, (size_t)len, NULL, 0) <= 0) log_printf("continue: could not queue recent.idx");
}

static void finish(int ok, int slot) {
    ContDoneFn d = s_done;
    s_active = s_waitIdx = 0;
    s_done = NULL;
    if (!ok) s_empty = 1;
    if (ok) fx_clear();   // no smoke or debris sparks from the previous flight (as the saves screen does)
    if (d) d(ok, slot);
}

static void try_next(void);

static void on_slot(void *data, size_t size, bool found, int slot) {
    int ok = data && found && worldsave_load_buf(slot, data, size) == 0;
    free(data);
    if (!s_active) return;
    if (ok) { log_printf("continue: slot %d loaded", slot); finish(1, slot); return; }
    log_printf("continue: slot %d skipped (%s)", slot, data ? "cannot load" : found ? "unreadable" : "empty");
    try_next();
}

static void try_next(void) {
    while (s_pos < s_n) {
        int slot = s_order[s_pos++];
        if (worldsave_slot_used(slot) == 0) continue;   // nothing there: no read
        if (worldsave_read_async(slot, on_slot, slot)) return;
    }
    log_printf("continue: no loadable save");
    finish(0, -1);
}

static void begin(void) {
    int merged[CP_SLOTS], n = cp_merge(s_run, s_nRun, s_file, s_nFile, merged);
    s_n = cp_order(merged, n, s_order);
    s_pos = 0;
    try_next();
}

static void on_idx(void *data, size_t size, bool found, int user) {
    (void)size; (void)found; (void)user;
    s_nFile = data ? cp_parse((const char *)data, s_file) : 0;   // the buffer is NUL-terminated (save.h)
    free(data);
    s_fileState = 2;
    if (s_nRun > 0) write_idx();   // a save finished while the file was being read: fold it in now
    if (s_active && s_waitIdx) { s_waitIdx = 0; begin(); }
}

void cont_prefetch(void) {
    char path[112];
    if (s_fileState) return;
    s_fileState = 1;
    idx_path(path, sizeof path);
    if (!save_read_async(path, on_idx, 0)) s_fileState = 2;   // no worker: the default order
}

void cont_note_saved(int slot) {
    if (slot < 0 || slot >= CP_SLOTS) return;
    s_nRun = cp_touch(s_run, s_nRun, slot);
    s_empty = 0;
    if (s_fileState == 2) write_idx();
    else cont_prefetch();   // on_idx writes it once the old list is known
}

int cont_start(ContDoneFn done) {
    if (s_active) return 0;
    s_active = 1;
    s_done = done;
    if (s_fileState != 2) {
        s_waitIdx = 1;
        cont_prefetch();
        if (s_fileState != 2) return 1;   // on_idx carries on
    }
    begin();
    return 1;
}

int cont_busy(void) { return s_active; }
int cont_known_empty(void) { return s_empty; }
