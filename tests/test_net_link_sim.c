// test_net_link_sim.c - NetLink over a simulated bad network: loss, duplicates, reorder, latency,
// jitter; fragments up to 12288 bytes arrive exactly once in order; seq / rseq wrap; keep-alive;
// timeout; resend back-off.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_buf.h"
#include "net/net_link_int.h"
#include "test_net_link_util.h"

typedef struct { uint32_t due; uint8_t to; uint16_t n; uint8_t d[NET_MTU]; } Pkt;
typedef struct {
    Pkt pk[4096];
    int cnt, overflow, blackhole;
    int loss, dup;                    // percent
    uint32_t lat, jit, rng;
    uint32_t dgrams[2], bytes[2];     // sent by endpoint 0 / 1
} Sim;
typedef struct { NetLink *l; Sim *s; int id; } End;

static uint32_t rnd(Sim *s) { s->rng ^= s->rng << 13; s->rng ^= s->rng >> 17; s->rng ^= s->rng << 5; return s->rng; }

static void sim_put(Sim *s, int to, const void *d, size_t n, uint32_t now) {
    Pkt *p;
    uint32_t delay = s->lat + (s->jit ? rnd(s) % (s->jit + 1) : 0);
    if (s->cnt >= 4096) { s->overflow++; return; }
    p = &s->pk[s->cnt++];
    p->due = now + delay;
    p->to = (uint8_t)to;
    p->n = (uint16_t)n;
    memcpy(p->d, d, n);
}

static uint32_t g_now;
static void snd(void *user, const void *d, size_t n) {
    End *e = (End *)user;
    Sim *s = e->s;
    e->s->dgrams[e->id]++;
    e->s->bytes[e->id] += (uint32_t)n;
    if (s->blackhole || (int)(rnd(s) % 100) < s->loss) return;
    sim_put(s, 1 - e->id, d, n, g_now);
    if ((int)(rnd(s) % 100) < s->dup) sim_put(s, 1 - e->id, d, n, g_now);
}

static void sim_deliver(Sim *s, End *ends, uint32_t now) {
    int i = 0;
    while (i < s->cnt) {
        if ((int32_t)(now - s->pk[i].due) >= 0) {
            Pkt p = s->pk[i];
            s->pk[i] = s->pk[--s->cnt];
            netlink_take(ends[p.to].l, p.d, p.n, now);
        } else i++;
    }
}

typedef struct { int loss, dup; uint32_t lat, jit; uint32_t nAB, nBA, size; } Scn;

// Runs one scenario; returns virtual ms taken, or 0 on timeout. Wire stats are printed.
static uint32_t run(const Scn *c, const char *name, int verbose) {
    static Sim sim;
    End e[2];
    uint32_t sendAB = 0, sendBA = 0, gotAB = 0, gotBA = 0, ubad = 0, ugot = 0, uidx = 0, now = 0;
    static uint8_t seen[1 << 19];
    uint8_t buf[NET_MSG_MAX], type;
    const uint8_t *d;
    size_t n, payload = 0;
    int order = 1;
    memset(&sim, 0, sizeof sim);
    memset(seen, 0, sizeof seen);
    sim.loss = c->loss; sim.dup = c->dup; sim.lat = c->lat; sim.jit = c->jit; sim.rng = 0x1234567u + (uint32_t)c->loss;
    e[0].l = netlink_new(); e[1].l = netlink_new();
    e[0].s = e[1].s = &sim; e[0].id = 0; e[1].id = 1;
    netlink_reset(e[0].l, 777, 0); netlink_reset(e[1].l, 777, 0);
    while ((gotAB < c->nAB || gotBA < c->nBA) && now < 4000000) {
        now += 5; g_now = now;
        sim_deliver(&sim, e, now);
        while (sendAB < c->nAB) {
            size_t sz = c->size ? c->size : nlt_msg_size(sendAB, 0);
            if (c->size) { if (sz > NET_MSG_MAX) sz = NET_MSG_MAX; }
            nlt_msg_fill(buf, sendAB, sz);
            if (netlink_put(e[0].l, c->size ? 1 : nlt_msg_type(sendAB), buf, sz, 1)) break;
            payload += sz; sendAB++;
        }
        while (sendBA < c->nBA) {
            size_t sz = nlt_msg_size(sendBA, 1);
            nlt_msg_fill(buf, sendBA, sz);
            if (netlink_put(e[1].l, nlt_msg_type(sendBA), buf, sz, 1)) break;
            payload += sz; sendBA++;
        }
        if (now % 20 == 0) {                         // an unreliable message every 20 ms
            uint8_t u[8]; memcpy(u, &uidx, 4); memcpy(u + 4, &uidx, 4);
            netlink_put(e[0].l, NM_BYE, u, 8, 0); uidx++;
        }
        while (netlink_next(e[1].l, &type, &d, &n)) {
            if (type == NM_BYE) {
                uint32_t k; memcpy(&k, d, 4);
                if (n != 8 || k >= (1 << 19) || seen[k]) ubad++;
                else { seen[k] = 1; ugot++; }
            } else {
                if (gotAB >= c->nAB || (c->size ? n != (c->size > NET_MSG_MAX ? NET_MSG_MAX : c->size) || memcmp(d, &gotAB, 4)
                    : !nlt_msg_ok(d, n, gotAB, 0, type))) order = 0;
                gotAB++;
            }
        }
        while (netlink_next(e[0].l, &type, &d, &n)) {
            if (gotBA >= c->nBA || !nlt_msg_ok(d, n, gotBA, 1, type)) order = 0;
            gotBA++;
        }
        netlink_flush(e[0].l, now, 4, snd, &e[0]);
        netlink_flush(e[1].l, now, 4, snd, &e[1]);
    }
    CHECK_MSG(gotAB == c->nAB && gotBA == c->nBA, "%s: got %u/%u and %u/%u", name, gotAB, c->nAB, gotBA, c->nBA);
    CHECK_MSG(order, "%s: a message was out of order, wrong or twice", name);
    CHECK_MSG(ubad == 0, "%s: %u unreliable messages arrived twice or bad", name, ubad);
    CHECK(sim.overflow == 0);
    if (verbose)
        printf("    net %-26s %6.1f s  A->B %u dg %u B  B->A %u dg %u B  payload %u B  wire/payload %.2f  unrel %u/%u  rtt %u ms\n",
               name, (double)now / 1000.0, sim.dgrams[0], sim.bytes[0], sim.dgrams[1], sim.bytes[1], (unsigned)payload,
               payload ? (double)(sim.bytes[0] + sim.bytes[1]) / (double)payload : 0.0, ugot, uidx, netlink_rtt(e[0].l));
    {
        uint32_t seqA = sim.dgrams[0];
        netlink_free(e[0].l); netlink_free(e[1].l);
        (void)seqA;
        return gotAB == c->nAB && gotBA == c->nBA ? now : 0;
    }
}

TEST(net_link_sim_mixed_messages) {
    static const Scn s[] = {
        {0, 0, 20, 0, 1000, 200, 0},
        {5, 2, 50, 20, 1000, 200, 0},
        {20, 5, 100, 60, 1000, 200, 0},
        {40, 10, 300, 150, 1000, 200, 0},
        {20, 3, 20, 280, 1000, 200, 0},          // latency 20..300 ms jitter, big reorder
    };
    static const char *names[] = {"0% loss 20ms", "5% loss dup2 50+-20", "20% loss dup5 100+-60",
                                  "40% loss dup10 300+-150", "20% loss 20..300ms"};
    unsigned i;
    NetLink *l = netlink_new();
    printf("    sizeof(NetLink) = %u bytes\n", (unsigned)sizeof *l);
    CHECK(sizeof *l < 100 * 1024);
    netlink_free(l);
    for (i = 0; i < sizeof s / sizeof s[0]; i++) run(&s[i], names[i], 1);
}

// 70000 one-fragment messages: datagram seq and reliable rseq both pass 65536 (and go through 0).
TEST(net_link_wrap_16bit) {
    Scn clean = {0, 0, 20, 0, 70000, 0, 1100};
    Scn rough = {20, 5, 40, 30, 70000, 0, 1100};
    run(&clean, "wrap clean 70000x1100", 1);
    run(&rough, "wrap 20% loss 70000x1100", 1);
}

// Nobody reads for a while: 20 messages of 12288 wait, nothing is lost, order is kept.
TEST(net_link_slow_reader_backpressure) {
    NetLink *a = netlink_new(), *b = netlink_new();
    static Sim sim; End e[2];
    uint8_t buf[NET_MSG_MAX], type; const uint8_t *d; size_t n;
    uint32_t now = 0, sent = 0, got = 0;
    int bad = 0;
    memset(&sim, 0, sizeof sim); sim.lat = 10; sim.rng = 99;
    e[0].l = a; e[1].l = b; e[0].s = e[1].s = &sim; e[0].id = 0; e[1].id = 1;
    netlink_reset(a, 5, 0); netlink_reset(b, 5, 0);
    while (got < 20 && now < 200000) {
        now += 5; g_now = now;
        sim_deliver(&sim, e, now);
        while (sent < 20) {
            memset(buf, (int)sent, sizeof buf);
            if (netlink_put(a, NM_CRAFT, buf, NET_MSG_MAX, 1)) break;
            sent++;
        }
        if (now > 5000)
            while (netlink_next(b, &type, &d, &n)) { if (n != NET_MSG_MAX || d[0] != got || d[n - 1] != got) bad++; got++; }
        netlink_flush(a, now, 4, snd, &e[0]);
        netlink_flush(b, now, 4, snd, &e[1]);
    }
    CHECK(got == 20);
    CHECK(bad == 0);
    netlink_free(a); netlink_free(b);
}

TEST(net_link_keepalive_and_timeout) {
    NetLink *a = netlink_new(), *b = netlink_new();
    static Sim sim; End e[2];
    uint32_t now = 0, deadAt = 0;
    int deadEarly = 0;
    memset(&sim, 0, sizeof sim); sim.lat = 10; sim.rng = 5;
    e[0].l = a; e[1].l = b; e[0].s = e[1].s = &sim; e[0].id = 0; e[1].id = 1;
    netlink_reset(a, 9, 0); netlink_reset(b, 9, 0);
    while (now < 5000) {                              // idle: only keep-alives
        now += 5; g_now = now;
        sim_deliver(&sim, e, now);
        netlink_flush(a, now, 4, snd, &e[0]);
        netlink_flush(b, now, 4, snd, &e[1]);
    }
    CHECK_MSG(sim.dgrams[0] >= 4 && sim.dgrams[0] <= 6, "keep-alives in 5 s: %u", sim.dgrams[0]);
    CHECK(!netlink_dead(a, now) && !netlink_dead(b, now));
    sim.blackhole = 1;
    while (now < 40000 && !deadAt) {
        now += 5; g_now = now;
        sim_deliver(&sim, e, now);
        netlink_flush(a, now, 4, snd, &e[0]);
        if (netlink_dead(a, now)) deadAt = now;
        else if (now > a->lastRecv + NET_TIMEOUT_MS) deadEarly = 1;
    }
    CHECK(deadAt != 0 && !deadEarly);
    CHECK(deadAt - a->lastRecv == NET_TIMEOUT_MS);
    printf("    dead reported %u ms after the last datagram (NET_TIMEOUT_MS %d)\n", deadAt - a->lastRecv, NET_TIMEOUT_MS);
    CHECK(!netlink_dead(a, a->lastRecv + NET_TIMEOUT_MS - 1));
    CHECK(netlink_dead(a, a->lastRecv + NET_TIMEOUT_MS));
    netlink_free(a); netlink_free(b);
}


// a reliable message to a peer that never answers is resent with growing gaps, not at a fixed pace
TEST(net_link_resend_backs_off) {
    NetLink *a = netlink_new();
    static Sim sim; End e[2];
    uint32_t now = 0, last = 0, gap[12]; int n = 0;
    uint8_t m[8] = {1,2,3,4,5,6,7,8};
    memset(&sim, 0, sizeof sim); sim.blackhole = 1; sim.rng = 3;
    e[0].l = a; e[1].l = a; e[0].s = e[1].s = &sim; e[0].id = 0; e[1].id = 1;
    netlink_reset(a, 9, 0);
    netlink_put(a, NM_CRAFT, m, sizeof m, 1);
    while (now < 12000) {
        uint32_t before = sim.dgrams[0];
        now += 5; g_now = now;
        netlink_flush(a, now, 4, snd, &e[0]);
        if (sim.dgrams[0] != before) { if (n > 0 && n <= 12) gap[n - 1] = now - last; last = now; n++; }
    }
    printf("    gaps:"); { int i; for (i = 0; i < n - 1 && i < 12; i++) printf(" %u", gap[i]); } printf("\n");
    CHECK_MSG(n >= 5, "sends seen: %d", n);
    CHECK_MSG(gap[1] >= 2 * gap[0], "gaps %u then %u should double", gap[0], gap[1]);
    CHECK_MSG(sim.dgrams[0] <= 20, "datagrams in 12 s to a dead peer: %u", sim.dgrams[0]);
    netlink_free(a);
}
