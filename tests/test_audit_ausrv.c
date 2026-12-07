// test_audit_ausrv.c - server audit (tag -ausrv): relay log volume / secrecy under flood, and static guards on
// the server scripts (they cannot run here: they need root, systemd and a Debian container). Host test; the
// script checks read server/*.sh relative to the project root (tools/test.sh runs from there).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_relay_util.h"

#define CODE "QWERTYUIOP9"

// ---- relay log: bounded, and never the join code ----
typedef struct { int lines; int leaks; } LogSink;
static void sink_log(void *u, const char *line) {
    LogSink *s = (LogSink *)u;
    s->lines++;
    if (strstr(line, CODE) || strstr(line, "WRONGGUESS")) s->leaks++;
}
static void sink_send(void *u, uint64_t a, const void *d, size_t n) { (void)u; (void)a; (void)d; (void)n; }

TEST(ausrv_log_flood_wrong_codes_bounded_and_secret) {
    LogSink s = {0, 0};
    NetRelay *r = relay_new(CODE, 7, sink_send, sink_log, &s);
    uint32_t t = 5000;
    int i;
    CHECK(r != NULL);
    if (!r) return;
    for (i = 0; i < 6000; i++) {                    // 6000 wrong codes from 6000 different addresses in 6 s
        size_t n = rt_mk_hello(NET_PROTO_VER, "Flood", "WRONGGUESS", 100 + (uint32_t)i);
        t += 1;
        relay_take(r, (0x0A000000ull + (uint64_t)i) << 16 | 1000u, rt_dg, n, t);   // a new IP each time: the per-IP lockout cannot help
        if (i % 50 == 0) relay_step(r, t);
    }
    CHECK_MSG(s.lines <= 40, "log lines under a 6 s wrong-code flood: %d", s.lines);
    CHECK(s.leaks == 0);
    CHECK(relay_players(r) == 0);
    relay_free(r);
}

TEST(ausrv_log_garbage_datagrams_silent) {
    LogSink s = {0, 0};
    NetRelay *r = relay_new(CODE, 7, sink_send, sink_log, &s);
    uint8_t g[200];
    uint32_t t = 9000;
    int i, j;
    CHECK(r != NULL);
    if (!r) return;
    for (i = 0; i < 4000; i++) {
        size_t n = 1 + rt_rnd() % sizeof g;
        for (j = 0; j < (int)n; j++) g[j] = (uint8_t)rt_rnd();
        t += 2;
        relay_take(r, 0x0B000000ull << 16 | (uint64_t)(2000 + i % 300), g, n, t);
    }
    relay_step(r, t);
    CHECK_MSG(s.lines <= 5, "log lines for 4000 garbage datagrams: %d", s.lines);
    CHECK(s.leaks == 0);
    relay_free(r);
}

TEST(ausrv_log_join_leave_never_has_code) {
    LogSink s = {0, 0};
    NetRelay *r = relay_new(CODE, 7, sink_send, sink_log, &s);
    uint32_t t = 2000;
    size_t n;
    CHECK(r != NULL);
    if (!r) return;
    n = rt_mk_hello(NET_PROTO_VER, "Ann", CODE, 1);
    relay_take(r, 0x0C000000ull << 16 | 4000, rt_dg, n, t);
    CHECK(relay_players(r) == 1);
    relay_step(r, t + 600000);                       // silent: times out and leaves
    CHECK(relay_players(r) == 0);
    CHECK(s.lines >= 2);                             // join + leave were logged
    CHECK(s.leaks == 0);
    relay_free(r);
}

// ---- script text guards ----
static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)n + 1);
    if (b) { b[fread(b, 1, (size_t)n, f)] = 0; }
    fclose(f);
    return b;
}

// status.sh runs for anybody who can log in and is pasted into chats: it must never read the config or the code.
TEST(ausrv_status_sh_never_touches_config) {
    char *s = slurp("server/status.sh");
    CHECK(s != NULL);
    if (!s) return;
    CHECK(!strstr(s, "server.conf"));
    CHECK(!strstr(s, "SKYTILLER_CODE"));
    CHECK(!strstr(s, "/etc/skytiller"));
    CHECK(!strstr(s, "CODE"));
    free(s);
}

// update.sh rollback: cp onto the binary a crashed-but-running service holds open fails with "Text file busy"
// (and set -e then ends the script before the old binary is back). The old binary must go in through a new
// name and a rename, like the forward path does.
TEST(ausrv_update_rollback_swaps_by_rename) {
    char *s = slurp("server/update.sh");
    char *at;
    CHECK(s != NULL);
    if (!s) return;
    at = strstr(s, "putting the old one back");
    CHECK(at != NULL);
    if (at) {
        char *end = strstr(at, "exit 1");
        CHECK(end != NULL);
        if (end) {
            *end = 0;
            CHECK(!strstr(at, "cp -a \"$BIN.prev\" \"$BIN\"\n"));
            CHECK(strstr(at, "\"$BIN.new\"") != NULL && strstr(at, "mv -f \"$BIN.new\" \"$BIN\"") != NULL);
        }
    }
    free(s);
}

// install.sh: when no unit level keeps the new binary running and a previous binary exists, it is put back
// (by rename) before install.sh gives up, so a failed re-run does not leave a crash-looping server.
TEST(ausrv_install_restores_previous_binary_when_service_will_not_run) {
    char *s = slurp("server/install.sh");
    char *loop, *die;
    CHECK(s != NULL);
    if (!s) return;
    loop = strstr(s, "[ -n \"$LEVEL_USED\" ] ||");
    CHECK(loop != NULL);
    die = loop ? strstr(loop, "the service does not run even with the plain unit") : NULL;
    CHECK(die != NULL);
    if (loop && die) {
        char *rb;
        loop = strstr(s, "LEVEL_USED=\"\"");
        rb = loop ? strstr(loop, "skytiller-server.prev") : NULL;
        CHECK(rb != NULL && rb < die);
        if (rb) {
            char saved = *die;
            *die = 0;
            CHECK(strstr(rb, "mv -f") != NULL);
            *die = saved;
        }
    }
    free(s);
}

// every unit level carries the base hardening and the restart policy.
TEST(ausrv_install_unit_base_hardening_present) {
    char *s = slurp("server/install.sh");
    char *base, *l1;
    CHECK(s != NULL);
    if (!s) return;
    base = strstr(s, "[Service]\nUser=skytiller");
    l1 = strstr(s, "if [ \"$lvl\" -ge 1 ]");
    CHECK(base != NULL && l1 != NULL && base < l1);
    if (base && l1) {
        *l1 = 0;
        CHECK(strstr(base, "NoNewPrivileges=true") != NULL);
        CHECK(strstr(base, "ProtectSystem=strict") != NULL);
        CHECK(strstr(base, "Restart=on-failure") != NULL);
        CHECK(strstr(base, "MemoryMax=") != NULL);
        CHECK(strstr(base, "ReadWritePaths=$DATA") != NULL);
    }
    free(s);
}
