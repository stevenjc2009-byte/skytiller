// test_flightui.c - flight HUD numbers and cutting a chute loose:
//   craft_live_stats: delta-v / TWR / burn time of the stage being flown, from the craft's
//   fuel now (same maths as the builder's stage stats); orbit_time_to_apoapsis / periapsis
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

TEST(live_stats_match_builder_on_the_pad) {
    Craft bp, c;
    LiveStats st;
    float dv[8], dvSl[8], twr[8], f, cap;
    int heron;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 0);
    craft_stage_stats2(&c, 9.81f, dv, dvSl, twr, 8);
    CHECK(craft_live_stage(&c) == 0);
    CHECK(craft_live_stats(&c, 9.81f, 1.0f, &st) == 1);
    printf("  builder stage 1: dv %.0f twr %.2f; live: dv %.0f twr %.2f burn %.0f s\n", (double)dv[0],
           (double)twr[0], (double)st.dv, (double)st.twr, (double)st.burnTime);
    CHECK_NEAR(st.dv, dv[0], 0.5);
    CHECK_NEAR(st.twr, twr[0], 0.001);   // sea-level thrust, like the builder's first stage
    // burn time = propellant of the lit engine's tanks / its mass flow (thrust / (Isp g0))
    heron = tf_find(&c, P_ENG_HERON);
    craft_fuel_group(&c, heron, &f, &cap);
    CHECK_NEAR(st.burnTime, (double)f * SIM_G0 * (double)g_parts[P_ENG_HERON].ispVac /
                                (double)g_parts[P_ENG_HERON].thrust, 0.5);
    CHECK(st.burnTime > 20.0f);
}

TEST(live_stats_follow_fuel_gravity_and_air) {
    Craft bp, c;
    LiveStats full, half, moon, vac, sea;
    int i;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 0);
    craft_live_stats(&c, 9.81f, 1.0f, &full);
    for (i = 0; i < c.nparts; i++)   // burn half of every tank
        if (g_parts[c.parts[i].def].kind == PK_TANK) c.parts[i].fuel *= 0.5f;
    craft_live_stats(&c, 9.81f, 1.0f, &half);
    craft_live_stats(&c, 1.62f, 1.0f, &moon);
    craft_live_stats(&c, 9.81f, 0.0f, &vac);
    craft_live_stats(&c, 9.81f, 1.0f, &sea);
    printf("  full dv %.0f burn %.0f / half dv %.0f burn %.0f; moon twr %.2f vs %.2f; vac %.2f sea %.2f\n",
           (double)full.dv, (double)full.burnTime, (double)half.dv, (double)half.burnTime,
           (double)moon.twr, (double)half.twr, (double)vac.twr, (double)sea.twr);
    CHECK(half.dv < full.dv * 0.9f && half.dv > 0.0f);
    CHECK(half.burnTime < full.burnTime * 0.6f);
    CHECK_NEAR(moon.twr, half.twr * 9.81f / 1.62f, 0.01);   // inversely with local gravity
    CHECK(vac.twr > sea.twr);                               // thrust at sea level is lower
    CHECK_NEAR(vac.twr / sea.twr, g_parts[P_ENG_HERON].ispVac / g_parts[P_ENG_HERON].ispSl, 0.01);
}

TEST(live_stats_move_to_the_stage_flown) {
    Craft bp, c;
    LiveStats st;
    int i;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 0);
    for (i = 0; i < c.nparts; i++)   // the lower stage is spent: its engine has no tank left
        if (c.parts[i].def == P_TANK_2x8) c.parts[i].fuel = 0.0f;
    c.nextStage = craft_max_stage(&c) + 1;   // everything fired
    CHECK(craft_live_stage(&c) == craft_max_stage(&c));
    CHECK(craft_live_stats(&c, 9.81f, 0.0f, &st) == 1);
    CHECK_NEAR(st.thrust, g_parts[P_ENG_LUMEN].thrust, 1.0);   // only the Lumen can burn now
    CHECK(st.dv > 0.0f);
    for (i = 0; i < c.nparts; i++)
        if (g_parts[c.parts[i].def].kind == PK_TANK) c.parts[i].fuel = 0.0f;
    CHECK(craft_live_stats(&c, 9.81f, 0.0f, &st) == 0);        // dry: nothing to show
    CHECK(st.dv == 0.0f && st.twr == 0.0f && st.burnTime == 0.0f);
}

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
