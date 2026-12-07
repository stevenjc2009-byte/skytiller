// test_mark.c - "look here" on the map: who gets a mark, where it is drawn, how long, what is refused.
#include <math.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_sync_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"

static size_t put(uint8_t *b, int body, uint32_t uid, double x, double y) {
    NetMark m = { (uint8_t)body, uid, x, y };
    NetW w;
    nw_init(&w, b, 64);
    net_mark_write(&w, &m);
    return w.n;
}

TEST(mark_relay_passes_it_to_the_others_only) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const KitMsg *m;
    uint8_t b[64];
    size_t n;
    int i, before;
    CHECK(NET_MARK_BODIES == BODY_COUNT);
    for (i = 0; i < 4; i++) {
        static const char *const name[4] = { "Ann", "Bob", "Cy", "Dee" };
        c[i] = rt_join(k, 100u + (uint64_t)i, name[i], 11u + (uint32_t)i);
        CHECK(c[i]->welcomed && c[i]->player == i + 1);
    }
    n = put(b, BODY_MOON, 0, 5.0e5, -2.0e5);
    CHECK(n == NET_MARK_BYTES);
    kc_send(c[1], NM_MARK, b, n, 1);
    kit_run(k, 200);
    for (i = 0; i < 4; i++) CHECK_MSG(c[i]->cnt[NM_MARK] == (i != 1), "console %d got %d", i, c[i]->cnt[NM_MARK]);
    m = kc_last(c[3], NM_MARK);
    CHECK(m && m->len == 1 + NET_MARK_BYTES && m->d[0] == 2 && memcmp(m->d + 1, b, n) == 0);
    kit_run(k, 5000);
    before = c[0]->cnt[NM_MARK];
    kc_send(c[1], NM_MARK, b, n - 1, 1);                                     // short, long
    kc_send(c[1], NM_MARK, b, n + 1, 1);
    n = put(b, NET_MARK_BODIES, 0, 1.0, 1.0);   kc_send(c[1], NM_MARK, b, n, 1);   // no such body
    n = put(b, BODY_EARTH, 0, NAN, 1.0);        kc_send(c[1], NM_MARK, b, n, 1);
    n = put(b, BODY_EARTH, 0, 1.0, INFINITY);   kc_send(c[1], NM_MARK, b, n, 1);
    n = put(b, BODY_EARTH, 0, 1.0, -2.0e13);    kc_send(c[1], NM_MARK, b, n, 1);
    kit_run(k, 500);
    CHECK_MSG(c[0]->cnt[NM_MARK] == before, "%d bad ones came through", c[0]->cnt[NM_MARK] - before);
    n = put(b, BODY_EARTH, 7, 1.0, 1.0);
    for (i = 0; i < 100; i++) { kc_send(c[1], NM_MARK, b, n, 1); kit_run(k, 100); }   // ten seconds of hammering
    CHECK_MSG(c[0]->cnt[NM_MARK] - before >= 9 && c[0]->cnt[NM_MARK] - before <= 14, "%d came through", c[0]->cnt[NM_MARK] - before);
    kit_free(k);
}

static double off(const NetMark *a, const NetMark *b) { return hypot(a->x - b->x, a->y - b->y); }

TEST(mark_everybody_sees_the_same_spot_and_it_stays) {
    unsigned seed;
    for (seed = 0; seed < NT_SEEDS; seed++) {
        NtSim *n = nt_newk(4, 50, 20, 8, 700u + seed);
        NetMark sent, got;
        Vec2d moon, from;
        uint32_t age = 0;
        int k;
        CHECK(netsync_mark(n->s[0], &(NetMark){ BODY_EARTH, 0, 1.0, 2.0 }) == 0);       // not joined yet
        CHECK(nt_join(n));
        moon = body_pos(BODY_MOON, n->w[0]->time);
        netsync_mark_at(n->w[0], -1, v2d_add(moon, v2d(g_bodies[BODY_MOON].radius + 1000.0, -300.0)), &sent);
        CHECK_MSG(sent.body == BODY_MOON && sent.uid == 0, "body %d uid %u", sent.body, (unsigned)sent.uid);
        CHECK(fabs(sent.x - (g_bodies[BODY_MOON].radius + 1000.0)) < 1.0 && fabs(sent.y + 300.0) < 1.0);
        CHECK(netsync_mark(n->s[0], &sent));
        CHECK_MSG(netsync_mark_get(n->s[0], 1, &got, &age) && off(&got, &sent) == 0.0, "the sender sees none");
        nt_run(n, 2.0);
        for (k = 1; k < 4; k++) {
            CHECK_MSG(netsync_mark_get(n->s[k], 1, &got, &age) && got.body == sent.body && off(&got, &sent) == 0.0,
                      "seed %u console %d", seed, k);
            CHECK(netsync_mark_get(n->s[k], 2, &got, &age) == 0);          // nobody else pointed
            from = v2d_sub(netsync_mark_pos(n->w[k], &got), body_pos(BODY_MOON, n->w[k]->time));
            CHECK(hypot(from.x - sent.x, from.y - sent.y) < 1.0);          // rides with the Moon
        }
        nt_run(n, 8.0);                                    // NET_PROTO_VER 4: until it is cleared or he leaves
        for (k = 0; k < 4; k++) CHECK_MSG(netsync_mark_get(n->s[k], 1, &got, &age) && off(&got, &sent) == 0.0, "console %d lost it", k);
        nt_free(n);
    }
}

TEST(mark_rests_a_second_and_stays_past_six) {
    NtSim *n = nt_newk(2, 20, 0, 0, 44);
    NetMark a = { BODY_EARTH, 0, 7.0e6, 0.0 }, b = { BODY_EARTH, 0, 0.0, 7.0e6 }, got;
    uint32_t age = 0;
    CHECK(nt_join(n));
    CHECK(netsync_mark(n->s[0], &a));
    nt_run(n, 0.5);
    CHECK_MSG(netsync_mark(n->s[0], &b) == 0, "sent again after half a second");
    CHECK(netsync_mark_get(n->s[1], 1, &got, &age) && off(&got, &a) == 0.0 && age < 600);
    nt_run(n, 0.7);
    CHECK(netsync_mark(n->s[0], &b));                       // the new one takes the old one's place
    nt_run(n, 0.5);
    CHECK(netsync_mark_get(n->s[1], 1, &got, &age) && off(&got, &b) == 0.0);
    nt_run(n, 4.5);                                         // 5 s old
    CHECK_MSG(netsync_mark_get(n->s[1], 1, &got, &age) && age > 4500, "gone too soon");
    nt_run(n, 1.5);                                         // 6.5 s old
    CHECK_MSG(netsync_mark_get(n->s[1], 1, &got, &age) && off(&got, &b) == 0.0 && age > 6000, "gone after %u ms", (unsigned)age);
    nt_free(n);
}

// Pointed at a craft, the mark goes where the craft goes.
TEST(mark_on_a_craft_rides_with_it) {
    static Craft bp;
    NtSim *n = nt_newk(3, 30, 10, 3, 81);
    NetMark sent, got;
    Vec2d first, now;
    uint32_t age = 0;
    int u[3], k, slot;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    for (k = 0; k < 3; k++) u[k] = n->w[k]->crafts[nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + 0.5 * k, 3e5)].uid;
    CHECK(nt_know(n, 3));
    slot = world_find_uid(n->w[2], u[1]);                   // CY points at BOB's ship
    CHECK(slot >= 0);
    netsync_mark_at(n->w[2], slot, v2d(0.0, 0.0), &sent);   // the tapped spot does not matter then
    CHECK(sent.uid == (uint32_t)u[1] && sent.body == BODY_EARTH);
    CHECK(netsync_mark(n->s[2], &sent));
    nt_run(n, 0.5);
    CHECK(netsync_mark_get(n->s[0], 3, &got, &age) && got.uid == (uint32_t)u[1]);
    first = v2d_sub(netsync_mark_pos(n->w[0], &got), body_pos(BODY_EARTH, n->w[0]->time));
    nt_run(n, 3.0);
    slot = world_find_uid(n->w[0], u[1]);
    CHECK(slot >= 0);
    now = netsync_mark_pos(n->w[0], &got);
    CHECK(v2d_len(v2d_sub(now, n->w[0]->crafts[slot].pos)) < 0.01);
    CHECK(v2d_len(v2d_sub(v2d_sub(now, body_pos(BODY_EARTH, n->w[0]->time)), first)) > 1000.0);    // it moved
    got.uid = 999999u;                                       // a craft nobody knows: the spot sent with it
    now = v2d_sub(netsync_mark_pos(n->w[0], &got), body_pos(BODY_EARTH, n->w[0]->time));
    CHECK(hypot(now.x - sent.x, now.y - sent.y) < 1.0);
    nt_free(n);
}
