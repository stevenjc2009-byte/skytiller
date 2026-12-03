// test_net_sync_late.c - messages that come late: poses, full crafts, datagrams of an earlier session.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "net/net_relay_int.h"
#include "sim/bodies.h"
#include "sim/remote.h"

static void small(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Two consoles, one craft each, everybody knows everything.
static NtSim *two(int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    small(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    CHECK(nt_know(n, 2));
    return n;
}

static int slot_of(const World *w, int remote) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive && (w->crafts[i].remote != 0) == remote) return i;
    return 0;
}

// A pose older than the newest one is never used, however late; after my clock was set back it is.
TEST(netsync_late_pose) {
    NtSim *n = two(30, 10, 0, 5);
    World *w = n->w[1];
    int k = slot_of(w, 1);
    Craft *c = &w->crafts[k];
    RemotePose p;
    static const double late[4] = { 0.5, 1.9, 2.5, 8.0 };
    int i;
    memset(&p, 0, sizeof p);
    p.soi = c->soi;
    p.r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    p.v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    for (i = 0; i < 4; i++) {
        p.t = c->netT - late[i];
        CHECK_MSG(!remote_pose(w, k, &p), "%.1f s old and used", late[i]);
    }
    p.t = w->time;
    CHECK(remote_pose(w, k, &p));
    c->netT = w->time + 30.0;                      // as after a jump back of my clock
    CHECK(remote_pose(w, k, &p));
    nt_free(n);
}

// A knock changes the speed in one frame. Its copy must not go on speeding up.
TEST(netsync_knock_is_no_thrust) {
    unsigned seed;
    for (seed = 1; seed <= 4; seed++) {
        NtSim *n = two(60, 20, 10, seed);
        Craft *c = &n->w[0]->crafts[slot_of(n->w[0], 0)];
        double acc = 0.0, dv = 0.0;
        int f;
        for (f = 0; f < 180; f++) {
            const Craft *q;
            if (f % 37 == 5) c->vel = v2d_add(c->vel, v2d(3.0, 4.0));
            nt_frame(n);
            q = &n->w[1]->crafts[slot_of(n->w[1], 1)];
            if (v2d_len(q->netAcc) > acc) acc = v2d_len(q->netAcc);
        }
        nt_run(n, 2.0);
        dv = v2d_len(v2d_sub(c->vel, n->w[1]->crafts[slot_of(n->w[1], 1)].vel));
        CHECK_MSG(acc < 1.0, "seed %u: the copy was told %.1f m/s2", seed, acc);
        CHECK_MSG(dv < 1.0, "seed %u: the copy is %.2f m/s off", seed, dv);
        nt_free(n);
    }
}

// Burning for real is still told, and at once.
TEST(netsync_thrust_is_told) {
    NtSim *n = two(60, 20, 0, 3);
    Craft *c = &n->w[0]->crafts[slot_of(n->w[0], 0)];
    double acc = 0.0;
    int f;
    for (f = 0; f < 60; f++) {
        c->vel = v2d_add(c->vel, v2d(8.0 / 60.0, 0.0));
        nt_frame(n);
    }
    acc = v2d_len(n->w[1]->crafts[slot_of(n->w[1], 1)].netAcc);
    CHECK_MSG(fabs(acc - 8.0) < 0.5, "8 m/s2 told as %.2f", acc);
    nt_free(n);
}

// A craft handed over and docked on is gone. The CRAFT its old owner sent before he knew arrives after that.
TEST(netsync_late_craft_stays_gone) {
    NtSim *n = two(30, 10, 0, 9);
    NetRelay *r = n->relay;
    uint8_t own[5], gone[5], *d;
    RlCraft *c = NULL;
    size_t len;
    uint32_t uid;
    int i;
    for (i = 0; i < RL_CRAFTS; i++) if (r->craft[i].data && r->craft[i].owner == 2) c = &r->craft[i];
    CHECK(c != NULL);
    if (!c) return;
    uid = c->uid;
    len = c->len;
    d = (uint8_t *)malloc(len);
    memcpy(d, c->data, len);
    memcpy(own, d, 4);
    memcpy(gone, d, 4);
    own[4] = 1;
    gone[4] = 2;
    rl_dispatch(r, 2, NM_OWN, own, 5, nt_now(n));
    rl_dispatch(r, 2, NM_CRAFT, d, len, nt_now(n));
    CHECK(relay_crafts(r) == 2 && c->owner == 1);
    rl_dispatch(r, 1, NM_GONE, gone, 5, nt_now(n));
    CHECK(relay_crafts(r) == 1);
    rl_dispatch(r, 2, NM_CRAFT, d, len, nt_now(n));
    CHECK_MSG(relay_crafts(r) == 1, "uid %u came back", (unsigned)uid);
    n->cut[1] = 1;                                  // a console switched on again counts its uids from 1
    nt_run(n, 14.0);
    n->cut[1] = 0;
    nt_run(n, 6.0);
    CHECK(netsync_ready(n->s[1]));
    i = relay_crafts(r);
    rl_dispatch(r, 2, NM_CRAFT, d, len, nt_now(n));
    CHECK_MSG(relay_crafts(r) == i + 1 || rl_find_craft(r, uid), "a new craft with that uid was refused");
    free(d);
    nt_free(n);
}

// A pose that overtakes the first CRAFT of its craft is kept, and passed on by the relay.
TEST(netsync_pose_before_craft) {
    unsigned seed;
    int worst = 0;
    for (seed = 1; seed <= 24; seed++) {
        static Craft bp;
        NtSim *n = nt_new(60, 20, 30, 300 + seed);
        int f, k;
        small(&bp);
        CHECK(nt_join(n));
        nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
        for (f = 0; f < 40 * 60; f++) {
            double age;
            nt_frame(n);
            k = slot_of(n->w[1], 1);
            if (!n->w[1]->crafts[k].alive) continue;
            age = n->w[1]->time - n->w[1]->crafts[k].netT;
            if (age > worst / 1000.0) worst = (int)(age * 1000.0);
            break;
        }
        nt_free(n);
    }
    CHECK_MSG(worst < 1500, "a new copy was %d ms behind", worst);
}

// Back from a drop-out: datagrams of the session before still come in. They must not spoil the new one.
TEST(netsync_old_session_datagram) {
    unsigned seed;
    for (seed = 1; seed <= 4; seed++) {
        NtSim *n = two(40, 10, 0, 50 + seed);
        nt_run(n, 8.0);
        n->cut[1] = 1;
        nt_run(n, 13.0);
        CHECK(!netsync_ready(n->s[1]));
        n->oldOn = 1;
        n->cut[1] = 0;
        nt_run(n, 6.0);
        CHECK_MSG(netsync_ready(n->s[1]), "seed %u: not back after 6 s", seed);
        CHECK_MSG(nt_agree(n) == NULL, "seed %u: %s", seed, nt_agree(n));
        nt_free(n);
    }
}

// A WELCOME that was lost and resent tells an old time: the clocks must agree soon after the join all the same.
TEST(netsync_clock_right_after_join) {
    unsigned seed;
    double worst = 0.0;
    for (seed = 1; seed <= 24; seed++) {
        NtSim *n = nt_new(60, 20, 30, 700 + seed);
        double e;
        CHECK(nt_join(n));
        nt_run(n, 4.0);
        e = fabs(n->w[0]->time - n->w[1]->time);
        if (e > worst) worst = e;
        nt_free(n);
    }
    CHECK_MSG(worst < 0.15, "clocks %.3f s apart 4 s after the join", worst);
}
