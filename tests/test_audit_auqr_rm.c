// test_audit_auqr_rm.c - remove_all (platform/save_io.c) must not report success while the main file is still there (agent auqr).
// Own file: save_io.c is included below with fopen / remove replaced, which must not touch other tests' calls.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "t.h"
#ifdef _WIN32
#include <io.h>
#define mkdir(p, m) mkdir(p)
#endif

static const char *s_failPath;   // a remove() of exactly this path fails (a read-only file, a card error)

static int rm_remove(const char *p) {
    if (s_failPath && strcmp(p, s_failPath) == 0) { errno = EACCES; return -1; }
    return remove(p);
}
#define remove rm_remove
// save_io.c is also included by test_save_io.c and test_audit_aufs.c: other names here, so the copies do not clash.
#define write_atomic auqr_write_atomic
#define remove_all auqr_remove_all
#define read_with_bak auqr_read_with_bak
#define save_init_dirs auqr_save_init_dirs
#include "../source/platform/save_io.c"
#undef remove

#define RP "build-host/auqr_rm.sav"
static void rm_put(const char *p) {
    FILE *f = fopen(p, "wb");
    if (f) { fputs("x", f); fclose(f); }
}
static int rm_has(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}
static void rm_wipe(void) {
    s_failPath = NULL;
    remove(RP); remove(RP ".bak"); remove(RP ".tmp");
}

TEST(auqr_remove_all_clean_removal_succeeds) {
    char err[128];
    rm_wipe();
    rm_put(RP); rm_put(RP ".bak"); rm_put(RP ".tmp");
    CHECK(auqr_remove_all(RP, err, sizeof err) == true);
    CHECK(!rm_has(RP) && !rm_has(RP ".bak") && !rm_has(RP ".tmp"));
    rm_wipe();
}

TEST(auqr_remove_all_only_bak_left_is_removed) {   // a cut-off save leaves only a .bak: that counts
    char err[128];
    rm_wipe();
    rm_put(RP ".bak");
    CHECK(auqr_remove_all(RP, err, sizeof err) == true && !rm_has(RP ".bak"));
    rm_wipe();
}

TEST(auqr_remove_all_nothing_there_still_reports_nothing) {
    char err[128];
    rm_wipe();
    CHECK(auqr_remove_all(RP, err, sizeof err) == false);
    CHECK(strstr(err, "nothing to remove") != NULL);
}

TEST(auqr_remove_all_main_file_stays_is_a_failure) {
    char err[128];
    rm_wipe();
    rm_put(RP); rm_put(RP ".bak");
    s_failPath = RP;   // the main file will not go, the .bak does
    CHECK(auqr_remove_all(RP, err, sizeof err) == false);
    CHECK(rm_has(RP) && !rm_has(RP ".bak"));
    CHECK(err[0] != 0 && strstr(err, RP) != NULL);
    rm_wipe();
}

TEST(auqr_remove_all_tmp_stays_is_a_failure) {
    char err[128];
    rm_wipe();
    rm_put(RP); rm_put(RP ".tmp");
    s_failPath = RP ".tmp";
    CHECK(auqr_remove_all(RP, err, sizeof err) == false);
    CHECK(!rm_has(RP) && rm_has(RP ".tmp"));
    rm_wipe();
}

TEST(auqr_remove_all_nothing_removed_and_file_stays_is_a_failure) {
    char err[128];
    rm_wipe();
    rm_put(RP);
    s_failPath = RP;
    CHECK(auqr_remove_all(RP, err, sizeof err) == false && rm_has(RP));
    CHECK(err[0] != 0);
    rm_wipe();
}
