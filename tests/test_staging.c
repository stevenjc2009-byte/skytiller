// test_staging.c - chutes only open while falling; manual chute arm / leg toggle.
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/staging.h"
#include "sim/terrain.h"

static void pod_chute(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(bp);
}

static int chute_state(const World *w) {
    const Craft *c = &w->crafts[w->active];
    int i = tf_find(c, P_CHUTE);
    return i < 0 ? -1 : c->parts[i].state;
}

// An armed chute must stay packed while the craft is still climbing (it used to pop
// open on a fast ascent and burn), then open once the craft falls.
TEST(staging_chute_waits_for_descent) {
    static World w;
    Craft bp;
    int ci, i, openedClimbing = 0, openedFalling = 0;
    pod_chute(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3000.0, 1, 250.0, 0.0);
    world_stage(&w);
    CHECK(chute_state(&w) & PS_ARMED);
    for (i = 0; i < 60 * 120; i++) {
        double vr;
        Vec2d r = tf_rel_pos(&w, w.active), v = tf_rel_vel(&w, w.active);
        world_step(&w, TF_DT);
        w.nevents = 0;
        vr = v2d_dot(r, v) / v2d_len(r);
        if (chute_state(&w) >= 0 && (chute_state(&w) & PS_ACTIVE)) {
            if (vr > 1.0) openedClimbing = 1;
            else openedFalling = 1;
        }
        if (openedFalling) break;
    }
    printf("  opened climbing %d, opened falling %d after %.1f s\n", openedClimbing, openedFalling,
           i / 60.0);
    CHECK(!openedClimbing);
    CHECK(openedFalling);
}

TEST(staging_manual_chutes_and_legs) {
    static World w;
    Craft bp;
    int pod, t, ci, ic, il;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LEGS, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    ic = tf_find(&w.crafts[ci], P_CHUTE);
    il = tf_find(&w.crafts[ci], P_LEGS);
    CHECK(ic >= 0 && il >= 0);
    CHECK(!(w.crafts[ci].parts[ic].state & (PS_ARMED | PS_ACTIVE)));
    staging_arm_chutes(&w, ci);
    CHECK(w.crafts[ci].parts[ic].state & PS_ARMED);
    CHECK(!(w.crafts[ci].parts[il].state & PS_ACTIVE));
    staging_toggle_legs(&w, ci);
    CHECK(w.crafts[ci].parts[il].state & PS_ACTIVE);
    staging_toggle_legs(&w, ci);
    CHECK(!(w.crafts[ci].parts[il].state & PS_ACTIVE));
    staging_arm_chutes(&w, -1);   // bad index: no crash
}

// A press fires the next stage that still holds a live part: stages emptied by a separation
// (their parts left with the dropped piece) are skipped, not burned one press each.
static int gap_craft(World *w, Craft *bp, int chuteStage) {
    int pod, ci, ic;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(bp);
    ci = tf_spawn(w, bp);
    ic = tf_find(&w->crafts[ci], P_CHUTE);
    w->crafts[ci].parts[ic].stage = (int8_t)chuteStage;
    w->crafts[ci].nextStage = 0;
    return ci;
}

TEST(staging_press_skips_empty_stages) {
    static World w;
    Craft bp;
    int ci = gap_craft(&w, &bp, 2);
    CHECK(w.crafts[ci].nextStage == 0);
    world_stage(&w);                                   // ONE press
    CHECK(chute_state(&w) & PS_ARMED);                 // stage 2 fired, stages 0 and 1 were empty
    CHECK(w.crafts[ci].nextStage == 3);
}

TEST(staging_press_with_nothing_left_does_nothing) {
    static World w;
    Craft bp;
    int ci = gap_craft(&w, &bp, 2);
    world_stage(&w);
    world_stage(&w);                                   // no live stage after the first press
    CHECK(w.crafts[ci].nextStage == 3);
}

TEST(craft_next_live_stage_finds_the_live_one) {
    static World w;
    Craft bp;
    int ci = gap_craft(&w, &bp, 2);
    Craft *c = &w.crafts[ci];
    CHECK(craft_next_live_stage(c) == 2);              // stages 0 and 1 hold nothing
    c->nextStage = 2;
    CHECK(craft_next_live_stage(c) == 2);              // dense case: unchanged
    c->nextStage = 3;
    CHECK(craft_next_live_stage(c) == -1);             // nothing left
    c->nextStage = 0;
    c->parts[tf_find(c, P_CHUTE)].state |= PS_DESTROYED;
    CHECK(craft_next_live_stage(c) == -1);             // a destroyed part does not count
}
