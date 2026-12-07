// test_net_four.c - the relay with four players: shares of the craft list, the clock's "who wants what",
// quick messages, and that a message for one player goes to that one only.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

static void four(Kit *k, KitClient **c, int n) {
    static const char *const name[4] = { "Ann", "Bob", "Cy", "Dee" };
    int i;
    for (i = 0; i < n; i++) {
        c[i] = rt_join(k, 100u + (uint64_t)i, name[i], 11u + (uint32_t)i);
        CHECK(c[i]->welcomed && c[i]->player == i + 1);
    }
}

static void fill(Kit *k, KitClient *c, int n) {
    int i;
    for (i = 1; i <= n; i++) { rt_send_craft(c, (uint32_t)c->player * 1000000u + (uint32_t)i, 1, 60); kit_run(k, 60); }
}

TEST(net_four_shares_of_the_craft_list) {
    static const int share[5] = { 0, 12, 12, 8, 6 };
    int n, i;
    for (n = 1; n <= 4; n++) {
        Kit *k = kit_new("", 3);
        KitClient *c[4];
        four(k, c, n);
        for (i = 0; i < n; i++) {
            fill(k, c[i], 14);
            CHECK_MSG(rl_owned(k->relay, i + 1) == share[n], "%d players: %d has %d crafts", n, i + 1, rl_owned(k->relay, i + 1));
        }
        kit_free(k);
    }
}

// Crafts looked after for one who left do not use up a player's own share; they go back when he returns.
TEST(net_four_leaver_takes_nobodys_share) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    int i, own;
    four(k, c, 4);
    for (i = 0; i < 3; i++) fill(k, c[i], 4);
    fill(k, c[3], 6);
    rt_leave(k, c[3]);
    CHECK(rl_owned(k->relay, 4) == 0 && relay_crafts(k->relay) == 18);
    for (i = 0, own = 0; i < 3; i++) if (rl_owned(k->relay, i + 1) > 4) own = i;
    CHECK(rl_owned(k->relay, own + 1) == 10);
    fill(k, c[own], 14);                                       // three are here: 8 of his own
    CHECK_MSG(rl_owned(k->relay, own + 1) == 14, "%d", rl_owned(k->relay, own + 1));
    c[3] = rt_join(k, 103, "Dee", 14);
    CHECK(c[3]->player == 4 && rl_owned(k->relay, 4) == 6 && rl_owned(k->relay, own + 1) == 8);
    kit_free(k);
}

TEST(net_four_any_order_of_leaving_and_coming_back) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    static const char *const name[4] = { "Ann", "Bob", "Cy", "Dee" };
    int i, t, bad = 0, pads;
    four(k, c, 4);
    for (i = 0; i < 4; i++) fill(k, c[i], 3);
    for (t = 0; t < 60; t++) {
        i = (int)(rt_rnd() % 4u);
        if (c[i]->active) rt_leave(k, c[i]);
        else {
            c[i] = rt_join(k, 100u + (uint64_t)i, name[i], 11u + (uint32_t)i);
            bad += c[i]->player != i + 1 || rl_owned(k->relay, i + 1) < 3;
        }
        bad += relay_crafts(k->relay) != 12;
        for (i = 0, pads = 0; i < RL_CRAFTS; i++)            // while somebody is here, what there is belongs to one who is
            if (k->relay->craft[i].data && relay_players(k->relay)) pads += !k->relay->slot[k->relay->craft[i].owner].connected;
        bad += pads;
    }
    CHECK_MSG(bad == 0, "%d", bad);
    kit_free(k);
}

// A ship cannot be given to somebody who is not there, nor by somebody who does not own it.
TEST(net_four_give_only_to_who_is_there) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    uint8_t b[5] = { 0 };
    uint32_t uid = 1000001u;
    int to, i;
    four(k, c, 3);
    fill(k, c[0], 1);
    rt_leave(k, c[2]);
    for (i = 0; i < 4; i++) b[i] = (uint8_t)(uid >> (8 * i));
    for (to = 0; to < 256; to++) {
        if (to == 2) continue;                                 // 1 himself, 3 left, 4 never came, the rest is nobody
        b[4] = (uint8_t)to;
        kc_send(c[0], NM_OWN, b, 5, 1);
        kit_run(k, 60);
        CHECK_MSG(rl_owner_of(k->relay, uid) == 1, "given to %d", to);
    }
    b[4] = 2;
    kc_send(c[0], NM_OWN, b, 5, 1);
    kit_run(k, 200);
    CHECK(rl_owner_of(k->relay, uid) == 2);
    b[4] = 1;
    kc_send(c[0], NM_OWN, b, 5, 1);                            // not his to give any more
    kit_run(k, 200);
    CHECK(rl_owner_of(k->relay, uid) == 2);
    kit_free(k);
}

// The clock tells what each wants and who holds it down.
TEST(net_four_clock_tells_who_holds_the_warp) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const KitMsg *m;
    four(k, c, 4);
    kc_warp(c[0], 5, 255, 1e300, NET_SCENE_FLY);
    kc_warp(c[1], 3, 255, 1e300, NET_SCENE_FLY);
    kc_warp(c[2], 9, 255, 1e300, NET_SCENE_FLY);
    kc_warp(c[3], 0, 255, 1e300, NET_SCENE_BUILD);             // not flying: he does not slow the others
    kit_run(k, 300);
    m = kc_last(c[3], NM_CLOCK);
    CHECK(m && m->len == 14 + NET_PLAYERS);
    CHECK(m && m->d[12] == 3 && m->d[13] == 2);                // the slowest choice wins, and it is Bob's
    CHECK(m && m->d[14] == 5 && m->d[15] == 3 && m->d[16] == 9 && m->d[17] == 255);
    kc_warp(c[1], 3, 255, 1e300, NET_SCENE_RIDE);              // a passenger does not hold it either
    kit_run(k, 300);
    m = kc_last(c[3], NM_CLOCK);
    CHECK(m && m->d[12] == 5 && m->d[13] == 1 && m->d[15] == 255);
    kc_warp(c[2], 200, 255, 1e300, NET_SCENE_FLY);             // nonsense is cut to the table
    kc_warp(c[3], 0, 2, 1e300, NET_SCENE_BUILD);               // not able to: that does hold it
    kit_run(k, 300);
    m = kc_last(c[0], NM_CLOCK);
    CHECK(m && m->d[16] == RL_WARP_COUNT - 1 && m->d[12] == 2 && m->d[13] == 4);
    rt_leave(k, c[3]);
    kit_run(k, 300);
    m = kc_last(c[0], NM_CLOCK);
    CHECK(m && m->d[12] == 5 && m->d[17] == 255);
    kit_free(k);
}

// A message is said by the one who sent it, to all the others, at most 3 at once and one a second.
TEST(net_four_say) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const KitMsg *m;
    uint8_t b[3] = { NET_SAY_READY, 0, 0 };
    int i;
    four(k, c, 4);
    kc_send(c[1], NM_SAY, b, 1, 1);
    kit_run(k, 100);
    for (i = 0; i < 4; i++) CHECK(c[i]->cnt[NM_SAY] == (i != 1));
    m = kc_last(c[3], NM_SAY);
    CHECK(m && m->len == 2 && m->d[0] == 2 && m->d[1] == NET_SAY_READY);
    kit_run(k, 5000);
    b[0] = NET_SAY_COUNT;                                      // no such message, wrong lengths
    kc_send(c[1], NM_SAY, b, 1, 1);
    b[0] = 255;
    kc_send(c[1], NM_SAY, b, 1, 1);
    b[0] = 0;
    kc_send(c[1], NM_SAY, b, 0, 1);
    kc_send(c[1], NM_SAY, b, 2, 1);
    kit_run(k, 300);
    CHECK(c[0]->cnt[NM_SAY] == 1);
    for (i = 0; i < 100; i++) { kc_send(c[1], NM_SAY, b, 1, 1); kit_run(k, 100); }     // ten seconds of hammering
    CHECK_MSG(c[0]->cnt[NM_SAY] >= 10 && c[0]->cnt[NM_SAY] <= 15, "%d came through", c[0]->cnt[NM_SAY] - 1);
    i = c[0]->cnt[NM_SAY];
    kc_send(c[2], NM_SAY, b, 1, 1);                            // one who hammers does not silence another
    kit_run(k, 200);
    CHECK(c[0]->cnt[NM_SAY] == i + 1);
    kit_free(k);
}

static size_t hit(uint8_t *b, uint32_t from, uint32_t to) {
    NetW w;
    nw_init(&w, b, 64);
    nw_u32(&w, from); nw_u32(&w, to); nw_u16(&w, 1); nw_u16(&w, 2);
    nw_f32(&w, 9.0f); nw_f32(&w, 1.0f); nw_f32(&w, 0.5f); nw_f32(&w, 0.5f); nw_f32(&w, 1.0f); nw_f32(&w, 0.0f);
    nw_f32(&w, 1000.0f); nw_f64(&w, 5.0);
    return w.n;
}

static size_t dock(uint8_t *b, uint8_t type, uint32_t a, uint32_t c) {
    NetW w;
    nw_init(&w, b, 64);
    nw_u32(&w, a); nw_u16(&w, 1);
    if (type == NM_UNDOCK) return w.n;
    nw_u32(&w, c); nw_u16(&w, 2);
    if (type == NM_DOCK_OK) nw_u32(&w, 7);
    return w.n;
}

// Crash and docking messages reach the one they are for, and nobody else.
TEST(net_four_for_one_player_only) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    uint8_t m[64];
    int a, b, i, bad = 0;
    four(k, c, 4);
    for (i = 0; i < 4; i++) fill(k, c[i], 1);
    for (a = 1; a <= 4; a++)
        for (b = 1; b <= 4; b++) {
            static const uint8_t type[4] = { NM_HIT, NM_DOCK_REQ, NM_DOCK_OK, NM_UNDOCK };
            uint32_t ua = (uint32_t)a * 1000000u + 1, ub = (uint32_t)b * 1000000u + 1;
            int t;
            if (a == b) continue;
            for (t = 0; t < 4; t++) {
                int was[4];
                size_t n = t == 0 ? hit(m, ua, ub) : t == 2 ? dock(m, NM_DOCK_OK, ub, ua)
                         : t == 1 ? dock(m, NM_DOCK_REQ, ua, ub) : dock(m, NM_UNDOCK, ub, 0);
                for (i = 0; i < 4; i++) was[i] = c[i]->cnt[type[t]];
                kc_send(c[a - 1], type[t], m, n, 1);
                kit_run(k, 100);
                for (i = 0; i < 4; i++) bad += c[i]->cnt[type[t]] - was[i] != (i == b - 1);
                if (t == 3) {                                  // and who asks is told by the relay, not by the sender
                    const KitMsg *q = kc_last(c[b - 1], NM_UNDOCK);
                    bad += !q || q->len != 7 || q->d[6] != a;
                }
            }
        }
    CHECK_MSG(bad == 0, "%d", bad);
    for (i = 0; i < 4; i++) {                                  // a third player can not speak for two others
        size_t n = dock(m, NM_DOCK_REQ, 1000001, 2000001);
        int was = c[1]->cnt[NM_DOCK_REQ];
        if (i == 0) continue;
        kc_send(c[i], NM_DOCK_REQ, m, n, 1);
        kit_run(k, 100);
        CHECK(c[1]->cnt[NM_DOCK_REQ] == was);
    }
    kit_free(k);
}

// Two versions of the game refuse each other in a way both understand.
TEST(net_four_versions_refuse_each_other) {
    int v;
    for (v = 0; v < 6; v++) {      // 3: a 0.3.x game, refused by this relay with an answer it understands
        static const uint16_t ver[6] = { 0, 1, 3, NET_PROTO_VER, NET_PROTO_VER + 1, 65535 };
        Kit *k = kit_new("", 3);
        KitClient *c = kit_client(k, 100, "Ann", 11);
        const KitMsg *m;
        kc_hello_with(c, ver[v], "", 0);
        kit_run(k, 400);
        m = kc_last(c, NM_REFUSE);
        if (ver[v] == NET_PROTO_VER) CHECK(c->welcomed && !m);
        else CHECK(!c->welcomed && m && m->len == 2 && m->d[0] == NET_REFUSE_VERSION && m->d[1] == NET_PROTO_VER);
        CHECK(relay_players(k->relay) == (ver[v] == NET_PROTO_VER));
        kit_free(k);
    }
    CHECK(NET_PROTO_VER == 4 && NET_WIRE_VER == 1);            // the first byte an old game looks at has not changed
}

// Random bytes in the messages of this protocol: the relay stands, and its race and crafts stay sane.
TEST(net_four_fuzz_relay) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    static const uint8_t type[8] = { NM_SAY, NM_RACE, NM_UNDOCK, NM_OWN, NM_WARP, NM_DOCK_REQ, NM_DOCK_OK, NM_HIT };
    int t, i, bad = 0;
    uint8_t b[64];
    four(k, c, 4);
    for (i = 0; i < 4; i++) fill(k, c[i], 2);
    for (t = 0; t < 8000; t++) {
        KitClient *q = c[rt_rnd() % 4u];
        uint8_t ty = type[rt_rnd() % 8u];
        static const uint8_t len[8] = { 1, 6, 6, 5, 11, 12, 16, 48 };
        size_t n = rt_rnd() % 4u ? len[rt_rnd() % 8u] : rt_rnd() % 64u;
        const NetRace *r = &k->relay->race;
        for (i = 0; i < 64; i++) b[i] = (uint8_t)(rt_rnd() >> 8);
        if (rt_rnd() % 2u) b[0] = (uint8_t)(rt_rnd() % 7u), b[1] = (uint8_t)(rt_rnd() % 5u);
        kc_send(q, ty, b, n, 1);
        kit_run(k, 10);
        bad += r->state > NET_RACE_DONE || r->kind >= NET_RACE_KINDS || r->host > 4 || r->winner > 4 || r->joined > 15 || r->left > 15;
        bad += (r->state == NET_RACE_OPEN || r->state == NET_RACE_RUN) && !r->joined;
        bad += (r->left & ~r->joined) != 0;
        bad += relay_warp_now(k->relay) >= RL_WARP_COUNT;
        bad += relay_crafts(k->relay) != 8;
    }
    CHECK_MSG(bad == 0, "%d", bad);
    CHECK(relay_players(k->relay) == 4);
    kit_free(k);
}
