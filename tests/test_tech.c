// test_tech.c - TECH items: physics-warp freezing of far crafts (orbits stay right, landed
// crafts stay still, benchmark), per-body ambient temperature, limit counters, debris dots.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "core/limits.h"
#include "sim/bodies.h"
#include "sim/heat.h"
#include "sim/orbit.h"
#include "render/fx_int.h"
#include "render/lod.h"

static void probe_bp(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
}

static int add_craft(World *w, const Craft *bp) {
    Craft c;
    blueprint_spawn(bp, &c, 0.0, 0, 0);
    return world_add_craft(w, &c);
}

// Active craft on a 35 km Earth orbit; nOrb far crafts on other orbits, nGnd far crafts
// dropped on the ground at other angles with a slow slide (they settle and park).
static void build_world(World *w, int nOrb, int nGnd) {
    Craft bp;
    const Body *e = &g_bodies[BODY_EARTH];
    int act, i, ci;
    probe_bp(&bp);
    act = tf_spawn(w, &bp);
    tf_place(w, act, BODY_EARTH, 0.3, 35000.0, 0, 0.0, sqrt(e->gm / (e->radius + 35000.0)));
    for (i = 0; i < nOrb; i++) {
        double alt = 40000.0 + 3000.0 * i;
        ci = add_craft(w, &bp);
        tf_place(w, ci, BODY_EARTH, 0.9 + 0.25 * i, alt, 0, 0.0, sqrt(e->gm / (e->radius + alt)));
    }
    for (i = 0; i < nGnd; i++) {
        ci = add_craft(w, &bp);
        tf_place(w, ci, BODY_EARTH, 2.0 + 0.1 * i, 2.0, 1, 0.0, 0.3);
    }
}

static void warp_frames(World *w, int n) {
    int i;
    w->warpIndex = 3;   // 4x physics warp
    for (i = 0; i < n; i++) {
        world_step(w, TF_DT);
        w->nevents = 0;
        w->warpIndex = 3;
    }
}

TEST(tech_warp_freeze_keeps_far_orbits_and_landed_still) {
    static World a, b;   // a = freeze on, b = old behaviour
    int i, orbits = 0, landed = 0;
    double worst = 0.0, drift = 0.0;
    build_world(&a, 4, 4);
    for (i = 1; i <= 8; i++) a.crafts[i].parts[0].temp = 800.0f;   // cooling over the warp span must match
    memcpy(&b, &a, sizeof a);
    g_worldFreezeFar = 0;
    tf_run(&b, 3.0);
    warp_frames(&b, 600);   // 10 s of frames at 4x = 40 s of world time
    g_worldFreezeFar = 1;
    tf_run(&a, 3.0);
    warp_frames(&a, 600);
    CHECK_NEAR(a.time, b.time, 1e-6);
    for (i = 1; i <= 4; i++) {   // far orbits: same place as the unfrozen run
        Vec2d d;
        const Craft *c = &a.crafts[i];
        CHECK(c->alive && c->soi == BODY_EARTH);
        d = v2d_sub(tf_rel_pos(&a, i), tf_rel_pos(&b, i));
        if (v2d_len(d) > worst) worst = v2d_len(d);
        orbits += c->onRails;
        CHECK_NEAR(c->parts[0].temp, b.crafts[i].parts[0].temp, 0.5);   // cooling matches to 0.5 K (T1 went on rails a few frames apart)
        CHECK(c->parts[0].temp < 799.0f);
    }
    for (i = 5; i <= 8; i++) {   // far ground crafts: parked, not moving relative to the body
        landed += a.crafts[i].parked;
        drift += fabs(v2d_len(tf_rel_pos(&a, i)) - v2d_len(tf_rel_pos(&b, i)));
        CHECK(a.crafts[i].grounded);
        CHECK(v2d_len(tf_rel_vel(&a, i)) < 0.05);
    }
    printf("  far orbits: worst gap to unfrozen run %.3f m; on rails %d/4; landed parked %d/4 (radial gap %.3f m)\n",
           worst, orbits, landed, drift);
    CHECK_MSG(worst < 25.0, "far orbit gap %.2f m", worst);
    CHECK(orbits == 4);
    CHECK(landed == 4);
    CHECK(a.crafts[0].alive && !a.crafts[0].onRails && !a.crafts[0].parked);   // active: physics
}

// A far craft that has only just touched down (rest counter 0) is frozen on the first warp
// frame; the old code needs 30 still frames, so without the freeze it is still simulated.
TEST(tech_warp_freeze_parks_fresh_far_landing) {
    static World a, b;
    int i;
    build_world(&a, 0, 2);
    g_worldFreezeFar = 0;
    tf_run(&a, 2.0);
    g_worldFreezeFar = 1;
    for (i = 1; i <= 2; i++) { a.crafts[i].restFrames = 0; a.crafts[i].parked = 0; }
    memcpy(&b, &a, sizeof a);
    g_worldFreezeFar = 0;
    warp_frames(&b, 1);
    g_worldFreezeFar = 1;
    warp_frames(&a, 1);
    for (i = 1; i <= 2; i++) CHECK(a.crafts[i].parked && !b.crafts[i].parked);
}

// Same state as the old code for the active craft: freeze must not change it at all.
TEST(tech_warp_freeze_does_not_touch_active_craft) {
    static World a, b;
    build_world(&a, 3, 3);
    memcpy(&b, &a, sizeof a);
    g_worldFreezeFar = 0;
    warp_frames(&b, 300);
    g_worldFreezeFar = 1;
    warp_frames(&a, 300);
    CHECK(a.crafts[0].pos.x == b.crafts[0].pos.x && a.crafts[0].pos.y == b.crafts[0].pos.y);
    CHECK(a.crafts[0].vel.x == b.crafts[0].vel.x && a.crafts[0].vel.y == b.crafts[0].vel.y);
}

// A craft near the active one is never deferred: it still moves every sub-step.
TEST(tech_warp_freeze_near_craft_not_deferred) {
    static World a, b;
    Craft bp;
    int ci;
    build_world(&a, 0, 0);
    probe_bp(&bp);
    ci = add_craft(&a, &bp);
    tf_place(&a, ci, BODY_EARTH, 0.3, 35000.0 + 400.0, 0, 0.0,
             sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 35400.0)));
    memcpy(&b, &a, sizeof a);
    g_worldFreezeFar = 0;
    warp_frames(&b, 200);
    g_worldFreezeFar = 1;
    warp_frames(&a, 200);
    CHECK(v2d_len(v2d_sub(a.crafts[ci].pos, b.crafts[ci].pos)) < 1e-6);
}

static double now_ms(void) { return (double)clock() * 1000.0 / (double)CLOCKS_PER_SEC; }

// ms per 4x physics-warp frame with 24 crafts, freeze off (old) vs on.
static double bench(int freeze, int settleFrames, int reps) {
    static World w;
    double t0, total = 0.0;
    int r, f, frames = 0;
    g_worldFreezeFar = freeze;
    for (r = 0; r < reps; r++) {
        build_world(&w, 11, 12);   // 24 crafts
        tf_run(&w, 1.0);
        for (f = 0; f < settleFrames; f++) { world_step(&w, TF_DT); w.nevents = 0; w.warpIndex = 3; }
        t0 = now_ms();
        for (f = 0; f < 60; f++) { w.warpIndex = 3; world_step(&w, TF_DT); w.nevents = 0; }
        total += now_ms() - t0;
        frames += 60;
    }
    g_worldFreezeFar = 1;
    return total / (double)frames;
}

TEST(tech_warp_freeze_benchmark_24_crafts) {
    double offS, onS, offT, onT;
    offT = bench(0, 0, 40);   // first second of warp right after the crafts appear
    onT = bench(1, 0, 40);
    offS = bench(0, 300, 40);   // settled: everything parked / on rails already
    onS = bench(1, 300, 40);
    printf("  24 crafts, 4x warp, ms per frame: just placed  off %.4f  on %.4f (x%.2f)\n", offT, onT,
           offT / (onT > 1e-9 ? onT : 1e-9));
    printf("                                    settled      off %.4f  on %.4f (x%.2f)\n", offS, onS,
           offS / (onS > 1e-9 ? onS : 1e-9));
    CHECK(onT < offT && onS < offS);
}

// ---- TECH-4: ambient temperature -------------------------------------------------------------
static double amb(int body, double alt, double ang, double pfrac, int avg) {
    Vec2d bp = body_pos(body, 0.0);
    double R = g_bodies[body].radius + alt;
    Vec2d c = v2d_add(bp, v2d(cos(ang) * R, sin(ang) * R));
    return heat_ambient(body, bp, c, pfrac, avg);
}

TEST(tech_ambient_earth_unchanged) {
    // Earth: 260 K in vacuum, 290 K at sea level, linear in pressure, day or night side.
    int k;
    for (k = 0; k < 8; k++) {
        double ang = 0.8 * (double)k;
        CHECK_NEAR(amb(BODY_EARTH, 100.0, ang, 1.0, 0), 290.0, 1e-9);
        CHECK_NEAR(amb(BODY_EARTH, 100.0, ang, 0.5, 0), 275.0, 1e-9);
        CHECK_NEAR(amb(BODY_EARTH, 29000.0, ang, 0.1, 0), 263.0, 1e-9);
    }
    CHECK_NEAR(amb(BODY_EARTH, 100000.0, 3.14159265358979, 0.0, 0), 260.0, 1e-9);   // sunlit vacuum
}

TEST(tech_ambient_per_body) {
    double ve = amb(BODY_VENUS, 0.0, 1.0, 1.0, 0), ea = amb(BODY_EARTH, 0.0, 1.0, 1.0, 0);
    double ma = amb(BODY_MARS, 0.0, 1.0, 1.0, 0);
    double me = amb(BODY_MERCURY, 100000.0, 3.14159265358979, 0.0, 0);   // sunlit vacuum, near the Sun
    double ju = amb(BODY_JUPITER, 500000.0, 3.14159265358979, 0.0, 0);   // sunlit vacuum, far
    double ea_sp = amb(BODY_EARTH, 100000.0, 3.14159265358979, 0.0, 0);
    printf("  surface air: Venus %.0f Earth %.0f Mars %.0f K; sunlit space: Mercury %.0f Earth %.0f Jupiter %.0f K\n",
           ve, ea, ma, me, ea_sp, ju);
    CHECK(ve > 700.0 && ve > ea + 300.0);
    CHECK(ma < ea && ma > 150.0);
    CHECK(me > ea_sp + 100.0);    // closer to the Sun: hotter
    CHECK(ju < ea_sp - 100.0);    // farther: colder
}

TEST(tech_ambient_airless_day_night) {
    int body = BODY_MOON, k, dayK = 0, nightK = 0;
    double hot = -1.0, cold = 1e9, mer = -1.0;
    for (k = 0; k < 64; k++) {
        double t = amb(body, 5.0, 0.0983 * (double)k, 0.0, 0);
        if (t > hot) { hot = t; dayK = k; }
        if (t < cold) { cold = t; nightK = k; }
        t = amb(BODY_MERCURY, 5.0, 0.0983 * (double)k, 0.0, 0);
        if (t > mer) mer = t;
    }
    printf("  Moon ground: day %.0f K (step %d), night %.0f K (step %d); Mercury day %.0f K\n", hot, dayK,
           cold, nightK, mer);
    CHECK(hot > 350.0 && hot < 450.0);
    CHECK(cold < 130.0 && cold > 60.0);
    CHECK(mer > hot + 100.0);   // Mercury is nearer the Sun than the Moon
}

TEST(tech_ambient_space_sun_vs_shadow) {
    Vec2d bp = body_pos(BODY_EARTH, 0.0);
    Vec2d u = v2d_scale(bp, -1.0 / v2d_len(bp));            // toward the Sun
    double R = g_bodies[BODY_EARTH].radius + 100000.0;
    double sun = heat_ambient(BODY_EARTH, bp, v2d_add(bp, v2d_scale(u, R)), 0.0, 0);
    double sh = heat_ambient(BODY_EARTH, bp, v2d_sub(bp, v2d_scale(u, R)), 0.0, 0);
    double side = heat_ambient(BODY_EARTH, bp, v2d_add(bp, v2d(-u.y * R, u.x * R)), 0.0, 0);   // beside: lit
    double avg = heat_ambient(BODY_EARTH, bp, v2d_sub(bp, v2d_scale(u, R)), 0.0, 1);
    printf("  space around Earth: sunlit %.0f K, shadow %.0f K, orbit average %.0f K\n", sun, sh, avg);
    CHECK_NEAR(sun, 260.0, 1e-9);
    CHECK_NEAR(side, 260.0, 1e-9);
    CHECK(sh < sun - 100.0);
    CHECK(avg < sun && avg > sh);
}

TEST(tech_heat_cool_rails_uses_body_temperature) {
    static World w;
    Craft bp;
    int ci;
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_JUPITER, 3.14159265358979, 600000.0, 0, 0.0, 0.0);   // sunlit side, far from the Sun
    w.crafts[ci].parts[0].temp = 290.0f;
    heat_cool_rails(&w, ci, 100.0);
    CHECK_MSG(w.crafts[ci].parts[0].temp < 290.0f, "Jupiter space: %.1f K", (double)w.crafts[ci].parts[0].temp);
    heat_cool_rails(&w, ci, 1.0e7);
    CHECK_MSG(w.crafts[ci].parts[0].temp < 150.0f, "Jupiter space: %.1f K", (double)w.crafts[ci].parts[0].temp);
    tf_place(&w, ci, BODY_MERCURY, 3.14159265358979, 600000.0, 0, 0.0, 0.0);
    w.crafts[ci].parts[0].temp = 290.0f;
    heat_cool_rails(&w, ci, 1.0e7);
    CHECK_MSG(w.crafts[ci].parts[0].temp > 300.0f, "Mercury space: %.1f K", (double)w.crafts[ci].parts[0].temp);
}

// ---- TECH-3: limit counters, debris dots ---------------------------------------------------------
TEST(tech_limit_counters_and_rate_limited_report) {
    unsigned d = 0, f = 0;
    limit_reset();
    CHECK(limit_report_due(10.0, &d, &f) == 0);   // nothing hit: nothing to report
    limit_hit(LIM_DRAW, 3);
    limit_hit(LIM_DRAW, 2);
    limit_hit(LIM_FX, 1);
    CHECK(limit_total(LIM_DRAW) == 5 && limit_total(LIM_FX) == 1);
    CHECK(limit_report_due(10.0, &d, &f) == 1 && d == 5 && f == 1);
    limit_hit(LIM_FX, 4);
    CHECK(limit_report_due(10.5, &d, &f) == 0);   // under a second since the last log: held back
    CHECK(limit_report_due(11.0, &d, &f) == 1 && d == 0 && f == 4);
    CHECK(limit_report_due(20.0, &d, &f) == 0);
    limit_reset();
}

TEST(tech_fx_pool_full_counts_a_hit) {
    int i;
    limit_reset();
    fx_clear();
    for (i = 0; i < FX_MAX; i++)
        fx_alloc(FXT_SMOKE, BODY_EARTH, v2d(0.0, 0.0), v2f(0.0f, 0.0f), 10.0f, 1.0f, 1.0f, 0, 1.0f);
    CHECK(limit_total(LIM_FX) == 0);   // filling to the brim is not a loss
    for (i = 0; i < 7; i++)
        fx_alloc(FXT_SMOKE, BODY_EARTH, v2d(0.0, 0.0), v2f(0.0f, 0.0f), 10.0f, 1.0f, 1.0f, 0, 1.0f);
    CHECK(limit_total(LIM_FX) == 7);
    fx_clear();
    limit_reset();
}

TEST(tech_debris_dot_rule) {
    CHECK(lod_debris_dot(1, 0.4f, 2.0f, 100, 4000) == 1);    // 1.6 px across: a dot
    CHECK(lod_debris_dot(1, 3.0f, 16.0f, 100, 4000) == 0);   // 96 px: full sprites
    CHECK(lod_debris_dot(1, 0.6f, 6.0f, 100, 4000) == 0);    // 7 px, plenty of budget: sprites
    CHECK(lod_debris_dot(1, 0.6f, 6.0f, 3500, 4000) == 1);   // 7 px but the budget is nearly gone
    CHECK(lod_debris_dot(0, 0.4f, 2.0f, 3900, 4000) == 0);   // a real craft is never a dot
}
