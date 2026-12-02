// test_transfer.c - NAVIGATE TO planner: routing, Hohmann window phase angles, encounters.
#include <math.h>
#include <stdio.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/transfer.h"

// Frame timer: the performance counter on Windows hosts (clock() ticks in whole ms there).
#ifdef _WIN32
__declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *c);
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *f);
static double nav_ms(void) {
    long long c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)c / (double)f;
}
#else
static double nav_ms(void) { return 1000.0 * (double)clock() / CLOCKS_PER_SEC; }
#endif

// Test rockets for the planner / autopilot tests (also used by test_autopilot.c).
// full = 1: two-stage pad rocket (tf_ref2 layout); 0: the upper stage only. Both carry two
// isotope cores on the upper tank so the wheels never run flat on a long trip.
void nav_test_rocket(Craft *bp, int full) {
    int pod, sh, d1, t1, e1, d2, t2;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    sh = blueprint_attach(bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_DECOUPLER_2, sh, ATT_BOTTOM, 0.0f, 0);
    t1 = blueprint_attach(bp, P_TANK_2x4, d1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_RTG, t1, ATT_SIDE_R, 0.0f, 1);
    e1 = blueprint_attach(bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    if (full) {
        d2 = blueprint_attach(bp, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
        t2 = blueprint_attach(bp, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    }
    blueprint_autostage(bp);
}

// World with the upper stage in a circular counter-clockwise orbit at alt above `body`.
int nav_test_orbit(World *w, int body, double alt, double ang) {
    Craft bp;
    int ci;
    double R = g_bodies[body].radius + alt;
    nav_test_rocket(&bp, 0);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, body, ang, alt, 0, 0.0, sqrt(g_bodies[body].gm / R));
    w->crafts[ci].rot = ang;   // nose prograde-ish
    return ci;
}

static double ang_of(Vec2d p) { return atan2(p.y, p.x); }

TEST(transfer_route) {
    int leg;
    CHECK(transfer_route(BODY_EARTH, BODY_MOON, &leg) == LEG_CHILD && leg == BODY_MOON);
    CHECK(transfer_route(BODY_EARTH, BODY_MARS, &leg) == LEG_SIBLING && leg == BODY_MARS);
    CHECK(transfer_route(BODY_EARTH, BODY_PHOBOS, &leg) == LEG_SIBLING && leg == BODY_MARS);
    CHECK(transfer_route(BODY_MOON, BODY_EARTH, &leg) == LEG_PARENT && leg == BODY_EARTH);
    CHECK(transfer_route(BODY_MOON, BODY_MARS, &leg) == LEG_PARENT && leg == BODY_EARTH);
    CHECK(transfer_route(BODY_SUN, BODY_MOON, &leg) == LEG_CHILD && leg == BODY_EARTH);
    CHECK(transfer_route(BODY_MARS, BODY_MARS, &leg) == LEG_LOCAL);
}

// Phase angle target-minus-craft at the burn vs the analytic Hohmann value pi - n_T * t_H.
static void check_window(int src, int tgt, double r0, double rT, double gm, double phase,
                         const char *name) {
    double tH = SKY_PI * sqrt(pow(0.5 * (r0 + rT), 3.0) / gm);
    double want = wrap_angle(SKY_PI - SKY_TAU / body_period(tgt) * tH);
    double err = wrap_angle(phase - want);
    printf("  [%s] window phase %.2f deg, Hohmann %.2f deg, diff %.2f deg\n", name,
           phase * 180.0 / SKY_PI, want * 180.0 / SKY_PI, err * 180.0 / SKY_PI);
    CHECK_MSG(fabs(err) < 4.0 * SKY_PI / 180.0, "%s window phase off by %.2f deg", name,
              err * 180.0 / SKY_PI);
    (void)src;
}

TEST(transfer_leo_to_moon) {
    static World w;
    TransferPlan p;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.3);
    double r0 = g_bodies[BODY_EARTH].radius + 46000.0, rT = g_bodies[BODY_MOON].orbitRadius;
    double gm = g_bodies[BODY_EARTH].gm, vc = sqrt(gm / r0);
    double dvH = vc * (sqrt(2.0 * rT / (r0 + rT)) - 1.0);
    Vec2d pc, pm;
    clock_t c0 = clock();
    CHECK(transfer_plan(&w, ci, BODY_MOON, &p));
    printf("  [moon] plan %.1f ms: burn in %.0f s, dv %.1f (Hohmann %.1f), burn %.1f s, "
           "capture %.1f, peri alt %.0f m (goal %.0f), arrive +%.0f s, enc %d, have %.0f\n",
           1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC, p.tBurn - w.time, p.dv, dvH,
           p.burnTime, p.dvCapture, p.altArrive, p.rpGoal - g_bodies[BODY_MOON].radius,
           p.tArrive - w.time, p.encounter, p.dvHave);
    CHECK(p.ok && p.encounter && !p.shortDv);
    CHECK(p.legKind == LEG_CHILD && p.legTarget == BODY_MOON && !p.multiLeg);
    CHECK_NEAR(p.dv, dvH, 15.0);
    CHECK(p.tBurn - w.time < 1.05 * SKY_TAU * r0 / vc + 400.0);   // within one parking orbit
    CHECK_NEAR(fabs(p.rpArrive), p.rpGoal, 0.05 * (p.rpGoal - transfer_safe_radius(BODY_MOON)));
    CHECK(p.dvCapture > 100.0 && p.dvCapture < 400.0);
    {   // craft angle at the burn from its (unchanged) circular orbit
        Orbit o = w.crafts[ci].orbit;
        Vec2d r, v;
        orbit_from_state(&o, BODY_EARTH, gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time);
        orbit_state_at(&o, p.tBurn, &r, &v);
        pc = r;
    }
    pm = v2d_sub(body_pos(BODY_MOON, p.tBurn), body_pos(BODY_EARTH, p.tBurn));
    check_window(BODY_EARTH, BODY_MOON, r0, rT, gm, wrap_angle(ang_of(pm) - ang_of(pc)), "moon");
}

TEST(transfer_leo_to_mars) {
    static World w;
    TransferPlan p;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 1.0);
    double rE = g_bodies[BODY_EARTH].orbitRadius, rM = g_bodies[BODY_MARS].orbitRadius;
    double gmS = g_bodies[BODY_SUN].gm;
    Vec2d pe, pm;
    clock_t c0 = clock();
    CHECK(transfer_plan(&w, ci, BODY_MARS, &p));
    printf("  [mars] plan %.1f ms: burn in %.0f s (%.1f d), dv %.1f, burn %.1f s, capture %.1f, "
           "peri alt %.0f m (goal %.0f), arrive +%.2e s, enc %d, why '%s'\n",
           1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC, p.tBurn - w.time,
           (p.tBurn - w.time) / 86400.0, p.dv, p.burnTime, p.dvCapture, p.altArrive,
           p.rpGoal - g_bodies[BODY_MARS].radius, p.tArrive - w.time, p.encounter, p.why);
    CHECK(p.ok && p.legKind == LEG_SIBLING && p.legTarget == BODY_MARS);
    CHECK(p.encounter);
    CHECK(p.dv > 500.0 && p.dv < 1200.0);
    CHECK_NEAR(fabs(p.rpArrive), p.rpGoal, 0.05 * (p.rpGoal - transfer_safe_radius(BODY_MARS)));
    pe = body_pos(BODY_EARTH, p.tBurn);
    pm = body_pos(BODY_MARS, p.tBurn);
    check_window(BODY_SUN, BODY_MARS, rE, rM, gmS, wrap_angle(ang_of(pm) - ang_of(pe)), "mars");
}

TEST(transfer_moon_to_earth) {
    static World w;
    TransferPlan p;
    int ci = nav_test_orbit(&w, BODY_MOON, 8000.0, 2.0);
    clock_t c0 = clock();
    CHECK(transfer_plan(&w, ci, BODY_EARTH, &p));
    printf("  [moon->earth] plan %.1f ms: burn in %.0f s, dv %.1f, capture %.1f, peri alt %.0f m "
           "(goal %.0f), exit +%.0f s, peri +%.0f s\n",
           1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC, p.tBurn - w.time, p.dv, p.dvCapture,
           p.altArrive, p.rpGoal - g_bodies[BODY_EARTH].radius, p.tArrive - w.time,
           p.tPeri - w.time);
    CHECK(p.ok && p.legKind == LEG_PARENT && p.legTarget == BODY_EARTH);
    CHECK(p.dv > 50.0 && p.dv < 600.0);
    CHECK(p.rpArrive <= p.rpGoal + 1.0 && p.rpArrive > transfer_safe_radius(BODY_EARTH));
}

TEST(transfer_refusals_and_legs) {
    static World w;
    TransferPlan p;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.0);
    CHECK(!transfer_plan(&w, ci, BODY_SUN, &p));
    printf("  [sun] why '%s'\n", p.why);
    transfer_plan(&w, ci, BODY_PHOBOS, &p);
    CHECK(p.legTarget == BODY_MARS && p.multiLeg);
    transfer_plan(&w, ci, BODY_EARTH, &p);
    CHECK(p.ok && p.legKind == LEG_LOCAL);
}

TEST(transfer_incremental_cost) {
    static World w;
    static TransferJob j;
    static const int targets[3] = { BODY_MARS, BODY_MOON, BODY_PHOBOS };
    int ti;
    for (ti = 0; ti < 3; ti++) {   // sliced like the autopilot: AP_PLAN_UNITS (2) a frame
        int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 1.0), slices = 0;
        double ms = 0.0, worst = 0.0;
        transfer_begin(&j, &w, ci, targets[ti], 0.0);
        for (;;) {
            double f0 = nav_ms(), fm;
            int done = transfer_step(&j, 2);
            fm = nav_ms() - f0;
            ms += fm;
            slices++;
            if (fm > worst) worst = fm;
            if (done) break;
        }
        printf("  [cost] %s plan: %d units in %d slices, %.2f ms total, worst slice %.3f ms (host)\n",
               g_bodies[targets[ti]].name, j.units, slices, ms, worst);
        CHECK(j.plan.ok);
        CHECK(j.units < 2000);
    }
}
