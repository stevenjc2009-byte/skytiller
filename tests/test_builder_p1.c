// test_builder_p1.c - phase 1 builder fixes: touch slop pick, sea-level delta-v, staging of
// parts added to a hand-staged design.
#include <math.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/craft.h"
#include "sim/parts.h"

// Pod, chute on top, tank, Heron engine below, side clamp on the tank (no symmetry).
static void rocket_with_clamp(Craft *bp, int *tank, int *eng, int *clamp, int *chute) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    *chute = blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    *tank = blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    *eng = blueprint_attach(bp, P_ENG_HERON, *tank, ATT_BOTTOM, 0.0f, 0);
    *clamp = blueprint_attach(bp, P_SIDESEP, *tank, ATT_SIDE_R, 0.0f, 0);
}

TEST(builder_pick_slop_thin_clamp) {
    static Craft bp;
    int tank, eng, clamp, chute;
    float cx, hw;
    rocket_with_clamp(&bp, &tank, &eng, &clamp, &chute);
    CHECK(tank > 0 && eng > 0 && clamp > 0 && chute > 0);
    cx = bp.parts[clamp].x;
    hw = g_parts[P_SIDESEP].w * 0.5f;
    CHECK(hw < 0.2f);                                            // a 0.3 m clamp: ~2 px wide
    CHECK(blueprint_pick(&bp, cx + hw + 0.2f, bp.parts[clamp].y) == -1);       // exact: miss
    CHECK(blueprint_pick_slop(&bp, cx + hw + 0.2f, bp.parts[clamp].y, 0.4f) == clamp);
    CHECK(blueprint_pick_slop(&bp, cx + hw + 0.5f, bp.parts[clamp].y, 0.4f) == -1);  // beyond slop
    CHECK(blueprint_pick_slop(&bp, cx, bp.parts[clamp].y, 0.4f) == clamp);   // exact hit unchanged
    // an exact hit on the tank wins over a clamp that is merely close
    CHECK(blueprint_pick_slop(&bp, bp.parts[tank].x + 0.5f, bp.parts[tank].y, 2.0f) == tank);
}

TEST(builder_pick_slop_closest) {
    static Craft bp;
    int tank, eng, clamp, chute;
    rocket_with_clamp(&bp, &tank, &eng, &clamp, &chute);
    // a point left of the clamp, off the tank's right edge by 0.1: tank edge is closer than the
    // clamp's far side but the clamp is touching the tank, so check a point beside the engine
    float ex = bp.parts[eng].x + g_parts[P_ENG_HERON].w * 0.5f;
    CHECK(blueprint_pick_slop(&bp, ex + 0.1f, bp.parts[eng].y, 0.4f) == eng);
}

TEST(builder_stage_dv_sea_level) {
    static Craft bp;
    float dv[8], dvSl[8], twr[8], twr2[8];
    int tank, eng, clamp, chute, n, n2;
    float ratio = g_parts[P_ENG_HERON].ispSl / g_parts[P_ENG_HERON].ispVac;
    rocket_with_clamp(&bp, &tank, &eng, &clamp, &chute);
    blueprint_autostage(&bp);
    bp.parts[tank].fuel = 4000.0f;
    n = craft_stage_stats2(&bp, 9.81f, dv, dvSl, twr, 8);
    n2 = craft_stage_stats(&bp, 9.81f, dv, twr2, 8);
    CHECK(n >= 1 && n == n2 && dv[0] > 100.0f);
    CHECK(dvSl[0] < dv[0]);
    CHECK_MSG(fabsf(dvSl[0] / dv[0] - ratio) < 1e-3f, "sl/vac %.4f want %.4f",
              (double)(dvSl[0] / dv[0]), (double)ratio);
    CHECK(twr[0] == twr2[0]);                         // wrapper unchanged
    n = craft_stage_stats2(&bp, 9.81f, dv, NULL, twr, 8);   // NULL dvSl is allowed
    CHECK(n >= 1);
}

TEST(builder_new_part_before_chute) {
    static Craft bp;
    int tank, eng, clamp, chute, extra, s0e, s0c, sch;
    rocket_with_clamp(&bp, &tank, &eng, &clamp, &chute);
    blueprint_autostage(&bp);
    CHECK(bp.parts[chute].stage == craft_max_stage(&bp));    // chute fires last
    // manual layout: move the clamp to stage 0 with the engine, as a player might
    blueprint_set_stage(&bp, clamp, bp.parts[eng].stage);
    s0e = bp.parts[eng].stage;
    s0c = bp.parts[clamp].stage;
    sch = bp.parts[chute].stage;
    extra = blueprint_attach(&bp, P_SIDESEP, tank, ATT_SIDE_R, 1.4f, 0);
    CHECK(extra > 0 && bp.parts[extra].stage == -1);
    blueprint_stage_new(&bp);
    CHECK(bp.parts[extra].stage == sch);                // new stage takes the chute's old slot
    CHECK(bp.parts[chute].stage == sch + 1);            // chutes still last
    CHECK(bp.parts[extra].stage < bp.parts[chute].stage);
    CHECK(bp.parts[eng].stage == s0e && bp.parts[clamp].stage == s0c);   // existing stages kept
    blueprint_stage_new(&bp);                           // idempotent once everything is staged
    CHECK(bp.parts[extra].stage == sch && bp.parts[chute].stage == sch + 1);
}

TEST(builder_new_part_no_chute_goes_last) {
    static Craft bp;
    int pod, tank, eng, clamp, extra, mx;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    eng = blueprint_attach(&bp, P_ENG_HERON, tank, ATT_BOTTOM, 0.0f, 0);
    clamp = blueprint_attach(&bp, P_SIDESEP, tank, ATT_SIDE_R, 0.0f, 0);
    blueprint_autostage(&bp);
    mx = craft_max_stage(&bp);
    extra = blueprint_attach(&bp, P_SIDESEP, tank, ATT_SIDE_R, 1.4f, 0);
    blueprint_stage_new(&bp);
    CHECK(bp.parts[extra].stage == mx + 1);
    CHECK(bp.parts[eng].stage >= 0 && bp.parts[clamp].stage >= 0);
}
