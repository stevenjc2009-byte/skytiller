// test_net_sync_hit.c - the rules that make two consoles agree on one crash (net_hit.h).
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/collide_craft.h"
#include "sim/net_hit.h"
#include "sim/remote.h"
#include "sim/simint.h"

static NtSim *s_n;
static World *s_w;
static Craft *s_m, *s_r;        // my craft, the other's copy, both in world 0

static NetHit begin(float vin) {
    static Craft bp;
    NetHit h;
    int pod, t, i0, i1, k;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(&bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    s_n = nt_new(40, 10, 0, 45);
    CHECK(nt_join(s_n));
    i0 = nt_orbit(s_n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    i1 = nt_orbit(s_n, 1, &bp, BODY_EARTH, 0.4001, 3e5);
    nt_run(s_n, 3.0);
    s_w = s_n->w[0];
    s_m = &s_w->crafts[i0];
    k = world_find_uid(s_w, s_n->w[1]->crafts[i1].uid);
    CHECK(k >= 0);
    s_r = &s_w->crafts[k < 0 ? 0 : k];
    memset(&h, 0, sizeof h);
    h.from = s_r->uid;
    h.to = s_m->uid;
    h.partTo = tf_find(s_m, P_DOCK_1);
    h.vin = vin;
    h.nx = 1.0f;
    h.impulse = 4.0f * s_m->mass;
    h.t = s_w->time;
    return h;
}

// My console saw this crash (closing speed v, time t).
static void seen(double t, float v) {
    net_touch(s_w, s_m, s_r->uid);
    s_m->netTouchT[0] = s_m->netTouchT[1] = t;
    s_m->netHitT[0] = s_m->netHitT[1] = t;
    s_m->netHitV[0] = s_m->netHitV[1] = v;
}

TEST(netsync_hit_late_news_is_the_same_crash) {
    NetHit h = begin(60.0f);
    seen(s_w->time - 3.0, 55.0f);                 // three seconds ago, and the news took that long
    h.t = s_w->time - 3.1;
    CHECK(net_hit_apply(s_w, &h) == 0);
    h.t = s_w->time;                              // a second crash, now
    CHECK(net_hit_apply(s_w, &h) == 1);
    nt_free(s_n);
}

TEST(netsync_hit_tops_up_a_mild_one) {
    NetHit h = begin(60.0f);
    Vec2d v = s_m->vel;
    int parts = s_m->nparts;
    seen(s_w->time, 15.0f);                       // here it was only a graze
    CHECK(net_hit_apply(s_w, &h) == 1);
    CHECK(s_m->nparts < parts);
    CHECK_NEAR(v2d_len(v2d_sub(s_m->vel, v)), 4.0 * 0.75, 0.1);
    CHECK(net_hit_apply(s_w, &h) == 0);
    nt_free(s_n);
}

TEST(netsync_hit_leaning_is_not_a_crash_seen) {
    NetHit h = begin(60.0f);
    net_touch(s_w, s_m, s_r->uid);                // they stood against each other, and then it was rammed
    CHECK(net_hit_apply(s_w, &h) == 1);
    nt_free(s_n);
}

// The copy keeps flying through my craft, as it does until its owner knows of the crash.
TEST(netsync_hit_copy_going_through_breaks_one_part) {
    int f, parts, lost, seenHits = 0;
    Vec2d axis, pos, vel;
    begin(0.0f);
    parts = s_m->nparts;
    axis = v2d_rot(v2d(0.0, 1.0), s_m->rot);
    vel = v2d_sub(s_m->vel, v2d_scale(axis, 60.0));
    pos = v2d_add(s_m->pos, v2d_scale(axis, 8.0));
    for (f = 0; f < 20; f++) {
        s_r->soi = s_m->soi;
        s_r->onRails = s_m->onRails = 0;
        s_r->rot = s_m->rot + SKY_PI;
        s_r->angv = 0.0;
        s_r->vel = vel;
        pos = v2d_add(pos, v2d_scale(vel, 1.0 / 60.0));
        s_r->pos = pos;
        s_m->pos = v2d_add(s_m->pos, v2d_scale(s_m->vel, 1.0 / 60.0));
        s_w->net.nhits = 0;
        collide_craft_step(s_w, 1.0 / 60.0);
        seenHits += s_w->net.nhits;
    }
    lost = parts - s_m->nparts;
    CHECK_MSG(lost == 1, "lost %d of %d parts", lost, parts);
    CHECK_MSG(seenHits == 1, "%d crashes told", seenHits);
    nt_free(s_n);
}

TEST(netsync_hit_old_poses_do_not_undo_it) {
    RemotePose p;
    Vec2d bv;
    int k;
    begin(0.0f);
    k = (int)(s_r - s_w->crafts);
    bv = body_vel(s_r->soi, s_w->time);
    s_r->netV0 = v2d_sub(s_r->vel, bv);
    s_r->netV1 = v2d_add(s_r->netV0, v2d(-20.0, 0.0));
    s_r->vel = v2d_add(bv, s_r->netV1);
    s_r->netHold = s_w->time - 0.2;               // the fixed wait is over
    memset(&p, 0, sizeof p);
    p.soi = s_r->soi;
    p.rails = s_r->onRails;
    p.r = v2d_sub(s_r->pos, body_pos(s_r->soi, s_w->time));
    p.rot = s_r->rot;
    p.t = s_w->time;
    p.v = s_r->netV0;
    CHECK(remote_pose(s_w, k, &p) == 0);          // its owner does not know yet
    p.t += 0.001;
    p.v = s_r->netV1;
    CHECK(remote_pose(s_w, k, &p) == 1);
    p.t += 0.001;
    p.v = s_r->netV0;
    s_r->netHold = s_w->time - 1.6;               // long enough: the owner is right whatever he says
    CHECK(remote_pose(s_w, k, &p) == 1);
    nt_free(s_n);
}
