// test_audit_aufs.c - storage error-path audit (agent aufs, 2026-12-07): write_atomic (platform/save_io.c),
// the one writer every save file goes through (flight slots, designs, settings, net.cfg, photos, flight log).
// A fake file system fails the Nth call (fopen / fwrite / fclose / remove / rename) in two ways:
//   transient  only call N fails (a full card for one write)
//   power      call N and every later call fail, and the state stays frozen as it was (power cut / card pulled)
// After every N and from every state the writer can find on the card, the loader (read_with_bak) must
// return the OLD data or the NEW data - never nothing when something good was there, never a mix - and
// a reported success must be the NEW data, a reported failure in transient mode must leave the OLD data.
// Like the 3DS file system, rename() here refuses to replace an existing file.
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "t.h"
#ifdef _WIN32
#include <io.h>
#define mkdir(p, m) mkdir(p)
#else
#include <unistd.h>
#endif

static int s_op, s_failAt, s_dead, s_power;

// true = this call must fail
static int tick(void) {
    if (s_dead) return 1;
    s_op++;
    if (s_failAt && s_op == s_failAt) {
        if (s_power) s_dead = 1;
        return 1;
    }
    return 0;
}

static FILE *sh_fopen(const char *p, const char *m) { return tick() ? NULL : fopen(p, m); }
static size_t sh_fwrite(const void *d, size_t sz, size_t n, FILE *f) {
    if (!tick()) return fwrite(d, sz, n, f);
    size_t half = n / 2;   // a cut-off write: half of it reached the card
    if (half) fwrite(d, sz, half, f);
    return half;
}
static int sh_fclose(FILE *f) {
    int fail = tick();
    if (fail) {   // the flush on close ran out of room: only half of the file is on the card
        fflush(f);
        long n = ftell(f);
#ifdef _WIN32
        _chsize(_fileno(f), n / 2);
#else
        if (ftruncate(fileno(f), n / 2) != 0) n = 0;
#endif
    }
    int rc = fclose(f);
    return fail ? EOF : rc;
}
static int sh_remove(const char *p) { return tick() ? -1 : remove(p); }
static int sh_rename(const char *a, const char *b) {
    if (tick()) return -1;
    FILE *e = fopen(b, "rb");
    if (e) {
        fclose(e);
        errno = EEXIST;
        return -1;
    }
    return rename(a, b);
}

#define fopen sh_fopen
#define fwrite sh_fwrite
#define fclose sh_fclose
#define remove sh_remove
#define rename sh_rename
// save_io.c is also included by test_save_io.c: other names here, so the two copies do not clash.
#define write_atomic aufs_write_atomic
#define remove_all aufs_remove_all
#define read_with_bak aufs_read_with_bak
#define save_init_dirs aufs_save_init_dirs
#ifndef AUFS_SRC
#define AUFS_SRC "../source/platform/save_io.c"   // sabotage runs point this at a private copy
#endif
#include AUFS_SRC
#undef fopen
#undef fwrite
#undef fclose
#undef remove
#undef rename

#define P "build/aufs_t.sav"
#define PB P ".bak"
#define PT P ".tmp"
static const char OLD[] = "OLD-GOOD-SAVE-0123456789";
static const char NEW[] = "NEW-SAVE-ABCDEFGHIJKLMNOPQRSTUVWXYZ-longer";
static const char STALE[] = "STALE";

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}
static int has(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}
static void wipe(void) {
    remove(P);
    remove(PB);
    remove(PT);
}

// What is on the card: 0 = nothing readable, 1 = OLD, 2 = NEW, 3 = anything else.
static int loaded(void) {
    size_t n = 0;
    bool found = false;
    s_failAt = 0;
    s_dead = 0;
    char *d = read_with_bak(P, &n, &found);
    int r = !d ? 0 : n == strlen(OLD) && !memcmp(d, OLD, n) ? 1 : n == strlen(NEW) && !memcmp(d, NEW, n) ? 2 : 3;
    free(d);
    return r;
}

enum { ST_PATH, ST_BAK_ONLY, ST_NONE, ST_PATH_AND_STALE_BAK, ST_PATH_AND_JUNK_TMP, ST_EMPTY_PATH_GOOD_BAK, ST_COUNT };
static const char *const k_state[ST_COUNT] = { "path only", "only .bak (cut-off save before)", "nothing yet",
                                               "path + stale .bak", "path + junk .tmp", "empty path + good .bak" };

static void set_state(int st) {
    wipe();
    switch (st) {
    case ST_PATH: put(P, OLD); break;
    case ST_BAK_ONLY: put(PB, OLD); break;
    case ST_NONE: break;
    case ST_PATH_AND_STALE_BAK: put(P, OLD); put(PB, STALE); break;
    case ST_PATH_AND_JUNK_TMP: put(P, OLD); put(PT, "junk"); break;
    case ST_EMPTY_PATH_GOOD_BAK: put(P, ""); put(PB, OLD); break;
    }
}

// One run: state st, failure at call `at` (0 = none), power or transient. Returns a problem text or NULL.
static const char *run_one(int st, int at, int power, bool *wrote) {
    char err[96];
    set_state(st);
    s_op = 0;
    s_failAt = at;
    s_power = power;
    s_dead = 0;
    bool ok = write_atomic(P, NEW, strlen(NEW), err, sizeof err);
    *wrote = ok;
    int now = loaded();
    bool hadOld = st != ST_NONE;
    if (ok && now != 2) return "reported success but the NEW data is not what loads";
    if (now == 3) return "loads something that is neither OLD nor NEW";
    if (hadOld && now == 0) return "the previous good save is gone and nothing loads";
    if (!ok && !power && hadOld && now != 1) return "failed write (card works again) did not leave the OLD save";
    if (!ok && !power && !hadOld && now != 0) return "failed first write left data behind";
    if (at == 0 && (!ok || has(PB) || has(PT))) return "clean write left a .bak / .tmp or failed";
    return NULL;
}

TEST(aufs_write_atomic_survives_failure_at_every_call) {
    int bad = 0;
    for (int st = 0; st < ST_COUNT; st++)
        for (int power = 0; power < 2; power++)
            for (int at = 0; at <= 16; at++) {
                bool wrote = false;
                const char *why = run_one(st, at, power, &wrote);
                if (why) {
                    bad++;
                    if (bad <= 8)
                        t_check_msg(0, __FILE__, __LINE__, "state '%s' %s fail at call %d (wrote=%d): %s", k_state[st],
                                    power ? "power-cut" : "transient", at, (int)wrote, why);
                }
            }
    CHECK(bad == 0);
    wipe();
}

TEST(aufs_clean_write_replaces_and_leaves_no_litter) {
    for (int st = 0; st < ST_COUNT; st++) {
        bool wrote = false;
        const char *why = run_one(st, 0, 0, &wrote);
        CHECK_MSG(why == NULL && wrote, "state '%s': %s", k_state[st], why ? why : "write failed");
    }
    wipe();
}

TEST(aufs_write_atomic_refuses_a_path_too_long_without_touching_anything) {
    char longp[300], err[96];
    memset(longp, 'a', sizeof longp - 1);
    longp[sizeof longp - 1] = 0;
    memcpy(longp, "build/", 6);
    s_failAt = 0;
    s_dead = 0;
    CHECK(!write_atomic(longp, NEW, strlen(NEW), err, sizeof err));
    CHECK(strstr(err, "too long") != NULL);
    CHECK(!has(longp));
}

TEST(aufs_failed_open_reports_and_removes_nothing) {
    char err[96];
    set_state(ST_PATH);
    s_op = 0;
    s_failAt = 1;   // the fopen of the .tmp
    s_power = 0;
    s_dead = 0;
    CHECK(!write_atomic(P, NEW, strlen(NEW), err, sizeof err));
    CHECK(err[0] != 0);
    CHECK(loaded() == 1);
    wipe();
}
