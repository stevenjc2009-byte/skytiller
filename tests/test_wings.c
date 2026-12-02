// test_wings.c - FEAT-1 planes: wing lift curve and stall, no lift in vacuum, jet thrust only in
// air and under its top Mach, jet spool, control surfaces, and a whole plane in level flight.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_plane.h"
#include "sim/aero.h"
#include "sim/aero_wing.h"
#include "sim/jet.h"
#include "sim/physics.h"
#include "sim/atmo.h"
#include "sim/bodies.h"

#define DEG (SKY_PI / 180.0)

// Lift rises with the angle of attack (slope WING_CLA), peaks at the stall angle, then falls.
// Symmetric: negative angle, negative lift. Drag grows with angle and jumps once stalled.
TEST(wing_lift_curve_and_stall) {
    float cd0, cd5, cd14, cd30, cl;
    float c0 = aero_wing_cl(0.0f, &cd0), c5 = aero_wing_cl((float)(5.0 * DEG), &cd5);
    float c10 = aero_wing_cl((float)(10.0 * DEG), NULL), c14 = aero_wing_cl((float)(14.0 * DEG), &cd14);
    float c15 = aero_wing_cl(WING_STALL, NULL), c20 = aero_wing_cl((float)(20.0 * DEG), NULL);
    float c30 = aero_wing_cl((float)(30.0 * DEG), &cd30), cm = aero_wing_cl((float)(-10.0 * DEG), NULL);
    float best = 0.0f, bestA = 0.0f;
    int i;
    printf("  CL: 0=%.3f 5=%.3f 10=%.3f 14=%.3f 15=%.3f 20=%.3f 30=%.3f deg\n", (double)c0, (double)c5,
           (double)c10, (double)c14, (double)c15, (double)c20, (double)c30);
    CHECK_NEAR(c0, 0.0, 1e-6);
    CHECK_NEAR(cd0, 0.0, 1e-6);
    CHECK_NEAR(c5, (double)WING_CLA * 5.0 * DEG, 1e-4);
    CHECK_NEAR(c10 / c5, 2.0, 1e-3);              // linear before the stall
    CHECK(c14 < c15);
    CHECK(c20 < c15 * 0.8f);                      // stalled: lift drops
    CHECK(c30 < c15 * 0.7f);
    CHECK_NEAR(cm, -c10, 1e-6);                   // symmetric airfoil
    CHECK(cd5 > cd0 && cd14 > cd5 && cd30 > 2.0f * cd14);   // induced, then stalled-plate drag
    for (i = 0; i <= 900; i++) {                  // the peak sits at the stall angle (15 deg)
        float a = (float)(i * 0.1 * DEG);
        cl = aero_wing_cl(a, NULL);
        if (cl > best) { best = cl; bestA = a; }
    }
    CHECK_NEAR((double)bestA / DEG, 15.0, 0.11);
    // flying backwards, a wing works like a plate the other way round (no blow-up past 90 deg)
    CHECK(isfinite(aero_wing_cl((float)(170.0 * DEG), NULL)));
    CHECK_NEAR(aero_wing_cl((float)(180.0 * DEG), NULL), 0.0, 1e-5);
}

// A lone wing: lift is perpendicular to the relative wind, grows with q, and is zero in vacuum.
TEST(wing_lift_perpendicular_and_zero_in_vacuum) {
    static World w;
    Craft bp;
    AeroOut a, a2, v0;
    Craft *c;
    int ci;
    double a5 = 5.0 * DEG, sp = 100.0, along, across;
    Vec2d vel;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_WING_L);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    c->rot = 0.0;
    // flying "up" the craft axis, slipping 5 deg to the left (-x): the air comes from the nose and
    // from the left, so lift pushes the wing right (+x) and a little back, drag points back.
    vel = v2d(-sp * sin(a5), sp * cos(a5));
    aero_compute(c, vel, 1.0, &a);
    along = v2d_dot(a.force, v2d_norm(vel));
    across = v2d_dot(a.force, v2d(cos(a5), sin(a5)));
    printf("  long wing at 5 deg, 100 m/s, rho 1: lift %.0f N, drag %.0f N\n", across, -along);
    CHECK(across > 0.0);
    CHECK(along < 0.0);
    CHECK_NEAR(across, 0.5 * 1.0 * sp * sp * (double)g_parts[P_WING_L].area * (double)WING_CLA * a5,
               0.02 * across);
    CHECK(across > 5.0 * -along);                 // a wing: much more lift than drag
    aero_compute(c, v2d_scale(vel, 2.0), 1.0, &a2);
    CHECK_NEAR(v2d_dot(a2.force, v2d(cos(a5), sin(a5))) / across, 4.0, 1e-3);
    aero_compute(c, vel, 0.0, &v0);               // vacuum: nothing at all
    CHECK(v0.force.x == 0.0 && v0.force.y == 0.0 && v0.torque == 0.0);
    // mirror: slipping right gives lift to the left
    aero_compute(c, v2d(sp * sin(a5), sp * cos(a5)), 1.0, &a2);
    CHECK_NEAR(a2.force.x, -a.force.x, 1e-6 * fabs(a.force.x));
}

// Jets: full rated thrust when spooled at sea level and standing still; nothing in vacuum,
// in air too thin, or at / above the top Mach; a rocket engine ignores all of it.
TEST(jet_thrust_needs_air_and_under_max_mach) {
    const PartDef *j = &g_parts[P_JET_S];
    double hi = atmo_pressure_frac(BODY_EARTH, 20000.0);
    CHECK(j->kind == PK_ENGINE && j->jetMach > 0.0f);
    CHECK_NEAR(jet_air_factor(j, 1.0, 0.0), 1.0, 1e-9);
    CHECK(jet_air_factor(j, 1.0, 250.0) > 1.0);                  // ram air
    CHECK(jet_air_factor(j, 0.3, 0.0) < 1.0 && jet_air_factor(j, 0.3, 0.0) > 0.3);
    CHECK(jet_air_factor(j, 0.0, 0.0) == 0.0);                   // vacuum
    CHECK(jet_air_factor(j, hi, 100.0) == 0.0);                  // 20 km up on Earth: starved
    CHECK(jet_air_factor(j, 1.0, JET_SOUND * (double)j->jetMach) == 0.0);
    CHECK(jet_air_factor(j, 1.0, JET_SOUND * (double)j->jetMach + 50.0) == 0.0);
    CHECK(jet_air_factor(j, 1.0, JET_SOUND * 2.0) > 0.0);
    CHECK_NEAR(jet_air_factor(&g_parts[P_ENG_HERON], 0.0, 5000.0), 1.0, 1e-12);
    // spool: 0 -> full takes JET_SPOOL_UP seconds, never jumps
    {
        float s = 0.0f;
        int k;
        for (k = 0; k < 60; k++) s = jet_spool(s, 1.0f, 1.0 / 60.0);
        CHECK(s > 0.3f && s < 0.36f);                            // 1 s of 3
        for (k = 0; k < 150; k++) s = jet_spool(s, 1.0f, 1.0 / 60.0);
        CHECK_NEAR(s, 1.0, 1e-6);
        for (k = 0; k < 120; k++) s = jet_spool(s, 0.0f, 1.0 / 60.0);
        CHECK_NEAR(s, 0.0, 1e-6);
    }
}

// The engine pass with a real jet craft: thrust in air, zero (and no fuel burnt) in vacuum and
// above Mach 3; the jet uses far less fuel per newton than a rocket.
TEST(jet_engine_pass_air_vacuum_mach) {
    static World w;
    Craft bp, *c;
    Vec2d f;
    double tq, th = 0.0, fuel0, fuel1, sea;
    int ci, k, jet, tank;
    blueprint_clear(&bp);
    tank = blueprint_place_root(&bp, P_TANK_1x4);
    jet = blueprint_attach(&bp, P_JET_S, tank, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    jet = tf_find(c, P_JET_S);
    tank = tf_find(c, P_TANK_1x4);
    CHECK(jet >= 0 && tank >= 0);
    c->parts[jet].state |= PS_ACTIVE;
    c->throttle = 1.0f;
    for (k = 0; k < 240; k++) th = physics_engines(c, 1.0, 0.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    sea = th;
    printf("  jet after 4 s at sea level: %.0f N (rated %.0f)\n", th, (double)g_parts[P_JET_S].thrust);
    CHECK_NEAR(th, (double)g_parts[P_JET_S].thrust, 1.0);
    fuel0 = (double)c->parts[tank].fuel;
    for (k = 0; k < 60; k++) th = physics_engines(c, 1.0, 0.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    fuel1 = (double)c->parts[tank].fuel;
    CHECK_NEAR(fuel0 - fuel1, sea / (3000.0 * 9.80665), 0.01);  // 1 s at Isp 3000 s
    for (k = 0; k < 240; k++) th = physics_engines(c, 0.0, 0.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    CHECK(th == 0.0);                                          // vacuum
    fuel0 = (double)c->parts[tank].fuel;
    physics_engines(c, 0.0, 0.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    CHECK((double)c->parts[tank].fuel == fuel0);               // and burns nothing there
    for (k = 0; k < 240; k++) th = physics_engines(c, 1.0, 0.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    CHECK(th > 0.9 * sea);                                     // relights in air
    for (k = 0; k < 240; k++) th = physics_engines(c, 1.0, 950.0, 1.0 / 60.0, 0.0, 0.0, &f, &tq);
    CHECK(th == 0.0);                                          // above Mach 3
}

// A rocket with no wings is untouched by FEAT-1: aero_surfaces finds no surface and leaves every
// part's anim / aux alone (the rest of the rocket path is covered by the older flight tests).
TEST(wings_rocket_without_wings_untouched) {
    static World w;
    Craft bp;
    int ci, i;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    aero_surfaces(&w.crafts[ci], v2d(0.0, 100.0), 1.0, 0.5, 0.0, 1.0 / 60.0);
    for (i = 0; i < w.crafts[ci].nparts; i++)
        CHECK(w.crafts[ci].parts[i].anim == 0.0f && w.crafts[ci].parts[i].aux == 0.0f);
}
