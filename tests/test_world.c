// test_world.c - staging splits (decoupler, fairing), EVA walk/flag/board, rails warp,
// and a physics_step timing for a 40-part craft.
#include <math.h>
#include <stdio.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/physics.h"

// Put craft ci on a circular orbit `alt` m above Earth's mean radius, nose prograde-ish.
static void circular(World *w, int ci, double alt) {
    const Body *e = &g_bodies[BODY_EARTH];
    tf_place(w, ci, BODY_EARTH, 0.3, alt, 0, 0.0, sqrt(e->gm / (e->radius + alt)));
    w->crafts[ci].sas = 1;
}

static double craft_dist(const World *w, int a, int b) {
    return v2d_len(v2d_sub(w->crafts[a].pos, w->crafts[b].pos));
}

TEST(world_decoupler_makes_two_crafts) {
    static World w;
    Craft bp;
    int pod, d, ci, other = -1, i, sep;
    double m0, d0, d1;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    d = blueprint_attach(&bp, P_DECOUPLER_2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_2x2, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    circular(&w, ci, 40000.0);
    m0 = (double)w.crafts[ci].mass;
    world_stage(&w);
    sep = tf_events(&w, EV_SEPARATE, 1);
    world_step(&w, TF_DT);
    w.nevents = 0;
    CHECK(sep == 1);
    CHECK(tf_count(&w, -1) == 2);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive && i != w.active) other = i;
    CHECK(w.active == ci && tf_find(&w.crafts[ci], P_PROBE) >= 0);
    CHECK(other >= 0);
    if (other < 0) return;
    CHECK(w.crafts[other].kind == CRAFT_DEBRIS);
    CHECK(tf_find(&w.crafts[other], P_TANK_2x2) >= 0);
    CHECK(tf_find(&w.crafts[ci], P_TANK_2x2) < 0);
    CHECK_NEAR((double)(w.crafts[ci].mass + w.crafts[other].mass), m0, 1.0);
    d0 = craft_dist(&w, ci, other);
    tf_run(&w, 2.0);
    d1 = craft_dist(&w, ci, other);
    printf("  decoupler: crafts %d, gap %.2f -> %.2f m in 2 s\n", tf_count(&w, -1), d0, d1);
    CHECK_MSG(d1 > d0 + 0.5, "pieces did not separate (%.2f -> %.2f m)", d0, d1);
}

TEST(world_fairing_splits_and_unshields) {
    static World w;
    Craft bp;
    int probe, f, ci, i, k, fp, pay, halves = 0, flips = 0, n0, hi[2] = { -1, -1 };
    double gap0, gap1;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_1x1, f, ATT_TOP, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_FAIRING_SHELL, f, ATT_SIDE_L, 0.0f, 1) >= 0);   // + its twin
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    circular(&w, ci, 40000.0);
    n0 = w.crafts[ci].nparts;
    pay = tf_find(&w.crafts[ci], P_TANK_1x1);
    CHECK(pay >= 0 && (w.crafts[ci].parts[pay].state & PS_SHIELDED));
    CHECK(n0 == 6);
    for (k = 0; k < 4; k++) { // fire stages until the shell halves have gone
        if (tf_find(&w.crafts[ci], P_FAIRING_SHELL) < 0) break;
        world_stage(&w);
    }
    world_step(&w, TF_DT);
    w.nevents = 0;
    fp = tf_find(&w.crafts[ci], P_FAIRING_2);
    CHECK(fp >= 0 && tf_find(&w.crafts[ci], P_FAIRING_SHELL) < 0); // base stays, shell gone
    CHECK(w.crafts[ci].nparts == n0 - 2);
    pay = tf_find(&w.crafts[ci], P_TANK_1x1);
    CHECK(pay >= 0 && !(w.crafts[ci].parts[pay].state & PS_SHIELDED));
    CHECK(tf_count(&w, CRAFT_DEBRIS) == 2);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w.crafts[i];
        if (!c->alive || c->kind != CRAFT_DEBRIS) continue;
        if (c->nparts == 1 && (c->parts[0].state & PS_HALF) && c->parts[0].def == P_FAIRING_SHELL) {
            if (halves < 2) hi[halves] = i;
            halves++;
            flips += c->parts[0].flip;
        }
    }
    CHECK(halves == 2 && flips == 1); // one right half, one left half
    if (halves != 2) return;
    gap0 = v2d_len(v2d_sub(w.crafts[hi[0]].pos, w.crafts[hi[1]].pos));
    tf_run(&w, 2.0);
    gap1 = v2d_len(v2d_sub(w.crafts[hi[0]].pos, w.crafts[hi[1]].pos));
    CHECK_MSG(gap1 > gap0 + 4.0, "halves gap %.2f -> %.2f m", gap0, gap1);   // pushed apart ~2 m/s each
    printf("  fairing: debris %d, halves %d\n", tf_count(&w, CRAFT_DEBRIS), halves);
}

TEST(world_eva_walk_flag_board) {
    static World w;
    Craft bp;
    int rocket, astro, boarded = 0, i;
    double a0, a1, R = g_bodies[BODY_EARTH].radius;
    Vec2d r;
    // A pod with a chute standing on the pad: the hatch is within reach from the ground.
    // (The 360 N jetpack cannot lift a 90 kg astronaut on Earth, so the pod of a tall
    // rocket cannot be reached from the ground.)
    blueprint_clear(&bp);
    blueprint_attach(&bp, P_CHUTE, blueprint_place_root(&bp, P_POD1), ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    astro = world_eva(&w);
    CHECK(astro >= 0 && w.active == astro);
    if (astro < 0) return;
    CHECK(w.crafts[astro].kind == CRAFT_ASTRONAUT && w.crafts[rocket].crew == 0);
    CHECK(world_eva(&w) < 0); // an astronaut cannot EVA
    tf_run(&w, 0.5);
    CHECK(w.crafts[astro].grounded);
    r = tf_rel_pos(&w, astro);
    a0 = atan2(r.y, r.x);
    w.crafts[astro].evaWalkDir = 1;
    tf_run(&w, 4.0);
    w.crafts[astro].evaWalkDir = 0;
    tf_run(&w, 0.5);
    r = tf_rel_pos(&w, astro);
    a1 = atan2(r.y, r.x);
    printf("  EVA walk: %.2f m along the surface, alt %.2f m\n", (a1 - a0) * R,
           v2d_len(r) - R - terrain_height(BODY_EARTH, a1));
    CHECK_MSG(fabs(a1 - a0) * R > 4.5, "walked only %.2f m", fabs(a1 - a0) * R);
    CHECK(w.crafts[astro].alive && w.crafts[astro].grounded);
    CHECK(world_board(&w) == 0); // too far from the pod
    CHECK(world_plant_flag(&w) == 1);
    CHECK(w.nflags == 1 && w.flags[0].body == BODY_EARTH);
    CHECK_NEAR(w.flags[0].ang, a1, 1e-4);
    CHECK(tf_events(&w, EV_FLAG, 1) == 1);
    w.crafts[astro].evaWalkDir = -1; // walk back and climb in
    for (i = 0; i < 600 && !boarded; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
        boarded = world_board(&w);
    }
    CHECK(boarded);
    CHECK(w.active == rocket && w.crafts[rocket].crew == 1);
    CHECK(tf_count(&w, CRAFT_ASTRONAUT) == 0);
    CHECK(w.crafts[rocket].alive && w.crafts[rocket].nparts == bp.nparts);
}

TEST(world_rails_warp_keeps_orbit) {
    static World w;
    Craft bp;
    Orbit o0, o1;
    int pod, ci;
    const Body *e = &g_bodies[BODY_EARTH];
    double tEnd, da, drp;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    circular(&w, ci, 35000.0);
    world_step(&w, TF_DT);
    orbit_from_state(&o0, BODY_EARTH, e->gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time);
    CHECK(world_clamp_warp(&w, 8) == 8); // 1000x is allowed up here
    w.warpIndex = 8;
    tEnd = w.time + 10.0 * o0.period;
    while (w.time < tEnd && w.warpIndex == 8) {
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    CHECK(w.warpIndex == 8 && w.crafts[ci].onRails);
    w.warpIndex = 0;
    world_step(&w, TF_DT);
    orbit_from_state(&o1, BODY_EARTH, e->gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time);
    da = fabs(o1.a - o0.a) / o0.a;
    drp = fabs(o1.rp - o0.rp) / o0.rp;
    printf("  rails: %.1f orbits, sma change %.2e, periapsis change %.2e\n",
           (w.time - (tEnd - 10.0 * o0.period)) / o0.period, da, drp);
    CHECK(w.time >= tEnd);
    CHECK_MSG(da < 1e-3, "sma drifted %.3e", da);
    CHECK_MSG(drp < 1e-3, "periapsis drifted %.3e", drp);
    CHECK(w.crafts[ci].alive && !w.crafts[ci].onRails);
}

// 40 parts: Canopy / Acorn Pod / Splitter 2m / 12 x (Tank 2x2 + 2 fins) / Heron.
TEST(world_physics_step_timing_40_parts) {
    static World w;
    Craft bp;
    int pod, cur, i, ci, n = 3000;
    clock_t t0;
    double us;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    cur = blueprint_attach(&bp, P_DECOUPLER_2, pod, ATT_BOTTOM, 0.0f, 0);
    for (i = 0; i < 12; i++) {
        cur = blueprint_attach(&bp, P_TANK_2x2, cur, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&bp, P_FIN, cur, ATT_SIDE_R, 0.0f, 1);
    }
    blueprint_attach(&bp, P_ENG_HERON, cur, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    CHECK(bp.nparts == 40);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 5000.0, 1, 200.0, 30.0);
    w.crafts[ci].rot += 0.1;
    world_stage(&w);
    w.crafts[ci].throttle = 1.0f;
    w.crafts[ci].sas = 1;
    t0 = clock();
    for (i = 0; i < n; i++) {
        physics_step(&w, ci, w.time, TF_DT);
        w.time += TF_DT;
        w.nevents = 0;
    }
    us = (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / n;
    printf("  physics_step, %d parts in atmosphere (alt %.0f m): %.2f us/step\n",
           w.crafts[ci].nparts, (double)w.crafts[ci].altitude, us);
    CHECK(w.crafts[ci].alive && w.crafts[ci].nparts == 40);
    CHECK(w.crafts[ci].altitude > 1000.0f && w.crafts[ci].altitude < 30000.0f);
    CHECK_MSG(us < 25.0, "physics_step %.2f us (target < 25)", us);
}

// Letting go of walk stops the astronaut within a step, not a skate: on the Moon plain
// friction alone (mu 0.8 x 1.62 m/s^2) used to slide it ~1.5 m on, so it could not stop
// under a ladder (found by tools/emu/ladder_climb.txt, 2026-12-01).
TEST(world_eva_walk_release_stops_short) {
    static World w;
    Craft bp;
    int rocket, astro, body;
    for (body = 0; body < 2; body++) {
        int b = body ? BODY_MOON : BODY_EARTH;
        double R = g_bodies[b].radius, a0, a1, a2;
        Vec2d r;
        blueprint_clear(&bp);
        blueprint_place_root(&bp, P_POD1);
        blueprint_autostage(&bp);
        rocket = tf_spawn(&w, &bp);
        tf_place(&w, rocket, b, 0.7, 1.0, 1, 0.0, 0.0);
        tf_run(&w, 3.0);
        astro = world_eva(&w);
        CHECK(astro >= 0);
        if (astro < 0) return;
        tf_run(&w, 2.0);
        CHECK(w.crafts[astro].grounded);
        r = tf_rel_pos(&w, astro);
        a0 = atan2(r.y, r.x);
        w.crafts[astro].evaWalkDir = 1;
        tf_run(&w, 1.0);
        w.crafts[astro].evaWalkDir = 0;
        r = tf_rel_pos(&w, astro);
        a1 = atan2(r.y, r.x);
        tf_run(&w, 3.0);
        r = tf_rel_pos(&w, astro);
        a2 = atan2(r.y, r.x);
        printf("  %s: walked %.2f m, slid %.2f m after letting go\n", g_bodies[b].name,
               fabs(a1 - a0) * R, fabs(a2 - a1) * R);
        CHECK_MSG(fabs(a1 - a0) * R > 1.0, "walked only %.2f m", fabs(a1 - a0) * R);
        CHECK_MSG(fabs(a2 - a1) * R < 0.4, "%s: slid %.2f m", g_bodies[b].name, fabs(a2 - a1) * R);
        CHECK(w.crafts[astro].grounded && v2d_len(tf_rel_vel(&w, astro)) < 0.05);
    }
}
