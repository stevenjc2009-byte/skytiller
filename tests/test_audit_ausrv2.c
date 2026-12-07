// test_audit_ausrv2.c - server follow-up audit (tag -ausrv2). Host tests that build and run the real server
// binary (server/main.c, same sources as server/Makefile) and the real server/status.sh with fake systemctl /
// date commands, plus static guards on the 3DS-only files that cannot be compiled here (qrcam.c, updater.c,
// net_uds.c: those were ARM-compiled by hand, see the vault log). Needs gcc and sh on PATH (tools/test.sh
// needs gcc already; sh runs tools/test.sh itself). Reads files relative to the project root.
// The join code never goes on a command line here: it travels in the environment, like on a real server.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)n + 1);
    if (b) b[fread(b, 1, (size_t)n, f)] = 0;
    fclose(f);
    return b;
}

static int write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fputs(text, f);
    fclose(f);
    return 1;
}

// Runs a /bin/sh script text (written to a file: no quoting trouble through system()). Returns its exit status
// as written to build/ausrv2_rc.txt by the script's last line, or -1.
static int run_script(const char *body) {
    char *rc;
    int v = -1;
    remove("build/ausrv2_rc.txt");
    if (!write_file("build/ausrv2_script.sh", body)) return -1;
    if (system("sh build/ausrv2_script.sh") == -1) return -1;
    rc = slurp("build/ausrv2_rc.txt");
    if (rc) { v = atoi(rc); free(rc); }
    return v;
}

// ---- the server binary: built once from the same files as server/Makefile ----
static int s_built = -1;
static int build_server(void) {
    if (s_built >= 0) return s_built;
#ifdef _WIN32
    const char *libs = " -lws2_32";
#else
    const char *libs = "";
#endif
    char body[1200];
    snprintf(body, sizeof body,
             "gcc -std=gnu99 -O1 -w -I source -I server -o build/ausrv2_srv.exe server/main.c server/store.c server/selftest.c "
             "source/net/net_buf.c source/net/net_link*.c source/net/net_relay*.c%s >build/ausrv2_srv_build.log 2>&1\n"
             "echo $? >build/ausrv2_rc.txt\n", libs);
    s_built = run_script(body) == 0;
    return s_built;
}

// Starts the server with SKYTILLER_CODE = code and a bind address that cannot be bound (192.0.2.1 is
// TEST-NET-1: never a local address, so bind fails fast; nothing ever listens, so no firewall prompt).
// Fills out with what it printed, returns its exit status.
static char s_env[128];
static int run_server(const char *code, const char *bind, char **out) {
    char body[600];
    int rc;
    snprintf(s_env, sizeof s_env, "SKYTILLER_CODE=%s", code);
    putenv(s_env);
    snprintf(body, sizeof body,
             "build/ausrv2_srv.exe --port 45871 --bind %s --data build >build/ausrv2_out.txt 2>&1\n"
             "echo $? >build/ausrv2_rc.txt\n", bind);
    rc = run_script(body);
    putenv("SKYTILLER_CODE=");
    *out = slurp("build/ausrv2_out.txt");
    return rc;
}

#define BAD_BIND "192.0.2.1"

TEST(ausrv2_server_builds_here) {
    CHECK(build_server());
}

// 2: "cannot listen" must say why (errno text) and name the family and port; it must not repeat the bind address.
TEST(ausrv2_cannot_listen_prints_reason_without_address) {
    char *out = NULL;
    int rc;
    if (!build_server()) { CHECK(0); return; }
    rc = run_server("GOODCODE234", BAD_BIND, &out);
    CHECK_MSG(rc == 1, "exit status %d", rc);
    CHECK(out != NULL);
    if (out) {
        char *at = strstr(out, "cannot listen");
        CHECK(at != NULL);
        if (at) {
            char *eol = strchr(at, '\n');
            CHECK_MSG(strstr(at, "45871") != NULL, "port missing: %.120s", at);
            CHECK_MSG(strstr(at, "IPv4") != NULL && strstr(at, "udp") != NULL, "family missing: %.120s", at);
            CHECK_MSG(strstr(at, "bind() failed: ") != NULL, "no reason: %.120s", at);
            if (eol) *eol = 0;
            CHECK_MSG(strlen(at) > 50, "line too short to hold a reason: %s", at);
        }
        CHECK(strstr(out, BAD_BIND) == NULL);              // the configured address stays out of the log
        CHECK(strstr(out, "GOODCODE234") == NULL);
        free(out);
    }
}

// 3: codes the client keyboard can never produce are refused with a clear message that never shows the code.
static void expect_code_refused(const char *code, const char *secretPiece) {
    char *out = NULL;
    int rc = run_server(code, BAD_BIND, &out);
    CHECK_MSG(rc == 2, "code '%s...' -> exit %d (want 2)", secretPiece, rc);
    CHECK(out != NULL);
    if (out) {
        CHECK(strstr(out, "join code") != NULL);
        CHECK(strstr(out, "letters and digits") != NULL);
        CHECK(strstr(out, "cannot listen") == NULL);
        CHECK(strstr(out, secretPiece) == NULL);
        free(out);
    }
}

TEST(ausrv2_non_ascii_join_code_refused_at_start) {
    if (!build_server()) { CHECK(0); return; }
    expect_code_refused("SECR\xC3\xA9T1234", "SECR");        // e-acute (UTF-8) in the middle, 11 bytes
    expect_code_refused("ABCD-EFGH12", "EFGH12");           // '-' is stripped by the game's keyboard too
    expect_code_refused("SECRET SP99", "SECRET");
}

TEST(ausrv2_plain_alnum_join_code_still_accepted) {
    char *out = NULL;
    int rc;
    if (!build_server()) { CHECK(0); return; }
    rc = run_server("Ab12Cd34Ef5", BAD_BIND, &out);          // 11 characters: the longest allowed
    CHECK_MSG(rc == 1, "exit %d", rc);                         // got past the code check, failed only at bind
    CHECK(out != NULL && strstr(out, "cannot listen") != NULL);
    CHECK(out != NULL && strstr(out, "Ab12Cd34Ef5") == NULL);
    free(out);
}

// 4: status.sh with a `date` that cannot read the timestamp, and one that can.
static const char *FAKE_SYSTEMCTL =
    "#!/bin/sh\n"
    "case \"$*\" in\n"
    "  \"is-active skytiller.service\") echo active ;;\n"
    "  *ActiveEnterTimestamp*) printf '%s\\n' \"$FAKE_SINCE\" ;;\n"
    "  *MemoryCurrent*) echo 1048576 ;;\n"
    "esac\n";
static const char *FAKE_JOURNALCTL = "#!/bin/sh\nexit 0\n";
static const char *FAKE_DATE_FAILS =
    "#!/bin/sh\n"
    "[ \"$1\" = \"-d\" ] && exit 1\n"
    "PATH=$REAL_PATH\nexec date \"$@\"\n";

static char *status_run(int breakDate, const char *since) {
    char body[900];
    run_script("mkdir -p build/ausrv2_fake\necho 0 >build/ausrv2_rc.txt\n");
    write_file("build/ausrv2_fake/systemctl", FAKE_SYSTEMCTL);
    write_file("build/ausrv2_fake/journalctl", FAKE_JOURNALCTL);
    remove("build/ausrv2_fake/date");
    if (breakDate) write_file("build/ausrv2_fake/date", FAKE_DATE_FAILS);
    snprintf(body, sizeof body,
             "REAL_PATH=$PATH; export REAL_PATH\nPATH=build/ausrv2_fake:$PATH\nFAKE_SINCE='%s'; export FAKE_SINCE\n"
             "sh server/status.sh >build/ausrv2_out.txt 2>&1\necho $? >build/ausrv2_rc.txt\n", since);
    run_script(body);
    return slurp("build/ausrv2_out.txt");
}

TEST(ausrv2_status_uptime_unknown_when_date_fails) {
    char *out = status_run(1, "Mon 2026-12-07 10:00:00 UTC");
    char *u;
    CHECK(out != NULL);
    if (!out) return;
    u = strstr(out, "uptime");
    CHECK(strstr(out, "service : active") != NULL);        // the fake commands are in effect
    CHECK(u != NULL);
    if (u) {
        char *eol = strchr(u, '\n');
        if (eol) *eol = 0;
        CHECK_MSG(strstr(u, "unknown") != NULL, "uptime line: %s", u);
    }
    free(out);
}

TEST(ausrv2_status_uptime_unknown_when_timestamp_empty) {
    char *out = status_run(0, "");                           // `date -d ""` would mean midnight today: wrong
    char *u = out ? strstr(out, "uptime") : NULL;
    CHECK(u != NULL);
    if (u) {
        char *eol = strchr(u, '\n');
        if (eol) *eol = 0;
        CHECK_MSG(strstr(u, "unknown") != NULL, "uptime line: %s", u);
    }
    free(out);
}

TEST(ausrv2_status_uptime_still_computed_when_date_works) {
    char *out = status_run(0, "2026-12-07 10:00:00");
    char *u = out ? strstr(out, "uptime") : NULL;
    CHECK(u != NULL);
    if (u) {
        char *eol = strchr(u, '\n');
        if (eol) *eol = 0;
        CHECK_MSG(strstr(u, "unknown") == NULL && strstr(u, "d ") != NULL, "uptime line: %s", u);
    }
    free(out);
}

// 1: the unit has a start limit and does not retry a configuration error.
TEST(ausrv2_unit_has_start_limit) {
    char *s = slurp("server/install.sh");
    char *unit, *svc;
    CHECK(s != NULL);
    if (!s) return;
    unit = strstr(s, "[Unit]\nDescription=Skytiller multiplayer server");
    svc = strstr(s, "[Service]\nUser=skytiller");
    CHECK(unit != NULL && svc != NULL && unit < svc);
    if (unit && svc) {
        *svc = 0;                                            // directives live in [Unit]: the new spelling
        CHECK(strstr(unit, "StartLimitIntervalSec=") != NULL);
        CHECK(strstr(unit, "StartLimitBurst=") != NULL);
        *svc = '[';
        CHECK(strstr(svc, "RestartPreventExitStatus=2") != NULL);
        CHECK(strstr(svc, "Restart=on-failure") != NULL);
        CHECK(strstr(svc, "RestartSec=") != NULL);
    }
    free(s);
}

// a manual restart counts against the limit too: both scripts clear it before restarting.
TEST(ausrv2_scripts_reset_start_limit_before_restart) {
    char *u = slurp("server/update.sh");
    char *i = slurp("server/install.sh");
    char *r;
    CHECK(u != NULL && i != NULL);
    if (u) {
        r = strstr(u, "systemctl restart skytiller.service");
        CHECK(r != NULL);
        if (r) { char *rf = strstr(u, "reset-failed"); CHECK(rf != NULL && rf < r); }
        r = strstr(u, "putting the old one back");
        if (r) { char *rf = strstr(r, "reset-failed"), *rs = strstr(r, "systemctl restart"); CHECK(rf != NULL && rs != NULL && rf < rs); }
    }
    if (i) {
        r = strstr(i, "systemctl restart skytiller.service || true\n    if unit_ok");
        CHECK(r != NULL);
        if (r) { char *loop = strstr(i, "for lvl in 2 1 0"); char *rf = loop ? strstr(loop, "reset-failed") : NULL; CHECK(rf != NULL && rf < r); }
        CHECK(strstr(i, "*[!A-Za-z0-9]*) die") != NULL);     // the installer refuses a code the game cannot type
        CHECK(strstr(i, "A-Za-z0-9-") == NULL);
    }
    free(u);
    free(i);
}

// 8: the fuzz script exists, runs through tools/test.sh with a substring every aufz test carries.
TEST(ausrv2_fuzz_loaders_script_matches_the_tests) {
    char *s = slurp("tools/fuzz_loaders.sh");
    char *t = slurp("tests/test_aufz_fuzz.c");
    CHECK(s != NULL && t != NULL);
    if (s && t) {
        const char *p = t;
        int n = 0;
        CHECK(strstr(s, "tools/test.sh") != NULL);
        CHECK(strstr(s, "TESTS=\"aufz_\"") != NULL);
        while ((p = strstr(p, "\nTEST(")) != NULL) {         // every test in the fuzz file is selected by the substring
            CHECK(strncmp(p + 6, "aufz_", 5) == 0);
            n++;
            p += 6;
        }
        CHECK_MSG(n >= 18, "tests found in test_aufz_fuzz.c: %d", n);
        CHECK(strstr(s, "fuzz_guard/aufz_guard.c") != NULL);
    }
    free(s);
    free(t);
}

// 5-7: the 3DS-only fixes, as source guards (the code is ARM-compiled by hand; nothing here runs it).
static char *between(char *s, const char *from, const char *to) {   // text from `from` up to `to`, in a copy
    char *a = strstr(s, from), *b, *c;
    if (!a) return NULL;
    b = strstr(a + 1, to);
    if (!b) b = a + strlen(a);
    c = (char *)malloc((size_t)(b - a) + 1);
    if (!c) return NULL;
    memcpy(c, a, (size_t)(b - a));
    c[b - a] = 0;
    return c;
}

TEST(ausrv2_qrcam_stop_waits_for_port_idle_before_freeing) {
    char *s = slurp("source/platform/qrcam.c");
    char *f = s ? between(s, "void qrcam_stop(void)", "int qrcam_poll") : NULL;
    CHECK(f != NULL);
    if (f) {
        char *busy = strstr(f, "port_idle()"), *fr = strstr(f, "linearFree");
        CHECK(busy != NULL && fr != NULL && busy < fr);
        CHECK(strstr(f, "if (idle) linearFree") != NULL);      // not freed while the DMA could still run
        free(f);
    }
    f = s ? between(s, "static bool port_idle", "void qrcam_stop") : NULL;
    CHECK(f != NULL && strstr(f, "CAMU_IsBusy") != NULL && strstr(f, "svcSleepThread") != NULL);
    free(f);
    free(s);
}

TEST(ausrv2_updater_shutdown_wait_is_bounded) {
    char *s = slurp("source/platform/updater.c");
    char *f = s ? between(s, "void updater_shutdown(void)", "bool updater_busy") : NULL;
    CHECK(f != NULL);
    if (f) {
        char *wait = strstr(f, "SHUTDOWN_WAIT_MS"), *join = strstr(f, "threadJoin");
        CHECK(wait != NULL && join != NULL && wait < join);
        CHECK(strstr(f, "threadDetach") != NULL);
        CHECK(strstr(f, "U64_MAX") == NULL || strstr(f, "s_threadDone") < strstr(f, "U64_MAX"));
        free(f);
    }
    free(s);
}

TEST(ausrv2_uds_scan_list_only_written_under_lock) {
    char *s = slurp("source/platform/net_uds.c");
    char *f = s ? between(s, "static void op_scan(void)", "static void op_create") : NULL;
    CHECK(f != NULL);
    if (f) {
        char *lock = strstr(f, "LightLock_Lock(&s_gameLock)");
        char *p;
        CHECK(lock != NULL);
        for (p = f; (p = strstr(p, "S.nGames")) != NULL; p++) CHECK(lock != NULL && p > lock);
        for (p = f; (p = strstr(p, "S.games")) != NULL; p++) CHECK(lock != NULL && p > lock);
        for (p = f; (p = strstr(p, "S.found")) != NULL; p++) CHECK(lock != NULL && p > lock);
        free(f);
    }
    f = s ? between(s, "int netuds_scan_count(void)", "int netuds_host") : NULL;
    CHECK(f != NULL);
    if (f) {
        const char *p = f;
        int locks = 0;
        while ((p = strstr(p, "LightLock_Lock(&s_gameLock)")) != NULL) { locks++; p++; }
        CHECK_MSG(locks >= 2, "readers that lock: %d", locks);   // count + get
        free(f);
    }
    free(s);
}
