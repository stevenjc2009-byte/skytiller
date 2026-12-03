// netbot.c - netbot main: the game's own simulation (source/core, sim, net) run headless at 60 steps a
// second as one player, over a real UDP socket to a server (or to lossy.py in between).
//   netbot HOST[:PORT] --name ANN [--code X] [--pad N] [--script file] [--log file] [--log-hz N]
//          [--cid N] [--mut-out PERMILLE] [--mut-in PERMILLE] [--junk PER_SEC] [--seed N] [--exit-on-refuse] [-v]
// Exit codes: 0 ok, 3 usage / socket, 4 a script wait timed out, 5 spawn failed, 7 world_check failed,
// 20+n refused by the server (n = NET_REFUSE_*), 99 lost the server for good.
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "netbot.h"
#include "nb_sock.h"
#include "net/net_proto.h"
#include "sim/remote.h"
#include "sim/terrain.h"

double nb_wall(const Bot *b) { return (double)b->frame / 60.0; }

int nb_send_raw(Bot *b, const void *d, size_t n) {
    if (b->leftNet) return 0;
    b->sent++;
    b->sentBytes += (long)n + 28;
    return nbs_send(d, n);
}

static unsigned rnd(Bot *b) {
    b->rng = b->rng * 1664525u + 1013904223u;
    return b->rng >> 8;
}

// the NetSend of the client: datagrams go out, maybe altered
static void up_send(void *user, const void *d, size_t n) {
    Bot *b = (Bot *)user;
    uint8_t buf[1500];
    if (n > 1400) return;
    memcpy(buf, d, n);
    if (b->mutOut > 0 && (int)(rnd(b) % 1000u) < b->mutOut) n = nb_mutate(b, buf, n, 1400);
    if (n) nb_send_raw(b, buf, n);
}

static void session_start(Bot *b) {
    b->w = (World *)calloc(1, sizeof(World));
    world_init(b->w);
    b->w->active = -1;
    b->ns = netsync_new(b->pname, b->code, b->cid);
    netsync_attach(b->ns, b->w);
    netsync_scene(b->ns, NET_SCENE_FLY);
    netsync_want_pad(b->ns, b->wantPad);
    b->leftNet = 0;
    b->apOn = b->ascent = b->holdOn = b->pitchOn = 0;
    b->logNext = 0.0;
    b->lastState = -1;
    nb_say(b, "session start name=%s cid=%u", b->pname, (unsigned)b->cid);
}

static void session_end(Bot *b, int bye) {
    if (bye && !b->leftNet) netsync_leave(b->ns, up_send, b);
    b->leftNet = 1;
}

static void session_free(Bot *b) {
    netsync_free(b->ns);
    free(b->w);
    b->ns = NULL;
    b->w = NULL;
}

static void receive(Bot *b) {
    uint8_t buf[1600];
    int n, k = 0;
    while (k++ < 200 && (n = nbs_recv(buf, sizeof buf)) > 0) {
        size_t len = (size_t)n;
        if (b->leftNet) continue;
        b->got++;
        b->gotBytes += n + 28;
        if (b->mutIn > 0 && (int)(rnd(b) % 1000u) < b->mutIn) len = nb_mutate(b, buf, len, sizeof buf);
        if (len) netsync_take(b->ns, buf, len, b->now);
    }
}

static const char *state_name(int s) {
    static const char *nm[] = { "OFF", "JOINING", "ON", "REFUSED", "LOST" };
    return s >= 0 && s <= 4 ? nm[s] : "?";
}

static void watch_state(Bot *b) {
    NetStatus st;
    netsync_status(b->ns, &st);
    if (st.state == b->lastState) return;
    b->lastState = st.state;
    nb_say(b, "net state %s refuse=%d me=%d pad=%d", state_name(st.state), st.refuse, st.player, st.pad);
    if (st.state == NS_REFUSED && b->exitOnRefuse) { b->quit = 1; b->exitCode = 20 + st.refuse; }
}

static void frame(Bot *b) {
    const char *why;
    b->now = nbs_ms() + 1000u;
    receive(b);
    if (b->rejoin) {
        b->rejoin = 0;
        session_end(b, 1);
        session_free(b);
        session_start(b);
    }
    if (b->junkPerSec > 0 && !b->leftNet && b->now - b->junkMs >= 1000u / (unsigned)b->junkPerSec) { b->junkMs = b->now; nb_junk(b); }
    netsync_pre(b->ns, b->now);
    nb_script_step(b);
    if (b->leave) { b->leave = 0; session_end(b, 1); nb_say(b, "left"); }
    nb_fly_step(b);
    world_step(b->w, b->leftNet ? NB_DT : netsync_dt(b->ns, NB_DT));
    if (!b->leftNet) netsync_post(b->ns, b->now, up_send, b);
    nb_log_events(b);
    b->w->nevents = 0;
    why = world_check(b->w);
    if (why) { b->bad++; if (b->bad <= 5) nb_say(b, "WORLD_CHECK %s", why); }
    watch_state(b);
    nb_log_state(b);
    nb_log_status(b);
    b->frame++;
}

static int opt_int(int argc, char **argv, int *i, int *out) {
    if (*i + 1 >= argc) return -1;
    *out = atoi(argv[++*i]);
    return 0;
}

int main(int argc, char **argv) {
    Bot *b = (Bot *)calloc(1, sizeof *b);
    const char *host = NULL, *script = NULL, *logPath = NULL;
    uint32_t start;
    int i, v, rc;
    strcpy(b->pname, "BOT");
    b->cid = 4242u;
    b->logHz = 1;
    b->rng = 12345u;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--name") && i + 1 < argc) { strncpy(b->pname, argv[++i], NET_NAME_LEN - 1); }
        else if (!strcmp(a, "--code") && i + 1 < argc) { strncpy(b->code, argv[++i], NET_CODE_LEN - 1); }
        else if (!strcmp(a, "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(a, "--log") && i + 1 < argc) logPath = argv[++i];
        else if (!strcmp(a, "--pad") && !opt_int(argc, argv, &i, &b->wantPad)) {}
        else if (!strcmp(a, "--log-hz") && !opt_int(argc, argv, &i, &b->logHz)) { if (b->logHz < 1) b->logHz = 1; }
        else if (!strcmp(a, "--cid") && !opt_int(argc, argv, &i, &v)) b->cid = (uint32_t)v;
        else if (!strcmp(a, "--seed") && !opt_int(argc, argv, &i, &v)) b->rng = (unsigned)v * 2654435761u + 1u;
        else if (!strcmp(a, "--mut-out") && !opt_int(argc, argv, &i, &b->mutOut)) {}
        else if (!strcmp(a, "--mut-in") && !opt_int(argc, argv, &i, &b->mutIn)) {}
        else if (!strcmp(a, "--junk") && !opt_int(argc, argv, &i, &b->junkPerSec)) {}
        else if (!strcmp(a, "--exit-on-refuse")) b->exitOnRefuse = 1;
        else if (!strcmp(a, "-v")) b->verbose = 1;
        else if (a[0] != '-' && !host) host = a;
        else { fprintf(stderr, "netbot: bad option %s\n", a); return 3; }
    }
    if (!host) {
        fprintf(stderr, "usage: netbot HOST[:PORT] --name N [--code C] [--pad 0-3] [--script f] [--log f] [--log-hz n] [--cid n]\n"
                        "              [--mut-out permille] [--mut-in permille] [--junk per_sec] [--seed n] [--exit-on-refuse]\n");
        return 3;
    }
    b->log = logPath ? fopen(logPath, "w") : stdout;
    if (!b->log) { fprintf(stderr, "netbot: cannot write %s\n", logPath); return 3; }
    if (script && nb_script_load(b, script)) return 3;
    if (nbs_open(host, NET_PORT)) return 3;
#ifdef NB_PAD_API
    terrain_set_pads(NET_PLAYERS);
#endif
    session_start(b);
    start = nbs_ms();
    while (!b->quit) {
        uint32_t el = nbs_ms() - start;
        long due = (long)((double)el * 0.06) - (long)b->frame;
        if (due > 12) { b->frame += (uint32_t)(due - 1); due = 1; }     // far behind: skip ahead, never spiral
        if (due <= 0) { nbs_sleep(1); continue; }
        while (due-- > 0 && !b->quit) frame(b);
        if (!b->w->nevents && b->frame % 600u == 0) fflush(b->log);
    }
    nb_say(b, "exit rc=%d frames=%u badWorld=%d sent=%ld got=%ld", b->exitCode, (unsigned)b->frame, b->bad, b->sent, b->got);
    if (b->exitCode == 0 && b->bad) b->exitCode = 7;
    session_end(b, 1);
    nbs_sleep(50);
    rc = b->exitCode;
    session_free(b);
    nbs_close();
    if (b->log != stdout) fclose(b->log);
    return rc;
}
