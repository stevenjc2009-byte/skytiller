// test_flightui.c - flight HUD numbers and cutting a chute loose:
//   orbit_time_to_apoapsis / periapsis
//   (the map's TO AP / TO PE, shared with the flight HUD); staging_cut_chutes.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/simint.h"
#include "sim/staging.h"
#include "sim/terrain.h"

TEST(orbit_time_to_ap_and_pe) {
    Orbit o;
    double R = g_bodies[BODY_EARTH].radius, gm = g_bodies[BODY_EARTH].gm;
    double rp = R + 200e3, ra = R + 600e3, a = 0.5 * (rp + ra);
    double vp = sqrt(gm * (2.0 / rp - 1.0 / a));
    double t0 = 1000.0;
    // at periapsis: apoapsis is half a period away, periapsis a whole one (or now)
    CHECK(orbit_from_state(&o, BODY_EARTH, gm, v2d(rp, 0.0), v2d(0.0, vp), t0) == 0);
    CHECK_NEAR(orbit_time_to_apoapsis(&o, t0), 0.5 * o.period, 1.0);
    CHECK_NEAR(orbit_time_to_apoapsis(&o, t0 + 100.0), 0.5 * o.period - 100.0, 1.0);
    CHECK_NEAR(orbit_time_to_periapsis(&o, t0 + 100.0), o.period - 100.0, 1.0);
    // an open orbit has no apoapsis; once past periapsis there is no periapsis either
    CHECK(orbit_from_state(&o, BODY_EARTH, gm, v2d(rp, 0.0), v2d(0.0, 1.6 * vp), t0) == 0);
    CHECK(orbit_time_to_apoapsis(&o, t0) < 0.0);
    CHECK(orbit_time_to_periapsis(&o, t0 + 5000.0) < 0.0);
}

// Pod + chute, falling at 60 m/s over the pad: chute already fully open.
static int open_chute_craft(World *w) {
    Craft bp;
    int pod, ci, ch;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3000.0, 1, -60.0, 0.0);
    ch = tf_find(&w->crafts[ci], P_CHUTE);
    w->crafts[ci].parts[ch].state |= PS_ACTIVE | PS_CHUTE_FULL;
    w->crafts[ci].parts[ch].anim = 1.0f;
    return ci;
}

TEST(cut_chute_removes_it_and_its_drag) {
    static World wa, wb;
    int ca = open_chute_craft(&wa), cb = open_chute_craft(&wb), n;
    double va, vb;
    CHECK(staging_cut_chutes(&wb, cb) == 1);
    CHECK(tf_events(&wb, EV_CHUTE_CUT, 0) == 1);
    CHECK(staging_cut_chutes(&wb, cb) == 0);   // already cut: nothing left to cut
    tf_run(&wa, 4.0);
    tf_run(&wb, 4.0);
    n = tf_find(&wb.crafts[wb.active], P_CHUTE);
    va = v2d_len(tf_rel_vel(&wa, wa.active));
    vb = v2d_len(tf_rel_vel(&wb, wb.active));
    printf("  4 s later: chute kept %.1f m/s, chute cut %.1f m/s\n", va, vb);
    CHECK(n < 0);                               // the chute part is gone from the craft
    CHECK(tf_find(&wa.crafts[wa.active], P_CHUTE) >= 0);
    CHECK(vb > va + 15.0);                      // no drag: falls much faster
    (void)ca;
}

TEST(cut_chute_leaves_packed_and_armed_ones) {
    static World w;
    Craft bp;
    int pod, ci, ch;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    ch = tf_find(&w.crafts[ci], P_CHUTE);
    CHECK(staging_cut_chutes(&w, ci) == 0);     // packed: not open, so not cut
    w.crafts[ci].parts[ch].state |= PS_ARMED;
    CHECK(staging_cut_chutes(&w, ci) == 0);     // armed, waiting for air: still not cut
    CHECK(!(w.crafts[ci].parts[ch].state & PS_DESTROYED));
    CHECK(staging_cut_chutes(&w, -1) == 0);
}
