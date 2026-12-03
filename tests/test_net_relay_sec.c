// test_net_relay_sec.c - relay: what a hostile client or stranger must not be able to do, and that a
// slow client loses nothing.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

static size_t hit_bytes(uint8_t *b, uint32_t from, uint32_t to, float vin) {
    NetW w;
    nw_init(&w, b, 64);
    nw_u32(&w, from); nw_u32(&w, to); nw_u16(&w, 1); nw_u16(&w, 2);
    nw_f32(&w, vin); nw_f32(&w, 1.0f); nw_f32(&w, 0.5f); nw_f32(&w, 0.5f); nw_f32(&w, 1.0f); nw_f32(&w, 0.0f);
    nw_f32(&w, 1000.0f); nw_f64(&w, 5.0);
    return w.n;
}

static size_t dock_bytes(uint8_t *b, uint8_t type, uint32_t a, uint32_t c) {
    NetW w;
    nw_init(&w, b, 64);
    nw_u32(&w, a); nw_u16(&w, 1);
    if (type == NM_UNDOCK) return w.n;
    nw_u32(&w, c); nw_u16(&w, 2);
    if (type == NM_DOCK_OK) nw_u32(&w, 7);
    return w.n;
}

TEST(relay_sec_flood_does_not_block_joining) {
    Kit *k = kit_new("", 3);
    KitClient *c;

    int t, i;
    size_t n = rt_mk_hello(NET_PROTO_VER + 1, "X", "", 1);

    for (t = 0; t < 100; t++) {                           // one address sends 5000 a second ...
        for (i = 0; i < 50; i++) relay_take(k->relay, 9, rt_dg, n, k->now);
        kit_run(k, 10);
    }
    for (i = 0; i < 500; i++) relay_take(k->relay, 9, rt_dg, n, k->now);
    CHECK(rl_allow(k->relay, 10, k->now) == 1);           // at this very moment another address is heard
    c = kit_client(k, 500, "Ann", 11);
    kc_hello(c, "");
    for (t = 0; t < 100; t++) {                           // ... and goes on
        for (i = 0; i < 50; i++) relay_take(k->relay, 9, rt_dg, n, k->now);
        kit_run(k, 10);
        if (c->welcomed) break;
    }
    CHECK(c->welcomed);
    CHECK(t < 20);                                        // at once, not after the flood
    kit_free(k);
}

TEST(relay_sec_stranger_cannot_starve_a_player) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int t, i, before;
    uint8_t fake[1400];
    uint32_t token;
    size_t n = rt_mk_hello(NET_PROTO_VER, "Eve", "", 99);
    memcpy(fake, rt_dg, n);
    fake[4] = 0xAB;                                       // the same datagram with a made-up token
    CHECK(netlink_peek(fake, n, &token) == 0 && token == 0xAB && token != k->relay->slot[1].token);
    rt_send_craft(a, 1000001, 1, 60);
    kit_run(k, 200);
    for (t = 0; t < 100; t++) {                           // Ann's address: wrong tokens and token 0 in masses
        for (i = 0; i < 20; i++) relay_take(k->relay, 100, fake, n, k->now);
        for (i = 0; i < 20; i++) relay_take(k->relay, 100, rt_dg, n, k->now);
        kit_run(k, 10);
    }
    for (i = 0; i < 500; i++) relay_take(k->relay, 100, fake, n, k->now);
    CHECK(rl_allow_slot(&k->relay->slot[1], k->now) == 1);   // none of it was counted as hers
    CHECK(relay_players(k->relay) == 2);
    CHECK(strcmp(k->relay->slot[1].name, "Ann") == 0 && k->relay->slot[1].addr == 100);
    before = b->cnt[NM_CRAFT];
    rt_send_craft(a, 1000001, 2, 60);
    for (t = 0; t < 10; t++) {
        for (i = 0; i < 200; i++) relay_take(k->relay, 100, fake, n, k->now);
        kit_run(k, 10);
    }
    CHECK(b->cnt[NM_CRAFT] == before + 1);                // her craft still gets through at once
    kit_free(k);
}

static uint32_t fixed_rnd(void *u) { return ++*(uint32_t *)u * 0x01000193u; }

TEST(relay_sec_tokens_use_the_random_numbers) {
    uint32_t n1 = 0, n2 = 500, t1, t2, t3;
    Kit *k = kit_new("", 3), *q = kit_new("", 3), *z = kit_new("", 3);
    relay_set_random(k->relay, fixed_rnd, &n1);
    relay_set_random(q->relay, fixed_rnd, &n2);
    t1 = rl_new_token(k->relay, 1000);
    t2 = rl_new_token(q->relay, 1000);                    // same seed, time and count: other numbers, other token
    t3 = rl_new_token(z->relay, 1000);
    CHECK(t1 != 0 && t2 != 0 && t1 != t2 && t1 != t3 && n1 == 1);
    kit_free(k);
    kit_free(q);
    kit_free(z);
}

TEST(relay_sec_one_hello_per_datagram_and_bounded_log) {
    Kit *k = kit_new("", 3);
    NetLink *l = netlink_new();
    uint8_t b[64];
    NetW w;
    int i;
    for (i = 0; i < 8; i++) {                             // one person, eight times in one datagram
        nw_init(&w, b, sizeof b);
        nw_u16(&w, NET_PROTO_VER); nw_str(&w, "X", 11); nw_str(&w, "", 11); nw_u32(&w, 50); nw_u8(&w, 0);
        netlink_put(l, NM_HELLO, b, w.n, 0);
    }
    k->c[3].addr = 77;
    k->c[3].kit = k;

    netlink_flush(l, 10, 1, kit_out_cb, &k->c[3]);
    CHECK(k->sentCount == 1);                             // one answer: no reply bigger than the question
    CHECK(relay_players(k->relay) == 1);
    CHECK(k->relay->slot[1].clientId == 50);              // the first of them
    k->logLines = 0;
    for (i = 0; i < 5000; i++) rl_log(k->relay, "x");
    CHECK(k->logLines >= 20 && k->logLines <= 60);
    k->relay->now += 60000;
    k->logLines = 0;
    rl_log(k->relay, "again");
    CHECK(k->logLines == 2 && strcmp(k->lastLog, "again") == 0);   // "(n left out)" and the line
    netlink_free(l);
    kit_free(k);
}

TEST(relay_sec_alone_he_leaves_room_for_the_other) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b;
    uint32_t i;
    for (i = 1; i <= 24; i++) { rt_send_craft(a, 1000000 + i, 1, 60); kit_run(k, 60); }
    CHECK(relay_crafts(k->relay) == RL_OWN_MAX);
    b = rt_join(k, 200, "Bob", 22);
    for (i = 1; i <= 12; i++) { rt_send_craft(b, 2000000 + i, 1, 60); kit_run(k, 60); }
    CHECK(relay_crafts(k->relay) == RL_CRAFTS);
    rt_leave(k, b);                                       // Ann holds all 24 now, and can still update them
    CHECK(rl_owned(k->relay, 1) == RL_CRAFTS);
    rt_send_craft(a, 2000003, 9, 80);
    kit_run(k, 100);
    CHECK(rl_find_craft(k->relay, 2000003)->len == 80);
    kit_free(k);
}

TEST(relay_sec_hits_and_docking_are_checked) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    uint8_t m[64];
    size_t n;
    int i;
    rt_send_craft(a, 1000001, 1, 60);
    rt_send_craft(b, 2000001, 1, 60);
    rt_send_craft(b, 2000002, 1, 60);
    kit_run(k, 200);
#define SENT(type, len, from, to, want) do { int c0 = (to)->cnt[type]; kc_send(from, type, m, len, 1); kit_run(k, 100); \
        CHECK((to)->cnt[type] - c0 == (want)); } while (0)
    n = hit_bytes(m, 1000001, 2000001, 50.0f); SENT(NM_HIT, n, a, b, 1);
    SENT(NM_HIT, n - 1, a, b, 0);
    SENT(NM_HIT, n + 1, a, b, 0);
    n = hit_bytes(m, 1000009, 2000001, 50.0f); SENT(NM_HIT, n, a, b, 1);      // his hitter broke up just now
    n = hit_bytes(m, 5, 2000001, 50.0f); SENT(NM_HIT, n, a, b, 0);            // nobody's uid
    n = hit_bytes(m, 2000001, 2000001, 50.0f); SENT(NM_HIT, n, a, b, 0);
    n = hit_bytes(m, 2000001, 1000001, 50.0f); SENT(NM_HIT, n, a, b, 0);      // her own craft hit, in his name
    n = hit_bytes(m, 2000002, 2000001, 50.0f); SENT(NM_HIT, n, a, b, 0);      // his two, in his name
    n = hit_bytes(m, 1000001, 2000009, 50.0f); SENT(NM_HIT, n, a, b, 0);      // nothing there
    n = hit_bytes(m, 1000001, 2000001, NAN); SENT(NM_HIT, n, a, b, 0);
    n = hit_bytes(m, 1000001, 2000001, INFINITY); SENT(NM_HIT, n, a, b, 0);
    n = hit_bytes(m, 1000001, 2000001, -2.0e8f); SENT(NM_HIT, n, a, b, 0);
    n = dock_bytes(m, NM_DOCK_REQ, 1000001, 2000001); SENT(NM_DOCK_REQ, n, a, b, 1);
    SENT(NM_DOCK_REQ, n - 1, a, b, 0);
    SENT(NM_DOCK_REQ, n, b, a, 0);                        // A is not Bob's
    n = dock_bytes(m, NM_DOCK_REQ, 1000001, 2000003); SENT(NM_DOCK_REQ, n, a, b, 0);
    n = dock_bytes(m, NM_DOCK_OK, 1000001, 2000001); SENT(NM_DOCK_OK, n, b, a, 1);
    SENT(NM_DOCK_OK, n - 1, b, a, 0);
    SENT(NM_DOCK_OK, n, a, b, 0);                         // B is not Ann's
    n = dock_bytes(m, NM_UNDOCK, 1000001, 0); SENT(NM_UNDOCK, n, b, a, 1);
    SENT(NM_UNDOCK, n - 1, b, a, 0);
    SENT(NM_UNDOCK, n, a, b, 0);                          // her own craft: no need to ask
    CHECK(a->cnt[NM_HIT] == 0);                           // never echoed
    // flags: 16 from one seat, so the other has room
    for (i = 0; i < 40; i++) {
        NetW w;
        nw_init(&w, m, sizeof m);
        nw_u8(&w, 1); nw_f64(&w, 0.1 * i); nw_str(&w, "ab", 23);
        kc_send(a, NM_FLAG, m, w.n, 1);
        kit_run(k, 30);
    }
    CHECK(b->cnt[NM_FLAG] == RL_FLAGS_EACH);
    for (i = 3; i < RL_LABEL; i++) CHECK(k->relay->flag[0].label[i] == 0);    // no stray memory in the save
    kit_free(k);
#undef SENT
}

// Bob's answers are lost for a while (his queue fills up); afterwards he must know everything.
TEST(relay_sec_slow_client_loses_nothing) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    uint32_t i, v;
    int own = 0, gone = 0, flags = 0, scene = -1, m;
    uint32_t last[16] = { 0 };
    b->active = 0;                                        // deaf for 5 s: below the timeout
    for (v = 1; v <= 6; v++)
        for (i = 1; i <= 10; i++) { rt_send_craft(a, 1000000 + i, v, 3000); kit_run(k, 70); }
    rt_send_u32_u8(a, NM_GONE, 1000010, NET_GONE_DESTROYED);
    rt_send_u32_u8(a, NM_OWN, 1000002, 2);
    kit_run(k, 300);
    CHECK(k->relay->slot[2].connected);
    CHECK(k->relay->slot[2].lateCraft != 0);              // it really did fill up
    {
        uint8_t f[32];
        NetW w;
        nw_init(&w, f, sizeof f);
        nw_u8(&w, 2); nw_f64(&w, 0.5); nw_str(&w, "hi", 23);
        kc_send(a, NM_FLAG, f, w.n, 1);
    }
    kc_warp(a, 0, 0, 1e300, NET_SCENE_BUILD);             // Bob's player list changes too
    kit_run(k, 200);
    CHECK(k->relay->slot[2].lateFlag != 0 && k->relay->slot[2].latePlayers);
    b->active = 1;
    b->nlog = 0;
    for (m = 0; m < 400; m++) kit_run(k, 10);
    CHECK(k->relay->slot[2].connected && k->relay->slot[2].lateCraft == 0 && k->relay->slot[2].lateOwn == 0);
    CHECK(b->nlog <= KIT_LOG);
    for (m = 0; m < b->nlog; m++) {
        const KitMsg *q = &b->log[m];
        uint32_t u = kit_u32(q->d) - 1000000;
        if (q->type == NM_CRAFT && u < 16) last[u] = kit_u32(q->d + 4);
        if (q->type == NM_OWN && u == 2) { own++; CHECK(last[2] == 6); }      // the newest copy came first
        if (q->type == NM_GONE && u == 10) gone++;
        if (q->type == NM_FLAG) flags++;
        if (q->type == NM_PLAYERS && q->d[3] == 'A') scene = q->d[7];   // n, id, 3, "Ann", connected, scene
    }
    for (i = 1; i <= 9; i++) CHECK(last[i] == 6);
    CHECK(own == 1 && gone == 1);
    CHECK(flags == 1);
    CHECK_MSG(scene == NET_SCENE_BUILD, "scene %d", scene);
    kit_free(k);
}

TEST(relay_sec_keyboard_does_not_disconnect) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    kc_warp(a, 0, 0, 1e300, NET_SCENE_BUILD);
    kc_warp(b, 0, 0, 1e300, NET_SCENE_FLY);
    kit_run(k, 200);
    a->active = b->active = 0;
    kit_run(k, NET_TIMEOUT_MS + 1000);
    CHECK(k->relay->slot[1].connected == 1 && k->relay->slot[2].connected == 0);   // typing, gone
    kit_run(k, RL_IDLE_MS);
    CHECK(k->relay->slot[1].connected == 0);
    kit_free(k);
}
