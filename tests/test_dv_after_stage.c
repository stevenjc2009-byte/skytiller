// test_dv_after_stage.c - delta-v left after the last stage has removed itself (a side clamp that
// leaves with its tank, a fairing shell): the engine still on the craft keeps its fuel.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/transfer.h"
#include "sim/simint.h"

static World s_w;

TEST(dvstage_last_stage_leaves_the_craft) {
    static Craft bp;
    Craft *c;
    int p, t, s, ci, n0;
    double before, after;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(&bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(&bp, P_BATT_PACK, s, ATT_SIDE_R, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    c = &s_w.crafts[ci];
    n0 = c->nparts;
    tf_place(&s_w, ci, BODY_EARTH, 0.3, 200000.0, 0, 0.0, 7000.0);
    world_stage(&s_w);
    tf_run(&s_w, 0.5);
    before = transfer_dv_have(c);
    world_stage(&s_w);
    tf_run(&s_w, 0.5);
    after = transfer_dv_have(c);
    CHECK_MSG(c->nparts < n0, "set-up: nothing left the craft (%d of %d parts)", c->nparts, n0);
    CHECK_MSG(before > 100.0, "set-up: dv before %.0f", before);
    CHECK_MSG(after > 0.9 * before, "dv %.0f before the clamp let go, %.0f after", before, after);
}

// The case seen in the emulator: a fairing opens high up and the ship still has fuel and its engine.
TEST(dvstage_after_the_fairing_opens) {
    static Craft bp;
    Craft *c;
    int p, t, base, ci, n0;
    double before, after;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_PROBE);
    t = blueprint_attach(&bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    base = blueprint_attach(&bp, P_FAIRING_2, p, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_1x1, base, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_L, 0.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    c = &s_w.crafts[ci];
    n0 = c->nparts;
    tf_place(&s_w, ci, BODY_EARTH, 0.3, 200000.0, 0, 0.0, 7000.0);
    world_stage(&s_w);   // the engine
    tf_run(&s_w, 0.5);
    before = transfer_dv_have(c);
    world_stage(&s_w);   // the fairing
    tf_run(&s_w, 0.5);
    after = transfer_dv_have(c);
    CHECK_MSG(c->nparts < n0, "set-up: nothing left the craft (%d of %d parts)", c->nparts, n0);
    CHECK_MSG(before > 100.0, "set-up: dv before %.0f", before);
    CHECK_MSG(after > 0.9 * before, "dv %.0f before the fairing opened, %.0f after", before, after);
}
