// test_audit_autst.c - audit of the test and release tooling: failures must not pass silently.
//   - the runner keeps headroom under T_MAX_TESTS (tests/test_main.c) and says so loudly before the cap bites;
//   - tools/test.sh reports a crashed / timed-out / over-the-cap test binary instead of hiding the exit code;
//   - tools/release.sh takes its note limit from the game's header (source/net/updfeed.h), not a made-up number;
//   - tools/release_qr.py exits non-zero when a check fails, and tools/release.sh does not swallow that.
// These read the files as text (host-testable); the behaviour of the scripts was run by hand in private copies.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"

static int autst_slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return n > 0 && n < cap - 1;
}

static int autst_define(const char *src, const char *name) {
    char key[96];
    const char *p;
    snprintf(key, sizeof key, "#define %s ", name);
    p = strstr(src, key);
    return p ? atoi(p + strlen(key)) : -1;
}

TEST(autst_test_cap_keeps_headroom) {
    static char main_c[8000];
    int cap, n = 0;
    FILE *p;
    char line[64];
    CHECK(autst_slurp("tests/test_main.c", main_c, sizeof main_c));
    cap = autst_define(main_c, "T_MAX_TESTS");
    if (cap < 0) {   // may be wrapped as #ifndef T_MAX_TESTS / #define T_MAX_TESTS N
        const char *q = strstr(main_c, "T_MAX_TESTS ");
        cap = q ? atoi(q + strlen("T_MAX_TESTS ")) : -1;
    }
    CHECK_MSG(cap > 0, "no T_MAX_TESTS in tests/test_main.c");
    p = popen("grep -h \"^TEST(\" tests/*.c", "r");
    CHECK(p != NULL);
    if (p) {
        while (fgets(line, sizeof line, p)) n++;
        pclose(p);
    }
    CHECK_MSG(n > 100, "counted only %d TEST( lines - grep failed?", n);
    CHECK_MSG(cap > 0 && n * 10 <= cap * 9, "%d TEST( lines vs T_MAX_TESTS %d: over 90%% - raise it in tests/test_main.c", n, cap);
}

TEST(autst_runner_warns_and_fails_loudly_at_the_cap) {
    static char main_c[8000];
    CHECK(autst_slurp("tests/test_main.c", main_c, sizeof main_c));
    // overflow is counted (not exit(2) at the first excess) and reported once with the number to set
    CHECK_MSG(strstr(main_c, "s_total") != NULL, "runner does not count registrations past the cap");
    CHECK_MSG(strstr(main_c, "raise T_MAX_TESTS") != NULL, "runner overflow message does not say what to change");
    CHECK_MSG(strstr(main_c, "headroom") != NULL,"runner has no 90 percent headroom warning");
    CHECK_MSG(strstr(main_c, "#ifndef T_MAX_TESTS") != NULL, "T_MAX_TESTS cannot be overridden for a private check build");
}

TEST(autst_test_sh_reports_how_the_binary_died) {
    static char sh[4000];
    CHECK(autst_slurp("tools/test.sh", sh, sizeof sh));
    CHECK_MSG(strstr(sh, "TEST_TIMEOUT") != NULL, "tools/test.sh has no timeout for a hung test binary");
    CHECK_MSG(strstr(sh, "STOP:") != NULL, "tools/test.sh prints no STOP line for a crashed / timed-out binary");
    CHECK_MSG(strstr(sh, "exit $rc") != NULL, "tools/test.sh does not pass the binary's exit code on");
}

TEST(autst_release_note_limit_comes_from_the_game_header) {
    static char sh[8000], hdr[2000];
    CHECK(autst_slurp("tools/release.sh", sh, sizeof sh));
    CHECK(autst_slurp("source/net/updfeed.h", hdr, sizeof hdr));
    CHECK(autst_define(hdr, "UPD_NOTE_LEN") > 1);
    CHECK_MSG(strstr(sh, "UPD_NOTE_LEN") != NULL, "tools/release.sh does not read UPD_NOTE_LEN from source/net/updfeed.h");
    CHECK_MSG(strstr(sh, "-le 100") == NULL && strstr(sh, "100 letters") == NULL,
              "tools/release.sh still lets notes be 100 letters; the game cuts at UPD_NOTE_LEN - 1");
}

TEST(autst_release_flags_letters_the_game_drops) {
    static char sh[8000];
    CHECK(autst_slurp("tools/release.sh", sh, sizeof sh));
    // the game's reader keeps ' '..'Z' after upper-casing a-z and silently drops everything else
    CHECK_MSG(strstr(sh, "tr -cd") != NULL, "tools/release.sh does not check for letters the game drops from a note");
}

TEST(autst_release_qr_failures_stop_the_release) {
    static char py[8000], sh[8000];
    CHECK(autst_slurp("tools/release_qr.py", py, sizeof py));
    CHECK(autst_slurp("tools/release.sh", sh, sizeof sh));
    CHECK_MSG(strstr(py, "sys.exit(") != NULL, "tools/release_qr.py never exits non-zero: a failed check only prints");
    CHECK_MSG(strstr(py, "decode check skipped") == NULL, "tools/release_qr.py skips the decode check silently");
    CHECK_MSG(strstr(sh, "WARNING: the QR was not made") == NULL, "tools/release.sh still turns a QR failure into a warning");
}
