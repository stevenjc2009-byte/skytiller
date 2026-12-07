// test_net_soak_net_ausoak.c - the made-up network of the soak: loss, duplication, reorder, jitter, a hostile raw seat.
// (The NtSim of test_net_sync_util.c has no duplication, no loss per console and no raw seat, and its transport is static.)
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_soak_ausoak.h"
#include "test_net_soak_host_ausoak.h"
#include "test_net_guard_unet.h"
#include "net/net_sync_int.h"
#include "net/net_buf.h"
#include "sim/remote.h"

unsigned sk_rand(Sk *k) {
    k->rng ^= k->rng << 13;                 // xorshift32
    k->rng ^= k->rng >> 17;
    k->rng ^= k->rng << 5;
    return k->rng;
}
unsigned sk_below(Sk *k, unsigned n) { return n ? (sk_rand(k) >> 3) % n : 0u; }
uint32_t sk_now(const Sk *k) { return k->t0 + (uint32_t)k->ms; }

void sk_fail(Sk *k, const char *fmt, ...) {
    va_list ap;
    if (k->why[0]) return;                  // the first one is the one that counts
    va_start(ap, fmt);
    vsnprintf(k->why, sizeof k->why, fmt, ap);
    va_end(ap);
}

static void hash_in(Sk *k, int from, int to, const void *d, size_t n) {
    const unsigned char *p = (const unsigned char *)d;
    size_t i;
    k->hash = (k->hash ^ (uint32_t)(from * 16 + to)) * 16777619u;
    for (i = 0; i < n; i++) k->hash = (k->hash ^ p[i]) * 16777619u;
}

static void put(Sk *k, int from, int to, int gen, const void *d, size_t n, int extraDup) {
    int c = from == SK_RELAY ? to : from;
    SkPkt *p;
    int copies = 1 + (extraDup || (int)sk_below(k, 100) < k->dup[c < SK_N + 1 ? c : SK_H]);
    if (n > NET_MTU + 80) return;
    k->sent++;
    hash_in(k, from, to, d, n);
    if ((c < SK_N && k->cut[c]) || (c <= SK_H && (int)sk_below(k, 100) < k->loss[c])) {
        if (extraDup != 2) {                    // the line ate it: keep it, it may turn up much later
            int i = k->nlost++ % SK_LOST;
            k->lost[i].from = from; k->lost[i].to = to; k->lost[i].gen = gen; k->lost[i].n = (int)n;
            memcpy(k->lost[i].b, d, n);
        }
        return;
    }
    if (from == SK_RELAY && to <= SK_H) { memcpy(k->old[to], d, n); k->oldLen[to] = (int)n; }
    while (copies--) {
        if (k->nq == k->capq) {
            k->capq = k->capq ? k->capq * 2 : 128;
            k->q = (SkPkt *)realloc(k->q, sizeof *k->q * (size_t)k->capq);
        }
        p = &k->q[k->nq++];
        p->at = k->ms + (c <= SK_H ? k->lat[c] + (k->jit[c] ? (double)sk_below(k, (unsigned)k->jit[c] * 8u) / 8.0 : 0.0) : 20.0);
        p->from = from;
        p->to = to;
        p->gen = gen;
        p->n = (int)n;
        memcpy(p->b, d, n);
    }
    if (k->nq > k->maxq) k->maxq = k->nq;
}

typedef struct { Sk *k; int node; } Up;
static void up_send(void *u, const void *d, size_t n) {
    Up *up = (Up *)u;
    put(up->k, up->node, SK_RELAY, up->k->bump[up->node], d, n, 0);
}

static void down_send(void *u, uint64_t addr, const void *d, size_t n) {
    Sk *k = (Sk *)u;
    int node = (int)((addr - 1) & 15u), gen = (int)((addr - 1) >> 4);
    if (node == SK_PROBE_NODE) { sk_probe_take(k, d, n); return; }
    if (node > SK_H || gen != k->bump[node]) return;            // that address is gone: nobody listens there any more
    put(k, SK_RELAY, node, gen, d, n, 0);
}

static void trace_log(void *u, const char *line) { fprintf(stderr, "  [%6u] %s\n", (unsigned)((Sk *)u)->tick, line); }

static uint64_t addr_of(int node, int gen) { return (uint64_t)(1 + node + 16 * gen); }

Sk *sk_new(unsigned seed) {
    static const char *const name[SK_N] = { "ANN", "BOB", "CY" };
    Sk *k = (Sk *)calloc(1, sizeof *k);
    int c;
    k->seed = fz_seed = seed;
    fz_ctx = "ausoak";
    gb_init();
    k->rng = seed * 2654435761u + 12345u;
    if (!k->rng) k->rng = 1;
    k->t0 = 5000;
    k->hash = 2166136261u;
    k->hMode = -1;
    k->relay = relay_new("", 77u + seed, down_send, getenv("AUSOAK_TRACE") ? trace_log : NULL, k);
    for (c = 0; c < SK_N; c++) {
        k->w[c] = (World *)calloc(1, sizeof(World));
        world_init(k->w[c]);
        k->w[c]->active = -1;
        k->s[c] = netsync_new(name[c], "", 1000u + (unsigned)c);
        netsync_attach(k->s[c], k->w[c]);
        netsync_scene(k->s[c], NET_SCENE_FLY);
    }
    k->hl = netlink_new();
    netlink_reset(k->hl, 0, sk_now(k));
    sk_net_heal(k);
    return k;
}

void sk_free(Sk *k) {
    int c;
    for (c = 0; c < SK_N; c++) { netsync_free(k->s[c]); free(k->w[c]); }
    netlink_free(k->hl);
    relay_free(k->relay);
    free(k->q);
    free(k);
}

void sk_net_heal(Sk *k) {
    int c;
    for (c = 0; c <= SK_H; c++) { k->loss[c] = k->dup[c] = 0; k->lat[c] = 30; k->jit[c] = 10; }
}

void sk_net_chaos(Sk *k) {
    int c;
    for (c = 0; c <= SK_H; c++) {
        k->loss[c] = (int)sk_below(k, 31);
        k->dup[c] = (int)sk_below(k, 25);
        k->lat[c] = 10 + (int)sk_below(k, 120);
        k->jit[c] = (int)sk_below(k, 100);
    }
}

int sk_honest_seat(const Sk *k, int p) {      // a seat held by one of the three consoles; the hostile peer (cid 666) and any stranger never ack on purpose
    uint32_t cid = k->relay->slot[p].clientId;
    return cid >= 1000u && cid < 1000u + SK_N;
}

int sk_pending(const Sk *k) {
    int c, n = 0;
    for (c = 0; c < SK_N; c++) n += netlink_pending(k->s[c]->link);
    for (c = 1; c <= NET_PLAYERS; c++)
        if (sk_honest_seat(k, c)) n += netlink_pending(k->relay->slot[c].link);
    return n;
}

void sk_reborn(Sk *k, int c) {
    static const char *const name[SK_N] = { "ANN", "BOB", "CY" };
    netsync_free(k->s[c]);
    world_init(k->w[c]);
    k->w[c]->active = -1;
    k->s[c] = netsync_new(name[c], "", 1000u + (unsigned)c);
    netsync_attach(k->s[c], k->w[c]);
    netsync_scene(k->s[c], NET_SCENE_FLY);
    k->bump[c]++;                           // a new socket: the old address gets nothing any more
    memset(k->sayGot[c], 0, sizeof k->sayGot[c]);
    sk_note_reborn(k, c);
    k->nreborn++;
}

void sk_late(Sk *k) {
    int i, m = k->nlost < SK_LOST ? k->nlost : SK_LOST;
    for (i = 0; i < m; i++) {
        put(k, k->lost[i].from, k->lost[i].to, k->lost[i].gen, k->lost[i].b, (size_t)k->lost[i].n, 2);
        k->replayed++;
    }
    k->nlost = 0;
}

void sk_replay(Sk *k, int node) {
    if (node < 0 || node > SK_H || !k->oldLen[node]) return;
    put(k, SK_RELAY, node, k->bump[node], k->old[node], (size_t)k->oldLen[node], 0);
    k->replayed++;
}

static void deliver(Sk *k) {
    int i;
    for (;;) {
        int best = -1;
        SkPkt p;
        for (i = 0; i < k->nq; i++)
            if (k->q[i].at <= k->ms && (best < 0 || k->q[i].at < k->q[best].at)) best = i;
        if (best < 0) return;
        p = k->q[best];
        k->q[best] = k->q[--k->nq];
        if (p.to == SK_RELAY) relay_take(k->relay, addr_of(p.from, p.gen), gput(p.b, (size_t)p.n), (size_t)p.n, sk_now(k));
        else if (p.to == SK_H) sk_hostile_take(k, p.b, (size_t)p.n);
        else if (!k->frozen[p.to] && !k->cut[p.to]) netsync_take(k->s[p.to], gput(p.b, (size_t)p.n), (size_t)p.n, sk_now(k));
    }
}

void sk_tick(Sk *k) {
    int c;
    k->ms += SK_FRAME_MS;
    k->tick++;
    deliver(k);
    relay_step(k->relay, sk_now(k));
    { Up hu; hu.k = k; hu.node = SK_H; sk_hostile_step(k, up_send, &hu); }
    for (c = 0; c < SK_N; c++) {
        Up u;
        const char *why;
        if (k->frozen[c]) continue;
        u.k = k;
        u.node = c;
        netsync_pre(k->s[c], sk_now(k));
        sk_poll(k, c);
        world_step(k->w[c], netsync_dt(k->s[c], 1.0 / 60.0));
        netsync_post(k->s[c], sk_now(k), up_send, &u);
        { int q; for (q = 0; q < k->w[c]->nevents; q++) { EventType et = k->w[c]->events[q].type; if (et == EV_EXPLODE || et == EV_BURNUP || et == EV_SHATTER) k->nboom++; } }
        k->w[c]->nevents = 0;
        sk_watch_session(k, c);
        why = world_check(k->w[c]);
        if (why) { k->badWorld++; sk_fail(k, "world_check console %d: %s (tick %ld)", c, why, k->tick); }
    }
}

void sk_run(Sk *k, double sec) {
    int i, f = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < f; i++) {
        sk_tick(k);
        if (k->tick % 120 == 0) sk_check_light(k);
        if (k->why[0]) return;
    }
}
