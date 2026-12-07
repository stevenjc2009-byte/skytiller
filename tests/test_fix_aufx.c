// test_fix_aufx.c - fixes for three sim bugs found by the physics audit (agent aufx, 2026-12-07):
//  1. dock_merge dropped the second craft's sub-gram carries (fuelOwed, cellDebt, resCarry[]).
//  2. the EVA hatch grace (8 s) must run a fixed 8 s from leaving the hatch, jetpack or not.
//  3. res_idle_span returned NaN for a craft with no orbit that is not parked.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/eva.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include "sim/simint.h"
#include "sim/world_int.h"

static World w;

// ---- 1. dock carries ----

static void dship(Craft *bp, int tank) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
}

// Two ships side by side, each with its own sub-gram carries, merged. Returns the surviving craft (-1: failed).
static int docked_with_carries(int *ibOut) {
    Craft bp, cb;
    int ia, ib, pa, pb, i;
    double R = g_bodies[BODY_EARTH].radius + 200000.0;
    Vec2d axis;
    dship(&bp, P_TANK_1x2);
    ia = tf_spawn(&w, &bp);
    dship(&bp, P_TANK_1x4);
    blueprint_spawn(&bp, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    tf_place(&w, ia, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    tf_place(&w, ib, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    pa = tf_find(&w.crafts[ia], P_DOCK_1);
    pb = tf_find(&w.crafts[ib], P_DOCK_1);
    axis = v2d_rot(v2d(0.0, 1.0), w.crafts[ia].rot);
    w.crafts[ib].rot = w.crafts[ia].rot + SKY_PI;
    w.crafts[ib].pos = v2d_add(w.crafts[ia].pos, v2d_scale(axis, 12.0));
    w.crafts[ia].crew = 1;
    w.crafts[ib].crew = 1;
    craft_recompute(&w.crafts[ia]);
    craft_recompute(&w.crafts[ib]);
    w.crafts[ia].fuelOwed = 0.125;  w.crafts[ib].fuelOwed = 0.25;
    w.crafts[ia].cellDebt = 0.0625; w.crafts[ib].cellDebt = 0.5;
    for (i = 0; i < 6; i++) { w.crafts[ia].resCarry[i] = 0.01 * (i + 1); w.crafts[ib].resCarry[i] = 0.1 * (i + 1); }
    if (!dock_merge(&w, ia, pa, ib, pb)) return -1;
    w.active = ia;
    if (ibOut) *ibOut = ib;
    return ia;
}

static void carries_total(const World *wo, double *fo, double *cd, double rc[6]) {
    int ci, i;
    *fo = 0.0; *cd = 0.0;
    for (i = 0; i < 6; i++) rc[i] = 0.0;
    for (ci = 0; ci < WORLD_MAX_CRAFTS; ci++) {
        const Craft *c = &wo->crafts[ci];
        if (!c->alive) continue;
        *fo += c->fuelOwed;
        *cd += c->cellDebt;
        for (i = 0; i < 6; i++) rc[i] += c->resCarry[i];
    }
}

TEST(fix_aufx_dock_merge_keeps_both_crafts_carries) {
    double fo, cd, rc[6];
    int ia = docked_with_carries(NULL), i;
    CHECK(ia >= 0);
    if (ia < 0) return;
    carries_total(&w, &fo, &cd, rc);
    CHECK_MSG(fabs(fo - 0.375) < 1e-12, "fuelOwed after merge %.6f, want 0.375", fo);
    CHECK_MSG(fabs(cd - 0.5625) < 1e-12, "cellDebt after merge %.6f, want 0.5625", cd);
    for (i = 0; i < 6; i++)
        CHECK_MSG(fabs(rc[i] - 0.11 * (i + 1)) < 1e-12, "resCarry[%d] after merge %.6f, want %.6f", i, rc[i], 0.11 * (i + 1));
    CHECK_MSG(fabs(w.crafts[ia].fuelOwed - 0.375) < 1e-12, "the surviving craft holds fuelOwed %.6f", w.crafts[ia].fuelOwed);
}

TEST(fix_aufx_dock_then_undock_conserves_carries) {
    double fo, cd, rc[6];
    int ia = docked_with_carries(NULL), i, r;
    CHECK(ia >= 0);
    if (ia < 0) return;
    r = world_undock(&w, ia, -1);
    CHECK(r >= 0);
    carries_total(&w, &fo, &cd, rc);
    CHECK_MSG(fabs(fo - 0.375) < 1e-12, "fuelOwed after dock + undock %.6f, want 0.375", fo);
    CHECK_MSG(fabs(cd - 0.5625) < 1e-12, "cellDebt after dock + undock %.6f, want 0.5625", cd);
    for (i = 0; i < 6; i++)
        CHECK_MSG(fabs(rc[i] - 0.11 * (i + 1)) < 1e-12, "resCarry[%d] after dock + undock %.6f, want %.6f", i, rc[i], 0.11 * (i + 1));
}

// ---- 2. EVA grace is a fixed 8 s ----

static void narrow_rocket(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static double fall_peak(World *wo, int astro, int max) {
    double peak = 0.0;
    int i;
    for (i = 0; i < max && wo->crafts[astro].alive && !wo->crafts[astro].grounded; i++) {
        double s = v2d_len(tf_rel_vel(wo, astro));
        if (s > peak) peak = s;
        world_step(wo, TF_DT);
        wo->nevents = 0;
    }
    return peak;
}

// Out of the hatch, jetpack on (up to ~7.5 s of it, hovering / climbing well clear of the ground), then 9 s after
// the hatch a 20 m fall must kill him exactly as in the no-jetpack case.
TEST(fix_aufx_eva_grace_is_fixed_8s_even_with_jetpack) {
    Craft bp;
    int rocket, astro, i;
    double ang, peak, tHatch;
    narrow_rocket(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 3.0);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    tHatch = w.time;
    ang = atan2(tf_rel_pos(&w, astro).y, tf_rel_pos(&w, astro).x);
    tf_place(&w, astro, BODY_EARTH, ang, 1500.0, 1, 0.0, 0.0);
    CHECK_MSG(w.crafts[astro].evaGraceT > tHatch + 7.9 && w.crafts[astro].evaGraceT < tHatch + 8.1,
              "grace ends %.3f s after the hatch, want 8", w.crafts[astro].evaGraceT - tHatch);
    for (i = 0; i < (int)(7.5 / TF_DT); i++) {   // jetpack on inside the window
        w.crafts[astro].throttle = 1.0f;
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    CHECK_MSG(w.crafts[astro].evaGraceT <= tHatch + 8.1, "jetpacking moved the grace end to %.3f s after the hatch",
              w.crafts[astro].evaGraceT - tHatch);
    w.crafts[astro].throttle = 0.0f;
    while (w.time < tHatch + 9.0) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[astro].alive && !w.crafts[astro].grounded);
    ang = atan2(tf_rel_pos(&w, astro).y, tf_rel_pos(&w, astro).x);
    tf_place(&w, astro, BODY_EARTH, ang, 20.0, 1, 0.0, 0.0);
    (void)rocket;
    peak = fall_peak(&w, astro, 60 * 8);
    printf("  EVA grace + jetpack: 9 s after the hatch a 20 m fall hits at %.2f m/s, alive %d\n", peak, w.crafts[astro].alive);
    CHECK_MSG(!w.crafts[astro].alive, "still protected 9 s after the hatch (jetpack extended the grace)");
}

// ---- 3. res_idle_span without an orbit ----

static int solar_ship(void) {
    Craft bp;
    int pod, bat;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    bat = blueprint_attach(&bp, P_BATT_1, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_SOLAR_WING, bat, ATT_SIDE_R, 0.0f, 0);
    blueprint_attach(&bp, P_LIGHT_S, pod, ATT_SIDE_R, 0.0f, 0);
    return tf_spawn(&w, &bp);
}

static int pools_finite(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) if (!isfinite((double)c->parts[i].fuel)) return 0;
    for (i = 0; i < 6; i++) if (!isfinite(c->resCarry[i])) return 0;
    return isfinite(c->cellDebt) && isfinite((double)c->ecIn) && isfinite((double)c->ecOut);
}

TEST(fix_aufx_res_idle_span_without_orbit_is_finite) {
    static const double spans[] = { 1.0, 5.0, 60.0, 3600.0, 1e6 };
    int s, bad = 0;
    for (s = 0; s < 5; s++) {
        int ci = solar_ship(), i;
        Craft *c = &w.crafts[ci];
        for (i = 0; i < c->nparts; i++) if (part_content(c->parts[i].def) != PC_NONE) c->parts[i].fuel = 0.5f * part_cap(&c->parts[i]);
        for (i = 0; i < c->nparts; i++) if (g_parts[c->parts[i].def].kind == PK_LIGHT || g_parts[c->parts[i].def].kind == PK_SOLAR) c->parts[i].state |= PS_DEPLOYED;
        c->parked = 0;
        memset(&c->orbit, 0, sizeof c->orbit);   // never set: no orbit
        res_idle_span(&w, ci, w.time, w.time + spans[s]);
        if (!pools_finite(c)) {
            bad++;
            printf("  span %g: ecIn %g ecOut %g cellDebt %g\n", spans[s], (double)c->ecIn, (double)c->ecOut, c->cellDebt);
        }
    }
    CHECK_MSG(bad == 0, "%d of 5 spans left NaN in the resources of a craft with no orbit", bad);
}
