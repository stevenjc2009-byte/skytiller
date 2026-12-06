// test_titan_chute.c - on Titan a parachute stays half open until it is low (ASK-A3);
// on other bodies it opens fully where it did before.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/simint.h"

static World s_w;

static double height(int ci) {
    const Craft *c = &s_w.crafts[ci];
    Vec2d r = tf_rel_pos(&s_w, ci);
    return v2d_len(r) - g_bodies[c->soi].radius - terrain_height(c->soi, atan2(r.y, r.x));
}

typedef struct { double fullAt, secs, hit; int alive; } Fall;

// A pod with one parachute (chute) and a shield, armed and let go h m up: where the canopy went
// fully open, how long it took to come down and how fast it touched.
static Fall fall(int pod, int shield, int chute, int body, double h) {
    Fall f = {-1.0, 0.0, 0.0, 0};
    Craft bp;
    int p, ci, ch, i, n;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, pod);
    blueprint_attach(&bp, chute, p, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, shield, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    n = s_w.crafts[ci].nparts;
    tf_place(&s_w, ci, body, 0.4, h, 1, -40.0, 0.0);
    ch = tf_find(&s_w.crafts[ci], chute);
    s_w.crafts[ci].parts[ch].state |= PS_ARMED;
    for (i = 0; i < 60 * 8000 && s_w.crafts[ci].alive && !s_w.crafts[ci].grounded; i++) {
        double up = height(ci);
        f.hit = v2d_len(tf_rel_vel(&s_w, ci));
        tf_run(&s_w, TF_DT);
        s_w.nevents = 0;
        if (f.fullAt < 0.0 && s_w.crafts[ci].nparts == n && (s_w.crafts[ci].parts[ch].state & PS_CHUTE_FULL))
            f.fullAt = up;
    }
    f.secs = i * TF_DT;
    tf_run(&s_w, 3.0);
    f.alive = s_w.crafts[ci].alive && s_w.crafts[ci].nparts == n && s_w.crafts[ci].grounded;
    return f;
}

TEST(titan_chute_opens_fully_low_down) {
    static const int pods[] = {P_POD_THIMBLE, P_POD1, P_POD_CITADEL};
    static const int shields[] = {P_HEATSHIELD_0, P_HEATSHIELD_1, P_HEATSHIELD_3};
    static const int chutes[] = {P_CHUTE, P_CHUTE_BIG};
    int p, c;
    for (p = 0; p < 3; p++)
        for (c = 0; c < 2; c++) {
            Fall f = fall(pods[p], shields[p], chutes[c], BODY_TITAN, 3000.0);
            printf("  [titan canopy] pod %d chute %d: full at %.0f m, %.0f s from 3 km, touch %.2f m/s\n", p, c,
                   f.fullAt, f.secs, f.hit);
            CHECK_MSG(f.fullAt > 250.0 && f.fullAt <= 300.0, "pod %d chute %d: full at %.0f m", p, c, f.fullAt);
            CHECK_MSG(f.alive && f.hit < 2.5, "pod %d chute %d: %s, touch %.2f m/s", p, c, f.alive ? "whole" : "broken",
                      f.hit);
        }
}

// The Acorn pod took 1180 s under a full canopy from 1200 m: from 3 km that was well over 1400 s.
TEST(titan_chute_comes_down_sooner) {
    Fall f = fall(P_POD1, P_HEATSHIELD_1, P_CHUTE, BODY_TITAN, 3000.0);
    CHECK_MSG(f.secs < 900.0, "%.0f s from 3 km", f.secs);
}

TEST(titan_chute_other_bodies_unchanged) {
    Fall f = fall(P_POD1, P_HEATSHIELD_1, P_CHUTE, BODY_EARTH, 3000.0);
    CHECK_MSG(f.fullAt > 1100.0 && f.fullAt <= 1200.0 && f.alive, "Earth: full at %.0f m", f.fullAt);
    f = fall(P_POD1, P_HEATSHIELD_1, P_CHUTE, BODY_VENUS, 3000.0);
    CHECK_MSG(f.fullAt > 1100.0 && f.fullAt <= 1200.0, "Venus: full at %.0f m", f.fullAt);
}
