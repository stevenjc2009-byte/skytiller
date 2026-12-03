// test_net_link.c - NetLink: malformed and fuzzed datagrams are dropped without crashing; old,
// duplicate and far datagrams; put limits. The simulated-network tests are in test_net_link_sim.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_buf.h"
#include "net/net_link_int.h"
#include "test_net_link_util.h"

static uint32_t xr(uint32_t *st) { *st ^= *st << 13; *st ^= *st >> 17; *st ^= *st << 5; return *st; }

TEST(net_link_malformed_dropped) {
    NetLink *l = netlink_new();
    uint8_t b[NET_MTU], type; const uint8_t *d; size_t n, k;
    int i;
    netlink_reset(l, 42, 0);
    // good one first
    k = nlt_mk(b, 42, 1, 0, 0); k = nlt_add_u(b, k, NM_PING, "ok");
    CHECK(netlink_take(l, b, k, 1) == 0);
    CHECK(netlink_next(l, &type, &d, &n) && type == NM_PING && n == 2 && !memcmp(d, "ok", 2));
    for (i = 0; i < 16; i++) {
        k = nlt_mk(b, 42, (uint16_t)(2 + i), 0, 0);
        switch (i) {
        case 0: b[0] ^= 1; k = nlt_add_u(b, k, NM_PING, "x"); break;                 // magic
        case 1: b[2] = 9; k = nlt_add_u(b, k, NM_PING, "x"); break;                  // version
        case 2: b[3] = 1; k = nlt_add_u(b, k, NM_PING, "x"); break;                  // flags
        case 3: b[4] ^= 1; k = nlt_add_u(b, k, NM_PING, "x"); break;                 // token
        case 4: k = nlt_add_u(b, k, NM_PING, "abc"); k -= 1; break;                  // length past the end
        case 5: k = nlt_add_u(b, k, 0, "x"); break;                                  // type 0
        case 6: k = nlt_add_u(b, k, NM_COUNT, "x"); break;                           // type too big
        case 7: k = nlt_add_r(b, k, NM_CRAFT, 0, 0, 0, "x"); break;                  // nfrag 0
        case 8: k = nlt_add_r(b, k, NM_CRAFT, 0, 2, 2, "x"); break;                  // frag >= nfrag
        case 9: k = nlt_add_r(b, k, NM_CRAFT, 0, 0, NL_MAXFRAG + 1, "x"); break;     // nfrag too big
        case 10: b[k++] = (uint8_t)(NM_CRAFT | 0x80); b[k++] = 2; b[k++] = 0; b[k++] = 0; b[k++] = 0; break;   // len < 4
        case 11: k = 10; break;                                                  // short
        case 12: k = nlt_mk(b, 42, 0, 0, 0); k = nlt_add_u(b, k, NM_PING, "x"); break;   // seq 0
        case 13: k = nlt_add_r(b, k, NM_CRAFT, 500, 0, 1, "far"); break;             // rseq beyond the window
        case 14: { static char big[NL_FRAG + 2]; memset(big, 'a', NL_FRAG + 1); k = nlt_add_r(b, k, NM_CRAFT, 0, 0, 1, big); } break;
        default: k = nlt_add_u(b, k, NM_PING, "x"); k = nlt_add_u(b, k, NM_PING, "y"); k -= 2; break;   // 2nd message cut
        }
        CHECK_MSG(netlink_take(l, b, k, 2) == -1, "malformed case %d accepted", i);
        CHECK_MSG(!netlink_next(l, &type, &d, &n), "malformed case %d left a message", i);
    }
    CHECK(l->recvHi == 1);                                                       // none touched the window
    CHECK(netlink_take(l, b, NET_MTU + 1, 3) == -1);
    k = nlt_mk(b, 42, 2, 0, 0); k = nlt_add_u(b, k, NM_PING, "ok2");
    CHECK(netlink_take(l, b, k, 3) == 0 && netlink_next(l, &type, &d, &n));       // still works
    netlink_free(l);
}

TEST(net_link_duplicate_old_and_far) {
    NetLink *l = netlink_new();
    uint8_t b[NET_MTU], type; const uint8_t *d; size_t n, k;
    int got = 0;
    netlink_reset(l, 1, 0);
    k = nlt_mk(b, 1, 100, 0, 0); k = nlt_add_u(b, k, NM_PING, "a");
    CHECK(netlink_take(l, b, k, 1) == 0);
    CHECK(netlink_take(l, b, k, 1) == -1);                                       // exact duplicate
    k = nlt_mk(b, 1, 120, 0, 0); k = nlt_add_u(b, k, NM_PING, "b");
    CHECK(netlink_take(l, b, k, 1) == 0);
    k = nlt_mk(b, 1, 110, 0, 0); k = nlt_add_u(b, k, NM_PING, "c");                      // late but in window
    CHECK(netlink_take(l, b, k, 1) == 0);
    CHECK(netlink_take(l, b, k, 1) == -1);                                       // and again
    k = nlt_mk(b, 1, 50, 0, 0); k = nlt_add_u(b, k, NM_PING, "d");                       // 70 behind
    CHECK(netlink_take(l, b, k, 1) == -1);
    k = nlt_mk(b, 1, (uint16_t)(120 + NL_FWD_MAX + 1), 0, 0); k = nlt_add_u(b, k, NM_PING, "e");
    CHECK(netlink_take(l, b, k, 1) == -1);                                       // jumps too far ahead
    while (netlink_next(l, &type, &d, &n)) got++;
    CHECK(got == 3);
    // wrap of the datagram number: 65534, 65535, 1, 2 (0 is never used)
    netlink_reset(l, 1, 0);
    { uint16_t s[4] = {65534, 65535, 1, 2}; int i;
      for (i = 0; i < 4; i++) { k = nlt_mk(b, 1, s[i], 0, 0); k = nlt_add_u(b, k, NM_PING, "w"); CHECK(netlink_take(l, b, k, 1) == 0); }
      for (i = 0; i < 4; i++) { k = nlt_mk(b, 1, s[i], 0, 0); k = nlt_add_u(b, k, NM_PING, "w"); CHECK(netlink_take(l, b, k, 1) == -1); } }
    netlink_free(l);
}

TEST(net_link_put_limits) {
    NetLink *l = netlink_new();
    static uint8_t big[NET_MSG_MAX + 1];
    int i, ok = 0;
    netlink_reset(l, 1, 0);
    CHECK(netlink_put(l, NM_CRAFT, big, NET_MSG_MAX + 1, 1) == -1);
    CHECK(netlink_put(l, NM_POSE, big, NL_UMAX + 1, 0) == -1);
    CHECK(netlink_put(l, 0, big, 1, 1) == -1);
    CHECK(netlink_put(l, NM_COUNT, big, 1, 0) == -1);
    for (i = 0; i < 100; i++) if (netlink_put(l, NM_CRAFT, big, NET_MSG_MAX, 1) == 0) ok++;
    CHECK(ok == NL_SQ / NL_MAXFRAG);                      // 3 biggest fit, the rest are refused
    for (i = 0; i < 100; i++) CHECK(netlink_put(l, NM_POSE, big, 60, 0) == 0);   // oldest dropped
    netlink_free(l);
}

typedef struct { uint8_t (*c)[NET_MTU]; size_t *len; int n, max; } Cap;
static void cap_snd(void *u, const void *d, size_t n) {
    Cap *c = (Cap *)u;
    CHECK(n <= NET_MTU);
    if (c->n < c->max) { memcpy(c->c[c->n], d, n); c->len[c->n] = n; c->n++; }
}

TEST(net_link_fuzz_50000) {
    static uint8_t corpus[300][NET_MTU];
    static size_t clen[300];
    NetLink *src = netlink_new(), *dst = netlink_new();
    uint8_t m[NET_MTU], type; const uint8_t *d; size_t n;
    uint32_t st = 0xC0FFEE, i, acc = 0, drop = 0, msgs = 0, now = 0;
    Cap cap;
    int badMsg = 0;
    cap.c = corpus; cap.len = clen; cap.n = 0; cap.max = 300;
    netlink_reset(src, 3, 0); netlink_reset(dst, 3, 0);
    for (i = 0; cap.n < 300 && i < 20000; i++) {              // valid datagrams of many shapes
        uint8_t buf[NET_MSG_MAX];
        size_t sz = nlt_msg_size(i, 2);
        nlt_msg_fill(buf, i, sz);
        if (i % 3) netlink_put(src, nlt_msg_type(i), buf, sz, 1);
        else netlink_put(src, NM_POSE, buf, sz > NL_UMAX ? 60 : sz, 0);
        now += 150;
        netlink_flush(src, now, 1, cap_snd, &cap);
    }
    CHECK(cap.n == 300);
    for (i = 0; i < 50000; i++) {
        size_t k = clen[xr(&st) % 300];
        int mode = (int)(xr(&st) % 8), j, f;
        memcpy(m, corpus[xr(&st) % 300], NET_MTU);
        k = clen[xr(&st) % 300] ? k : 0;
        if (mode < 3) { f = 1 + (int)(xr(&st) % 4); for (j = 0; j < f; j++) m[xr(&st) % k] ^= (uint8_t)(1u << (xr(&st) % 8)); }
        else if (mode == 3) k = xr(&st) % (k + 1);
        else if (mode == 4) { k = nlt_mk(m, 3, (uint16_t)xr(&st), (uint16_t)xr(&st), xr(&st)); f = (int)(xr(&st) % 600); for (j = 0; j < f && k < NET_MTU; j++) m[k++] = (uint8_t)xr(&st); }
        else if (mode == 5) { k = xr(&st) % (NET_MTU + 40); for (j = 0; j < (int)k && j < NET_MTU; j++) m[j] = (uint8_t)xr(&st); }
        else if (mode == 6) { m[8] = (uint8_t)xr(&st); m[9] = (uint8_t)xr(&st); }
        if (k > NET_MTU) k = NET_MTU;
        if (netlink_take(dst, m, k, now) == 0) acc++; else drop++;
        while (netlink_next(dst, &type, &d, &n)) {
            msgs++;
            if (type == 0 || type >= NM_COUNT || n > NET_MSG_MAX) badMsg++;
        }
        if (i % 7 == 0) { cap.n = 0; cap.max = 0; netlink_flush(dst, now += 300, 3, cap_snd, &cap); }
        if (i % 40 == 0) netlink_reset(dst, 3, now);
    }
    CHECK(badMsg == 0);
    CHECK(acc > 1000 && drop > 1000);
    printf("    fuzz: 50000 datagrams, %u accepted, %u dropped, %u messages out, no crash\n", acc, drop, msgs);
    netlink_free(src); netlink_free(dst);
}
