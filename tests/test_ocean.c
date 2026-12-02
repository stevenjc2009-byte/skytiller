// test_ocean.c - FEAT-7: Earth's sea. Crafts float, splash down slowly = landed, hit the
// water too fast = broken, the land is unchanged, an astronaut swims.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/eva.h"

// An Earth angle with sea >= 60 m deep for 300 m around (sea = 1) or dry land >= 40 m above
// the sea for 300 m around and away from the pad (sea = 0).
static double find_site(int sea) {
    double R = g_bodies[BODY_EARTH].radius, a;
    for (a = 0.2; a < 6.2; a += 0.0007) {
        int ok = 1, k;
        if (fabs(remainder(a - TERRAIN_PAD_ANGLE, SKY_TAU)) * R < 3000.0) continue;
        for (k = -6; k <= 6 && ok; k++) {
            double h = terrain_height(BODY_EARTH, a + (double)k * 50.0 / R);
            double sl = terrain_sea_level(BODY_EARTH);
            ok = sea ? h < sl - 60.0 : h > sl + 40.0;
        }
        if (ok) return a;
    }
    return -1.0;
}

static void pod_only(Craft *bp) {
    blueprint_clear(bp);
    blueprint_place_root(bp, P_POD1);
    blueprint_autostage(bp);
}

// com height above sea level (m)
static double above_sea(const World *w, int ci) {
    return v2d_len(tf_rel_pos(w, ci)) - g_bodies[BODY_EARTH].radius - terrain_sea_level(BODY_EARTH);
}

// Drop a lone pod from `alt` m above the sea at vr (m/s, < 0 down), run `sec`. Counts events.
static int drop_pod(World *w, double ang, double alt, double vr, double sec, int *ex, int *landed) {
    Craft bp;
    int ci, i, n = (int)(sec * 60.0);
    pod_only(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, BODY_EARTH, ang, alt + terrain_sea_level(BODY_EARTH), 0, vr, 0.0);
    *ex = *landed = 0;
    for (i = 0; i < n; i++) {
        world_step(w, TF_DT);
        *ex += tf_events(w, EV_EXPLODE, 0);
        *landed += tf_events(w, EV_LANDED, 0);
        w->nevents = 0;
    }
    return ci;
}

TEST(ocean_sea_level_api) {
    double s = find_site(1), l = find_site(0);
    CHECK_MSG(s > 0.0 && l > 0.0, "sites sea %g land %g", s, l);
    CHECK(terrain_sea_level(BODY_EARTH) > -400.0 && terrain_sea_level(BODY_EARTH) < -200.0);
    CHECK(terrain_sea_level(BODY_MOON) <= TERRAIN_NO_SEA && terrain_sea_level(BODY_MARS) <= TERRAIN_NO_SEA);
    CHECK(terrain_sea_at(BODY_EARTH, s) && !terrain_sea_at(BODY_EARTH, l));
    CHECK(!terrain_sea_at(BODY_EARTH, TERRAIN_PAD_ANGLE));   // the pad is dry
    CHECK(fabs(terrain_surface(BODY_EARTH, s) - terrain_sea_level(BODY_EARTH)) < 1e-9);
    CHECK(fabs(terrain_surface(BODY_EARTH, l) - terrain_height(BODY_EARTH, l)) < 1e-9);
    CHECK(fabs(terrain_surface(BODY_MOON, 1.0) - terrain_height(BODY_MOON, 1.0)) < 1e-9);
}

// A capsule set down on the sea floats (com within half its height of the waterline, part of
// it under water), stops bobbing, and counts as splashed down (LANDED, floating).
TEST(ocean_capsule_floats) {
    static World w;
    double ang = find_site(1), lo = 1e9, hi = -1e9;
    int ci, ex, landed, i;
    ci = drop_pod(&w, ang, 0.5, 0.0, 20.0, &ex, &landed);
    for (i = 0; i < 300; i++) {   // the last 5 s: how much does it still bob?
        double h;
        world_step(&w, TF_DT);
        w.nevents = 0;
        h = above_sea(&w, ci);
        if (h < lo) lo = h;
        if (h > hi) hi = h;
    }
    printf("  pod afloat: com %.3f m above the sea (bob %.4f m), speed %.3f m/s, tilt %.3f rad\n", hi, hi - lo,
           v2d_len(tf_rel_vel(&w, ci)), fabs(wrap_angle(w.crafts[ci].rot - (ang - SKY_PI * 0.5))));
    CHECK(w.crafts[ci].alive && ex == 0);
    CHECK_MSG(lo > -0.5 && hi < 0.6, "pod com %.3f..%.3f m from the waterline", lo, hi);
    CHECK_MSG(hi - lo < 0.02, "still bobbing %.3f m", hi - lo);
    CHECK(w.crafts[ci].floating && w.crafts[ci].grounded);
    CHECK_MSG(landed == 1, "LANDED fired %d times", landed);
    CHECK(fabsf(w.crafts[ci].altitude) < 0.6f);   // altitude is above the sea
}

// Under-chute speeds (< 2.5 x crash tolerance = 20 m/s for the pod) splash down; faster breaks it.
TEST(ocean_splashdown_speeds) {
    static World w;
    double ang = find_site(1);
    static const double sp[] = {6.0, 12.0, 18.0, 25.0, 40.0};
    int k;
    for (k = 0; k < 5; k++) {
        int ci, ex, landed;
        ci = drop_pod(&w, ang, 3.0, -sp[k], 25.0, &ex, &landed);
        printf("  splash %.0f m/s: explosions %d, LANDED %d, floating %d\n", sp[k], ex, landed,
               w.crafts[ci].alive && w.crafts[ci].floating);
        if (sp[k] < 20.0) {
            CHECK_MSG(ex == 0 && landed == 1 && w.crafts[ci].floating, "%.0f m/s did not splash down", sp[k]);
        } else {
            CHECK_MSG(ex >= 1, "%.0f m/s survived the water", sp[k]);
        }
    }
}

// The same pod onto dry Earth land: ground rules as before (tolerance 8 m/s, no water).
TEST(ocean_land_unchanged) {
    static World w;
    double ang = find_site(0);
    Craft bp;
    int ci, ex = 0, landed = 0, i, wetSeen = 0;
    pod_only(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, ang, 2.0, 1, -3.0, 0.0);
    for (i = 0; i < 600; i++) {
        world_step(&w, TF_DT);
        ex += tf_events(&w, EV_EXPLODE, 0);
        landed += tf_events(&w, EV_LANDED, 0);
        w.nevents = 0;
        wetSeen |= w.crafts[ci].floating;
    }
    CHECK(ex == 0 && landed == 1 && w.crafts[ci].grounded && !wetSeen);
    tf_place(&w, ci, BODY_EARTH, ang, 3.0, 1, -12.0, 0.0);   // 12 m/s > 8: breaks on land
    ex = 0;
    for (i = 0; i < 120; i++) {
        world_step(&w, TF_DT);
        ex += tf_events(&w, EV_EXPLODE, 0);
        w.nevents = 0;
    }
    CHECK_MSG(ex >= 1, "12 m/s onto land did not break the pod");
}

// An astronaut getting out of a floating capsule swims: stays at the surface, upright-ish.
TEST(ocean_astronaut_floats) {
    static World w;
    double ang = find_site(1), lo = 1e9, hi = -1e9;
    int ci, ex, landed, a, i;
    ci = drop_pod(&w, ang, 0.5, 0.0, 12.0, &ex, &landed);
    CHECK(w.crafts[ci].crew > 0);
    a = world_eva(&w);
    CHECK(a >= 0);
    if (a < 0) return;
    for (i = 0; i < 60 * 10; i++) {
        double h;
        world_step(&w, TF_DT);
        w.nevents = 0;
        h = above_sea(&w, a);
        if (i > 300 && h < lo) lo = h;
        if (i > 300 && h > hi) hi = h;
    }
    printf("  astronaut afloat: com %.3f..%.3f m above the sea\n", lo, hi);
    CHECK(w.crafts[a].alive && w.crafts[a].floating);
    // 1.4 m tall: chest deep or deeper, but the head stays out (was standing 23% deep)
    CHECK_MSG(lo > -0.55 && hi < -0.05, "astronaut com %.3f..%.3f m", lo, hi);
    w.active = a;
    CHECK_MSG(world_plant_flag(&w) == 0 && w.nflags == 0, "a flag planted while swimming");
    CHECK_MSG(world_board(&w) == 1, "the swimmer cannot get back into the capsule");
}
