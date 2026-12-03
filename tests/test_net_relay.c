// test_net_relay.c - the relay (source/net/net_relay*.c) driven by fake clients (server/net_kit.h).
// No sockets, no loss: this tests the rules (join, ownership, warp, crafts, save), the link layer
// has its own test (test_net_link.c). Join/limit tests: test_net_relay_join.c; save: test_net_relay_save.c.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

#ifdef NET_TEST_SIM          // tools/test.sh links the sim: the relay's warp table must equal the game's
extern const float world_warp_levels[];
extern const int world_warp_count;
#endif

static int level_ok(Kit *k, double stop) {       // the warp rule, recomputed
    int L = relay_warp_now(k->relay);
    double t = relay_time(k->relay);
    if (L == 0) return 1;
    return t + 0.1 * rl_warp_mult(L) <= stop;
}

TEST(relay_warp_table_matches_sim) {
#ifdef NET_TEST_SIM
    int i;
    CHECK(world_warp_count == RL_WARP_COUNT);
    for (i = 0; i < world_warp_count; i++) CHECK(rl_warp_mult(i) == (double)world_warp_levels[i]);
#else
    CHECK(rl_warp_mult(0) == 1.0 && rl_warp_mult(10) == 100000.0);
#endif
}

TEST(relay_warp_rule) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int i, bad = 0;
    CHECK(relay_warp_now(k->relay) == 0);
    kc_warp(a, 5, 255, 1e300, NET_SCENE_FLY);
    kc_warp(b, 7, 255, 1e300, NET_SCENE_FLY);
    kit_run(k, 100);
    CHECK(relay_warp_now(k->relay) == 5);                 // min of the wants of flying players
    kc_warp(a, 5, 255, 1e300, NET_SCENE_BUILD);           // Ann stops flying: her want no longer counts
    kit_run(k, 100);
    CHECK(relay_warp_now(k->relay) == 7);
    kc_warp(a, 9, 2, 1e300, NET_SCENE_BUILD);             // ...but her canLevel does
    kit_run(k, 100);
    CHECK(relay_warp_now(k->relay) == 2);
    kc_warp(a, 0, 255, 1e300, NET_SCENE_LOBBY);
    kc_warp(b, 0, 255, 1e300, NET_SCENE_BUILD);
    kit_run(k, 100);
    CHECK(relay_warp_now(k->relay) == 0);                 // nobody flying: 1x
    CHECK(a->warp == 0 && b->warp == 0);
    // stopAt: never past it, the level steps down as it comes near
    kc_warp(a, 10, 255, 1e300, NET_SCENE_FLY);
    kc_warp(b, 10, 255, relay_time(k->relay) + 30.0, NET_SCENE_FLY);
    kit_run(k, 100);
    for (i = 0; i < 400; i++) { kit_run(k, 10); if (!level_ok(k, relay_time(k->relay) + 1e9)) bad++; }
    {
        double stop = relay_time(k->relay) + 30.0;
        int maxL = 0;
        kc_warp(b, 10, 255, stop, NET_SCENE_FLY);
        kit_run(k, 50);
        for (i = 0; i < 600; i++) {
            kit_run(k, 10);
            if (!level_ok(k, stop)) bad++;
            if (relay_warp_now(k->relay) > maxL) maxL = relay_warp_now(k->relay);
        }
        CHECK(bad == 0);
        CHECK(maxL >= 4);                                 // it did warp
        CHECK(relay_warp_now(k->relay) <= 1);             // and has stepped down near the stop
        CHECK(relay_time(k->relay) >= stop - 0.2);         // it got there (warp only ever limits the level, 1x goes on)
    }
    kit_free(k);
}

TEST(relay_warp_speed_is_real) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11);
    double t0, dt;
    kc_warp(a, 4, 255, 1e300, NET_SCENE_FLY);              // level 4 = 10x
    kit_run(k, 100);
    t0 = relay_time(k->relay);
    kit_run(k, 1000);
    dt = relay_time(k->relay) - t0;
    CHECK_NEAR(dt, 10.0, 0.2);
    CHECK(a->warp == 4);
    kit_free(k);
}

TEST(relay_craft_rules) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int i, before;
    rt_send_craft(a, 1000001, 1, 100);
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 1 && b->cnt[NM_CRAFT] == 1);
    rt_send_craft(b, 1000001, 2, 100);                       // Bob may not write Ann's craft
    kit_run(k, 200);
    CHECK(b->cnt[NM_CRAFT] == 1 && a->cnt[NM_CRAFT] == 0);
    rt_send_craft(b, 5000001, 1, 100);                       // not in anybody's range
    rt_send_craft(b, 1000050, 1, 100);                       // in Ann's range, Bob is not Ann
    rt_send_craft(a, 2000001, 1, 100);
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 1);
    rt_send_craft(b, 2000001, 1, 5);                         // too short to be a craft
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 1);
    rt_send_craft(b, 2000001, 1, 150);                       // fine
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 2 && a->cnt[NM_CRAFT] == 1);
    rt_send_craft(a, 1000001, 2, 120);                       // update of an own craft: still 2 stored, passed on
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 2 && b->cnt[NM_CRAFT] == 2);
    rt_send_craft(a, 1000099, 1, NET_MSG_MAX);               // the biggest message fits
    kit_run(k, 1500);
    CHECK(relay_crafts(k->relay) == 3);
    CHECK(kc_last(b, NM_CRAFT) && kc_last(b, NM_CRAFT)->len == NET_MSG_MAX);
    CHECK(kc_last(b, NM_CRAFT) && kit_u32(kc_last(b, NM_CRAFT)->d) == 1000099u);
    for (i = 0; i < 30; i++) rt_send_craft(a, 1000200u + (uint32_t)i, 1, 64);   // max 12 per owner
    kit_run(k, 1500);
    CHECK(relay_crafts(k->relay) == 12 + 1);              // Ann 12, Bob 1
    before = relay_crafts(k->relay);
    for (i = 0; i < 30; i++) rt_send_craft(b, 2000200u + (uint32_t)i, 1, 64);
    kit_run(k, 1500);
    CHECK(relay_crafts(k->relay) == before + 11);         // Bob up to 12
    {
        int a0 = a->cnt[NM_OWN], b0 = b->cnt[NM_OWN];
        rt_send_u32_u8(a, NM_OWN, 1000001, 2);               // Bob already has 12: refused
        kit_run(k, 200);
        CHECK(a->cnt[NM_OWN] == a0 && b->cnt[NM_OWN] == b0);
    }
    kit_free(k);
}

TEST(relay_pose_event_gone_owner_only) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    uint8_t pose[20] = { 0 }, ev[20] = { 0 };
    rt_send_craft(a, 1000001, 1, 100);
    kit_run(k, 200);
    pose[0] = (uint8_t)(1000001 & 255); pose[1] = (uint8_t)(1000001 >> 8); pose[2] = (uint8_t)(1000001 >> 16);
    ev[1] = pose[0]; ev[2] = pose[1]; ev[3] = pose[2];
    kc_send(b, NM_POSE, pose, 20, 0);                     // not the owner
    kc_send(b, NM_EVENT, ev, 20, 0);
    kit_run(k, 100);
    CHECK(a->cnt[NM_POSE] == 0 && a->cnt[NM_EVENT] == 0);
    kc_send(a, NM_POSE, pose, 20, 0);
    kc_send(a, NM_EVENT, ev, 20, 0);
    kit_run(k, 100);
    CHECK(b->cnt[NM_POSE] == 1 && b->cnt[NM_EVENT] == 1);
    rt_send_u32_u8(b, NM_GONE, 1000001, NET_GONE_DESTROYED);   // not the owner
    kit_run(k, 100);
    CHECK(relay_crafts(k->relay) == 1 && a->cnt[NM_GONE] == 0);
    rt_send_u32_u8(a, NM_GONE, 1000001, NET_GONE_DESTROYED);
    kit_run(k, 100);
    CHECK(relay_crafts(k->relay) == 0 && b->cnt[NM_GONE] == 1);
    kit_free(k);
}

TEST(relay_ownership_handover) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int a0, b0;
    rt_send_craft(a, 1000001, 1, 100);
    kit_run(k, 200);
    rt_send_u32_u8(b, NM_OWN, 1000001, 2);                   // Bob is not the owner: refused
    rt_send_u32_u8(b, NM_OWN, 1000001, 1);                   // not even to the real owner
    kit_run(k, 100);
    CHECK(a->cnt[NM_OWN] == 0);
    rt_send_u32_u8(a, NM_OWN, 1000001, 3);                   // nobody sits there
    rt_send_u32_u8(a, NM_OWN, 1000001, 5);                   // no such seat
    rt_send_u32_u8(a, NM_OWN, 1000001, 1);                   // to herself
    rt_send_u32_u8(a, NM_OWN, 1000777, 2);                   // not a craft
    kit_run(k, 100);
    CHECK(a->cnt[NM_OWN] == 0);
    a0 = a->cnt[NM_OWN]; b0 = b->cnt[NM_OWN];
    rt_send_u32_u8(a, NM_OWN, 1000001, 2);                   // a real hand over
    kit_run(k, 100);
    CHECK(a->cnt[NM_OWN] == a0 + 1 && b->cnt[NM_OWN] == b0 + 1);
    rt_send_u32_u8(a, NM_GONE, 1000001, NET_GONE_DESTROYED); // Ann no longer owns it
    kit_run(k, 100);
    CHECK(relay_crafts(k->relay) == 1);
    rt_send_craft(b, 1000001, 3, 100);                       // Bob now may write it
    kit_run(k, 100);
    CHECK(a->cnt[NM_CRAFT] == 1);
    rt_leave(k, a);
    a = rt_join(k, 100, "Ann", 11);                          // a hand over is not "taken while away": stays Bob's
    CHECK(relay_crafts(k->relay) == 1);
    {
        int own = b->cnt[NM_OWN];
        kit_run(k, 100);
        CHECK(b->cnt[NM_OWN] == own);
    }
    kit_free(k);
}

TEST(relay_leave_adopt_and_frozen) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    double t;
    int own;
    rt_send_craft(a, 1000001, 1, 100);
    rt_send_craft(b, 2000001, 1, 100);
    kit_run(k, 300);
    rt_leave(k, a);
    rt_leave(k, b);                                          // both gone
    CHECK(relay_players(k->relay) == 0 && relay_crafts(k->relay) == 2);
    t = relay_time(k->relay);
    kit_run(k, 2000);
    CHECK(relay_time(k->relay) == t);                     // frozen
    a = rt_join(k, 100, "Ann", 11);                          // Ann first: gets both back (Bob's wait with her)
    CHECK(a->cnt[NM_CRAFT] == 2);
    own = a->cnt[NM_OWN];
    b = rt_join(k, 200, "Bob", 22);
    kit_run(k, 300);
    CHECK(b->cnt[NM_CRAFT] == 2);
    CHECK(a->cnt[NM_OWN] == own + 1);                     // Bob's craft returned to Bob
    kit_free(k);
}

TEST(relay_timeout_hands_over) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int own;
    const KitMsg *pm;
    rt_send_craft(a, 1000001, 1, 100);
    kit_run(k, 300);
    kc_warp(a, 0, 0, 1e300, NET_SCENE_FLY);
    kit_run(k, 100);
    own = b->cnt[NM_OWN];
    a->active = 0;                                        // Ann's console dies, no BYE
    kit_run(k, NET_TIMEOUT_MS - 2000);
    CHECK(relay_players(k->relay) == 2);
    kit_run(k, 3000);
    CHECK(relay_players(k->relay) == 1);
    CHECK(b->cnt[NM_OWN] == own + 1);
    pm = kc_last(b, NM_PLAYERS);
    CHECK(pm != NULL);
    if (pm) {
        NetR rd;
        char nm[NET_NAME_LEN];
        int n, i, found = 0;
        nr_init(&rd, pm->d, pm->len);
        n = nr_u8(&rd);
        for (i = 0; i < n; i++) {
            int id = nr_u8(&rd), con;
            nr_str(&rd, nm, sizeof nm);
            con = nr_u8(&rd);
            nr_u8(&rd);
            if (id == 1) { found = 1; CHECK(con == 0); }
        }
        CHECK(found);
    }
    kit_free(k);
}

TEST(relay_flags_and_forwards) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22), *c;
    uint8_t buf[64];
    NetW w;
    int i;
    for (i = 0; i < 40; i++) {
        nw_init(&w, buf, sizeof buf);
        nw_u8(&w, (uint8_t)(i % 3)); nw_f64(&w, 0.1 * i); nw_str(&w, "base", 23);
        kc_send(a, NM_FLAG, buf, w.n, 1);
        kit_run(k, 30);
    }
    kit_run(k, 300);
    CHECK(b->cnt[NM_FLAG] == RL_FLAGS_EACH);              // each seat's share
    rt_leave(k, b);
    c = rt_join(k, 300, "Cy", 33);                           // takes Bob's seat; gets all stored flags
    CHECK(c->cnt[NM_FLAG] == RL_FLAGS_EACH);
    kit_free(k);
}

TEST(relay_ignores_traffic_from_strangers) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11);
    uint8_t dg[64];
    size_t n = rt_mk_hello(NET_PROTO_VER, "Bob", "", 2);
    uint32_t tok = netlink_token(a->link);
    rt_send_craft(a, 1000001, 1, 50);
    kit_run(k, 200);
    memcpy(dg, rt_dg, n < sizeof dg ? n : sizeof dg);
    // a datagram with Ann's token from another address, and one with a wrong token from Ann's
    {
        uint8_t fake[24];
        memset(fake, 0, sizeof fake);
        fake[0] = 0x54; fake[1] = 0x53; fake[2] = NET_WIRE_VER;
        fake[4] = (uint8_t)tok; fake[5] = (uint8_t)(tok >> 8); fake[6] = (uint8_t)(tok >> 16); fake[7] = (uint8_t)(tok >> 24);
        fake[8] = 77; fake[10] = 1;
        relay_take(k->relay, 999, fake, 16, k->now);
        fake[4] ^= 1;
        relay_take(k->relay, 100, fake, 16, k->now);
    }
    CHECK(relay_players(k->relay) == 1 && relay_crafts(k->relay) == 1);
    kit_free(k);
}
