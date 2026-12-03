// test_design_info.c - what the builder says about a design (source/sim/design_info.c) and the jets
// in the delta-v sum (craft_stats.c): BUG-1, BUG-7, BUILD-1, BUILD-3 (2026-12-03).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_plane.h"
#include "sim/blueprint.h"
#include "sim/design_info.h"

// Jets breathe air: no rocket delta-v. Their thrust still counts for the lift-off TWR.
TEST(dinfo_jet_has_no_rocket_dv) {
    static Craft bp;
    float dv[8], sl[8], twr[8];
    char t[24];
    tp_plane(&bp);
    int n = craft_stage_stats2(&bp, 9.81f, dv, sl, twr, 8);
    CHECK(n >= 1);
    for (int s = 0; s < n; s++) CHECK_MSG(dv[s] == 0.0f && sl[s] == 0.0f, "stage %d: %.0f m/s", s, (double)dv[s]);
    float m = 0.0f;
    for (int i = 0; i < bp.nparts; i++) m += part_mass(&bp.parts[i]);
    CHECK_NEAR(twr[0], g_parts[P_JET_S].thrust / (m * 9.81f), 1e-3);
    CHECK(design_only_jets(&bp));
    int s = -1;
    for (int i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_JET_S) s = bp.parts[i].stage;
    design_stage_text(&bp, s, dv[s], t, sizeof t);
    CHECK_MSG(strcmp(t, "AIR-BREATHING") == 0, "%s", t);
}

// A jet beside a rocket engine: the sum is the rocket's alone, and the tank is still its fuel.
TEST(dinfo_jet_beside_rocket) {
    static Craft a, b;
    float da[8], db[8], tw[8];
    for (int k = 0; k < 2; k++) {
        Craft *bp = k ? &b : &a;
        blueprint_clear(bp);
        int pod = blueprint_place_root(bp, P_POD1);
        int t1 = blueprint_attach(bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ENG_KESTREL, t1, ATT_BOTTOM, 0.0f, 0);
        // the same hull twice, the side clamps carry either jets or plain weight of the same mass
        blueprint_autostage(bp);
    }
    int n = craft_stage_stats(&a, 9.81f, da, tw, 8);
    CHECK(n >= 1 && da[0] > 1000.0f);
    int t = tf_find(&b, P_TANK_1x4);
    CHECK(blueprint_attach(&b, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 1) >= 0);
    for (int i = 0; i < b.nparts; i++)
        if (b.parts[i].def == P_SIDESEP)
            CHECK(blueprint_attach(&b, P_JET_S, i, b.parts[i].flip ? ATT_SIDE_L : ATT_SIDE_R, 0.0f, 0) >= 0);
    for (int i = 0; i < b.nparts; i++) b.parts[i].stage = g_parts[b.parts[i].def].stageable ? 0 : -1;
    for (int i = 0; i < b.nparts; i++)
        if (b.parts[i].def == P_SIDESEP) b.parts[i].stage = 1;
    craft_stage_stats(&b, 9.81f, db, tw, 8);
    CHECK_MSG(db[0] > 0.0f && db[0] < da[0], "with jets %.0f, rocket alone %.0f", (double)db[0], (double)da[0]);
    CHECK(!design_only_jets(&b));
}

TEST(dinfo_stage_text) {
    static Craft bp;
    float dv[8], tw[8];
    char t[24];
    tf_ref2(&bp);
    int n = craft_stage_stats(&bp, 9.81f, dv, tw, 8), withDv = 0, blank = 0;
    for (int s = 0; s < n; s++) {
        char want[24];
        design_stage_text(&bp, s, dv[s], t, sizeof t);
        snprintf(want, sizeof want, "%.0f m/s", (double)dv[s]);
        if (dv[s] > 0.5f) { CHECK_MSG(strcmp(t, want) == 0, "%s", t); withDv++; }
        else { CHECK_MSG(t[0] == 0, "stage %d says %s", s, t); blank++; }
    }
    CHECK_MSG(withDv == 2 && blank >= 1, "%d stages with delta-v, %d without", withDv, blank);
    for (int i = 0; i < bp.nparts; i++) bp.parts[i].fuel = 0.0f;
    int eng = tf_find(&bp, P_ENG_HERON);
    craft_stage_stats(&bp, 9.81f, dv, tw, 8);
    design_stage_text(&bp, bp.parts[eng].stage, dv[bp.parts[eng].stage], t, sizeof t);
    CHECK_MSG(strcmp(t, "NO FUEL") == 0, "%s", t);
}

// The marks: centre of mass = the one the sim flies with; the thrust line follows the engines.
TEST(dinfo_marks) {
    static Craft bp;
    static Craft c;
    float x, y, tx, ty, dir;
    blueprint_clear(&bp);
    CHECK(!design_com(&bp, &x, &y) && !design_thrust(&bp, &tx, &ty, &dir));
    tf_ref2(&bp);
    c = bp;
    craft_recompute(&c);
    CHECK(design_com(&bp, &x, &y));
    CHECK_NEAR(x, c.com.x, 1e-3);
    CHECK_NEAR(y, c.com.y, 1e-3);
    CHECK(design_thrust(&bp, &tx, &ty, &dir));
    int h = tf_find(&bp, P_ENG_HERON);   // the bottom engine fires first, not the Lumen above it
    CHECK_NEAR(tx, 0.0, 1e-4);
    CHECK_NEAR(ty, bp.parts[h].y - part_h(&bp.parts[h]) * 0.5f, 1e-4);
    CHECK(dir > 0.0f);
    bp.parts[h].inv = 1;   // upside down (a docked half): its nozzle is up and it pushes down
    CHECK(design_thrust(&bp, &tx, &ty, &dir) && dir < 0.0f);
    CHECK_NEAR(ty, bp.parts[h].y + part_h(&bp.parts[h]) * 0.5f, 1e-4);
    bp.parts[h].inv = 0;
    // one booster on the right only: mass and push both move right, the push further
    int t = tf_find(&bp, P_TANK_2x8);
    int s = blueprint_attach(&bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 0);
    int b = blueprint_attach(&bp, P_SRB_S, s, ATT_SIDE_R, 0.0f, 0);
    CHECK(s >= 0 && b >= 0);
    blueprint_autostage(&bp);
    float x2, tx2;
    CHECK(design_com(&bp, &x2, &y) && design_thrust(&bp, &tx2, &ty, &dir));
    CHECK_MSG(x2 > 0.01f && tx2 > x2, "com x %.2f thrust x %.2f", (double)x2, (double)tx2);
}

// BUG-7: an engine that reaches below the deployed feet. Checked against a real landing below.
static void lander(Craft *bp, int eng, float legOff, int below) {
    blueprint_clear(bp);
    int pod = blueprint_place_root(bp, P_PROBE);
    int t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, legOff, 1);
    int e = blueprint_attach(bp, eng, t, ATT_BOTTOM, 0.0f, 0);
    if (below) {   // a booster stage under the lander, dropped before it lands
        int d = blueprint_attach(bp, P_DECOUPLER_2, e, ATT_BOTTOM, 0.0f, 0);
        int t2 = blueprint_attach(bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    }
    blueprint_autostage(bp);
}

TEST(dinfo_leg_gap) {
    static Craft bp;
    lander(&bp, P_ENG_WREN, -0.5f, 0);     // a short engine: the feet reach further down
    CHECK_MSG(design_leg_gap(&bp) == 0.0f, "short engine: %.2f", (double)design_leg_gap(&bp));
    lander(&bp, P_ENG_WREN, -0.5f, 1);     // the booster below drops away: still no warning
    CHECK_MSG(design_leg_gap(&bp) == 0.0f, "with a booster: %.2f", (double)design_leg_gap(&bp));
    lander(&bp, P_ENG_LUMEN, 0.3f, 0);     // a long nozzle, legs high up
    float gap = design_leg_gap(&bp);
    int e = tf_find(&bp, P_ENG_LUMEN), l = tf_find(&bp, P_LEGS);
    Part leg = bp.parts[l];
    leg.anim = 1.0f;
    float want = part_leg_foot(&leg).y - (bp.parts[e].y - part_h(&bp.parts[e]) * 0.5f);
    CHECK_MSG(gap > 0.1f, "long engine: %.2f", (double)gap);
    CHECK_NEAR(gap, want, 1e-4);
    lander(&bp, P_ENG_LUMEN, 0.3f, 1);
    CHECK_NEAR(design_leg_gap(&bp), want, 1e-4);
    tf_ref2(&bp);                        // no legs, no warning
    CHECK(design_leg_gap(&bp) == 0.0f);
}
