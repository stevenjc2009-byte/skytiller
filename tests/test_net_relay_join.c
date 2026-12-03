// test_net_relay_join.c - relay: join, refusals, tokens, flood and rate limits, clock, ping.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

TEST(relay_join_basic) {
    Kit *k = kit_new("", 7);
    KitClient *a, *b;
    const KitMsg *pm;
    CHECK(k != NULL);
    if (!k) return;
    a = rt_join(k, 100, "Ann", 11);
    b = rt_join(k, 200, "Bob", 22);
    CHECK(a->welcomed && a->player == 1);
    CHECK(b->welcomed && b->player == 2);
    CHECK(netlink_token(a->link) != 0 && netlink_token(b->link) != 0);
    CHECK(netlink_token(a->link) != netlink_token(b->link));
    CHECK(relay_players(k->relay) == 2);
    CHECK(a->pad != b->pad);
    pm = kc_last(a, NM_PLAYERS);
    CHECK(pm && pm->d[0] == 2);
    CHECK(kc_last(b, NM_PLAYERS) != NULL);
    kit_free(k);
}

TEST(relay_refuse_variants) {
    Kit *k = kit_new("ABC", 7);
    KitClient *a, *b, *c, *d;
    const KitMsg *m;
    a = kit_client(k, 100, "Ann", 1);
    kc_hello_with(a, NET_PROTO_VER + 1, "ABC", 0);
    kit_run(k, 300);
    CHECK(a->refused == NET_REFUSE_VERSION && !a->welcomed);
    m = kc_last(a, NM_REFUSE);
    CHECK(m && m->len == 2 && m->d[1] == NET_PROTO_VER);          // tells which number it has
    b = kit_client(k, 101, "Bob", 2);
    kc_hello(b, "WRONG");
    kit_run(k, 300);
    CHECK(b->refused == NET_REFUSE_CODE && !b->welcomed);
    c = kit_client(k, 102, "Cy", 3);
    kc_hello(c, "");
    kit_run(k, 300);
    CHECK(c->refused == NET_REFUSE_CODE);                         // empty code is wrong when one is set
    CHECK(relay_players(k->relay) == 0);
    a->active = b->active = c->active = 0;
    a = kit_client(k, 110, "A", 10); kc_hello(a, "ABC"); kit_run(k, 300);
    b = kit_client(k, 111, "B", 11); kc_hello(b, "ABC"); kit_run(k, 300);
    c = kit_client(k, 112, "C", 12); kc_hello(c, "ABC"); kit_run(k, 300);
    d = kit_client(k, 113, "D", 13); kc_hello(d, "ABC"); kit_run(k, 300);
    CHECK(a->welcomed && b->welcomed && c->welcomed && d->welcomed);
    CHECK(a->pad != b->pad && a->pad != c->pad && a->pad != d->pad && b->pad != c->pad && b->pad != d->pad && c->pad != d->pad);
    CHECK(relay_players(k->relay) == 4);
    c = kit_client(k, 114, "E", 14); kc_hello(c, "ABC"); kit_run(k, 300);
    CHECK(c->refused == NET_REFUSE_FULL && !c->welcomed);         // the fifth
    CHECK(relay_players(k->relay) == 4);
    kit_free(k);
}

static uint32_t r_slot_token(Kit *k, int id) { return k->relay->slot[id].token; }

TEST(relay_repeated_hello_and_lost_welcome) {
    Kit *k = kit_new("", 9);
    KitClient *a = kit_client(k, 100, "Ann", 11);
    int i;
    k->dropAll = 1;                                   // the first WELCOME never arrives
    kc_hello(a, "");
    kit_run(k, 600);
    k->dropAll = 0;
    kit_run(k, 1500);                                 // the client resends its HELLO, the relay answers again at once
    CHECK(a->welcomed && a->player == 1);
    kit_run(k, 2500);
    CHECK(relay_players(k->relay) == 1);
    {
        uint32_t tok = netlink_token(a->link);
        for (i = 0; i < 3; i++) { kc_hello(a, ""); kit_run(k, 300); }   // 3 more HELLOs, still one player
        CHECK(relay_players(k->relay) == 1);
        CHECK(netlink_token(a->link) == tok);         // a duplicate HELLO did not start a new session
        {                                             // a raw token-0 HELLO from the same address soon after joining
            uint32_t slotTok = r_slot_token(k, a->player);
            netlink_reset(a->link, 0, k->now);          // a client that restarted: fresh link, token 0
            kc_hello(a, "");
            kit_run(k, 300);
            CHECK(r_slot_token(k, a->player) == slotTok);
            netlink_reset(a->link, tok, k->now);
        }
    }
    CHECK(a->player == 1);
    kit_free(k);
}

TEST(relay_rejoin_keeps_seat_and_crafts) {
    Kit *k = kit_new("", 5);
    KitClient *a, *b, *a2;
    int ownBefore;
    a = rt_join(k, 100, "Ann", 11);
    b = rt_join(k, 200, "Bob", 22);
    rt_send_craft(a, 1000001, 1, 300);
    rt_send_craft(a, 1000002, 1, 200);
    kit_run(k, 300);
    CHECK(relay_crafts(k->relay) == 2);
    CHECK(b->cnt[NM_CRAFT] == 2);
    ownBefore = b->cnt[NM_OWN];
    rt_leave(k, a);
    CHECK(relay_players(k->relay) == 1);
    CHECK(b->cnt[NM_OWN] == ownBefore + 2);           // both crafts now Bob's while Ann is away
    a2 = rt_join(k, 300, "Ann", 11);                     // new address, same identity
    CHECK(a2->welcomed && a2->player == 1);
    CHECK(relay_crafts(k->relay) == 2);
    CHECK(a2->cnt[NM_CRAFT] == 2);
    CHECK(b->cnt[NM_OWN] == ownBefore + 4);           // handed back to Ann
    kit_free(k);
}

TEST(relay_stale_address_replace) {
    Kit *k = kit_new("", 5);
    KitClient *a, *a2, *imp;
    a = rt_join(k, 100, "Ann", 11);
    CHECK(a->player == 1);
    imp = kit_client(k, 150, "Ann", 99);              // same name, wrong clientId
    kc_hello(imp, "");
    kit_run(k, 400);
    CHECK(imp->welcomed && imp->player == 2);         // a different person: second seat, Ann not replaced
    CHECK(relay_players(k->relay) == 2);
    imp->active = 0;
    rt_leave(k, k->c);                                   // (frees the client slot of client 0 too)
    kit_free(k);
    k = kit_new("", 5);
    a = rt_join(k, 100, "Ann", 11);
    kit_run(k, 3000);                                 // Ann is quiet (keep-alives only), HELLO is no duplicate now
    a2 = kit_client(k, 300, "Ann", 11);               // the same client from a new address
    kc_hello(a2, "");
    kit_run(k, 500);
    CHECK(a2->welcomed && a2->player == 1);
    CHECK(relay_players(k->relay) == 1);
    CHECK(netlink_token(a2->link) != netlink_token(a->link));
    kit_free(k);
}

// the next token is never one a connected player holds (forced: the mixer is replayed to the same value)
TEST(relay_token_avoids_connected_players) {
    Kit *k = kit_new("", 5);
    NetRelay *r = k->relay;
    uint32_t x, y;
    x = rl_new_token(r, 1000);
    r->counter--;
    r->slot[1].connected = 1; r->slot[1].token = x;
    y = rl_new_token(r, 1000);
    CHECK(y != x && y != 0);
    r->slot[1].connected = 0;
    kit_free(k);
}

TEST(relay_token_never_zero_and_changes) {
    int seeds[4] = { 0, 1, -1, 12345 }, s, i;
    for (s = 0; s < 4; s++) {
        Kit *k = kit_new("", (uint32_t)seeds[s]);
        uint32_t prev = 0;
        int zero = 0, same = 0;
        for (i = 0; i < 60; i++) {
            KitClient *c = kit_client(k, 100 + (uint64_t)i, "Ann", 11);
            uint32_t t;
            kc_hello(c, "");
            kit_run(k, 1500);
            t = netlink_token(c->link);
            if (t == 0) zero++;
            if (t == prev) same++;
            prev = t;
            rt_leave(k, c);
            kit_run(k, 1200);
        }
        CHECK(zero == 0);
        CHECK(same == 0);
        kit_free(k);
    }
}

TEST(relay_reply_never_over_3x_request) {
    Kit *k = kit_new("ABC", 3);
    size_t n;
    uint32_t b0;
    uint64_t addr = 900;
    n = rt_mk_hello(NET_PROTO_VER, "Ann", "ABC", 1);        // good
    b0 = k->sentBytes;
    relay_take(k->relay, addr++, rt_dg, n, k->now);
    CHECK(k->sentBytes - b0 <= 3 * n && k->sentBytes > b0);
    n = rt_mk_hello(NET_PROTO_VER + 1, "Bob", "ABC", 2);    // bad version
    b0 = k->sentBytes;
    relay_take(k->relay, addr++, rt_dg, n, k->now + 1000);
    CHECK(k->sentBytes - b0 <= 3 * n && k->sentBytes > b0);
    n = rt_mk_hello(NET_PROTO_VER, "Cy", "NOPE", 3);        // bad code
    b0 = k->sentBytes;
    relay_take(k->relay, addr++, rt_dg, n, k->now + 2000);
    CHECK(k->sentBytes - b0 <= 3 * n && k->sentBytes > b0);
    n = rt_mk_hello(NET_PROTO_VER, "Dee", "ABC", 4);        // the other seats
    relay_take(k->relay, addr++, rt_dg, n, k->now + 3000);
    n = rt_mk_hello(NET_PROTO_VER, "Dan", "ABC", 6);
    relay_take(k->relay, addr++, rt_dg, n, k->now + 3300);
    n = rt_mk_hello(NET_PROTO_VER, "Dot", "ABC", 7);
    relay_take(k->relay, addr++, rt_dg, n, k->now + 3600);
    CHECK(relay_players(k->relay) == 4);
    n = rt_mk_hello(NET_PROTO_VER, "Eve", "ABC", 5);        // full
    b0 = k->sentBytes;
    relay_take(k->relay, addr++, rt_dg, n, k->now + 4000);
    CHECK(k->sentBytes - b0 <= 3 * n && k->sentBytes > b0);
    kit_free(k);
}

TEST(relay_flood_is_cheap) {
    Kit *k = kit_new("ABC", 3);
    size_t n = rt_mk_hello(NET_PROTO_VER, "Ann", "ABC", 1);
    int i;
    for (i = 0; i < 20000; i++) relay_take(k->relay, 1000 + (uint64_t)(i % 5000), rt_dg, n, 5000);   // 20000 HELLOs, 1 ms
    CHECK(k->sentCount <= 400);
    CHECK(relay_players(k->relay) <= NET_PLAYERS);
    CHECK(k->logLines < 20);
    for (i = 0; i < 20000; i++) {                          // garbage from many places
        uint8_t junk[64];
        size_t j, m = 1 + rt_rnd() % 63;
        for (j = 0; j < m; j++) junk[j] = (uint8_t)rt_rnd();
        relay_take(k->relay, 7000 + rt_rnd() % 100, junk, m, 5000);
    }
    CHECK(k->sentCount <= 400);
    {
        uint32_t before = k->sentCount;
        uint8_t big[NET_MTU + 50];
        memset(big, 0x53, sizeof big);
        relay_take(k->relay, 8000, big, sizeof big, 9000);   // over the MTU: dropped
        relay_take(k->relay, 8000, big, 0, 9000);
        CHECK(k->sentCount == before);
    }
    kit_free(k);
}

TEST(relay_rate_table) {
    Kit *k = kit_new("", 3);
    int i, ok = 0;
    for (i = 0; i < 100; i++) ok += rl_allow(k->relay, 5, 1000);
    CHECK(ok >= 1 && ok <= 8);                            // unknown address: small burst, then no
    ok = 0;
    for (i = 0; i < 1000; i++) ok += rl_allow_slot(&k->relay->slot[1], 1000);
    CHECK(ok >= 100 && ok <= 300);                        // a player: generous but bounded
    CHECK(rl_allow(k->relay, 5, 6000) == 1);           // refilled later
    kit_free(k);
}

TEST(relay_clock_runs_only_with_players) {
    Kit *k = kit_new("", 3);
    KitClient *a;
    double t0, t1;
    kit_run(k, 2000);
    CHECK(relay_time(k->relay) == 0.0);
    a = rt_join(k, 100, "Ann", 11);
    t0 = relay_time(k->relay);
    kit_run(k, 2000);
    t1 = relay_time(k->relay);
    CHECK_NEAR(t1 - t0, 2.0, 0.02);
    {
        int c0 = a->cnt[NM_CLOCK];
        kit_run(k, 2000);
        CHECK(a->cnt[NM_CLOCK] - c0 >= 18 && a->cnt[NM_CLOCK] - c0 <= 22);       // 10 / s
    }
    CHECK_NEAR(a->wtime, relay_time(k->relay), 0.2);
    rt_leave(k, a);
    t0 = relay_time(k->relay);
    kit_run(k, 3000);
    CHECK(relay_time(k->relay) == t0);
    kit_free(k);
}

TEST(relay_ping_pong) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11);
    uint8_t b[4] = { 0x78, 0x56, 0x34, 0x12 };
    const KitMsg *m;
    kc_send(a, NM_PING, b, 4, 0);
    kit_run(k, 100);
    m = kc_last(a, NM_PONG);
    CHECK(m && m->len == 16 && kit_u32(m->d) == 0x12345678u);
    kit_free(k);
}
