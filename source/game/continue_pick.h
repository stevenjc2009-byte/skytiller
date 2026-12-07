// continue_pick.h - which save CONTINUE tries first, header-only (tests/test_audit_auui3.c).
// The 3DS file system gives no reliable modified time (libctru's sdmc devoptab sets none), the save header holds
// no wall-clock time and world time restarts with every new flight, so "newest" is kept by the game itself: a
// most-recently-saved list of slot numbers in SD file recent.idx, updated by every save (continue_load.c).
// File text: "SKYR1 9 2 0\n" = slot 9 (AUTO) saved last, then slot 2, then slot 0.
// Slot numbers are the worldsave ones: 0..8 manual, 9 AUTO, 10 QUICK.
#ifndef SKY_CONTINUE_PICK_H
#define SKY_CONTINUE_PICK_H

#include <stdio.h>
#include <string.h>

#define CP_SLOTS 11   // = WORLDSAVE_FILES (worldsave.h)
#define CP_AUTO 9
#define CP_QUICK 10

// mru[0..n) -> out: the slots to try, newest first. First the listed ones (bad numbers and repeats skipped), then every
// slot that is not listed (an old save made before the list existed) in the order AUTO, QUICK, 0..8. Always CP_SLOTS long.
static inline int cp_order(const int *mru, int n, int *out) {
    int seen[CP_SLOTS] = { 0 }, k = 0, i;
    for (i = 0; i < n; i++)
        if (mru[i] >= 0 && mru[i] < CP_SLOTS && !seen[mru[i]]) { seen[mru[i]] = 1; out[k++] = mru[i]; }
    if (!seen[CP_AUTO]) out[k++] = CP_AUTO;
    if (!seen[CP_QUICK]) out[k++] = CP_QUICK;
    for (i = 0; i < CP_AUTO; i++)
        if (!seen[i]) out[k++] = i;
    return k;
}

// slot saved just now: it goes to the front of mru (n entries, room for CP_SLOTS). Returns the new count.
static inline int cp_touch(int *mru, int n, int slot) {
    int i, k = 0, tmp[CP_SLOTS];
    if (slot < 0 || slot >= CP_SLOTS) return n;
    tmp[k++] = slot;
    for (i = 0; i < n && k < CP_SLOTS; i++)
        if (mru[i] != slot && mru[i] >= 0 && mru[i] < CP_SLOTS) tmp[k++] = mru[i];
    memcpy(mru, tmp, (size_t)k * sizeof tmp[0]);
    return k;
}

// File text -> mru. Anything that is not "SKYR1" + numbers gives 0 entries (an unreadable list is no list).
static inline int cp_parse(const char *txt, int *mru) {
    int n = 0;
    if (!txt || strncmp(txt, "SKYR1", 5) != 0) return 0;
    txt += 5;
    while (*txt && n < CP_SLOTS) {
        int v = 0, digits = 0, dup = 0, i;
        while (*txt == ' ' || *txt == '\n' || *txt == '\r' || *txt == '\t') txt++;
        while (*txt >= '0' && *txt <= '9' && digits < 3) { v = v * 10 + (*txt - '0'); txt++; digits++; }
        if (!digits) break;
        for (i = 0; i < n; i++) if (mru[i] == v) dup = 1;
        if (v < CP_SLOTS && !dup) mru[n++] = v;
    }
    return n;
}

// mru -> file text; returns its length (0 if cap is too small).
static inline int cp_format(const int *mru, int n, char *out, int cap) {
    int len = 0, i;
    if (cap < 8) return 0;
    len = snprintf(out, (size_t)cap, "SKYR1");
    for (i = 0; i < n && len + 4 < cap; i++) len += snprintf(out + len, (size_t)(cap - len), " %d", mru[i]);
    if (len + 2 > cap) return 0;
    out[len++] = '\n';
    out[len] = 0;
    return len;
}

// The list read from the card (file, newest first) joined with what this run has saved since it was asked for
// (run, newest first): the run's saves are newer, so they lead. Returns the count.
static inline int cp_merge(const int *run, int nRun, const int *file, int nFile, int *out) {
    int n = 0, i, j;
    for (i = 0; i < nRun && n < CP_SLOTS; i++) {
        int dup = 0;
        if (run[i] < 0 || run[i] >= CP_SLOTS) continue;
        for (j = 0; j < n; j++) if (out[j] == run[i]) dup = 1;
        if (!dup) out[n++] = run[i];
    }
    for (i = 0; i < nFile && n < CP_SLOTS; i++) {
        int dup = 0;
        if (file[i] < 0 || file[i] >= CP_SLOTS) continue;
        for (j = 0; j < n; j++) if (out[j] == file[i]) dup = 1;
        if (!dup) out[n++] = file[i];
    }
    return n;
}

#endif
