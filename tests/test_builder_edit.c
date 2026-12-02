// test_builder_edit.c - builder redesign (BUILDER2): drag one part on its own with gap
// close (source/sim/blueprint_edit.c), delete-by-drag zone, bigger view fit, stage list
// edits and the order the flight staging then fires (source/sim/staging.c).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/staging.h"
#include "game/builder_logic.h"

// Every part reachable from parts[0] (the root), root unique, parents before children.
static int connected(const Craft *bp) {
    if (bp->nparts == 0) return 1;
    if (bp->parts[0].parent >= 0) return 0;
    for (int i = 1; i < bp->nparts; i++) {
        int p = bp->parts[i].parent;
        if (p < 0 || p >= i) return 0;
    }
    return 1;
}

static int find_def(const Craft *bp, int def) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].def == def) return i;
    return -1;
}

// pod (root) / tank 2x4 / tank 2x2 / Lumen
static void pod_tanks_engine(Craft *bp) {
    blueprint_clear(bp);
    int pod = blueprint_place_root(bp, P_POD1);
    int t1 = blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int t2 = blueprint_attach(bp, P_TANK_2x2, t1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_LUMEN, t2, ATT_BOTTOM, 0.0f, 0);
}

// Drag the middle tank to the top of the pod: only that part moves; its children stay.
TEST(bedit_move_single_part) {
    static Craft bp, held;
    pod_tanks_engine(&bp);
    int t1 = find_def(&bp, P_TANK_2x4);
    int map[CRAFT_MAX_PARTS];
    CHECK(bpe_detach(&bp, t1, 1, &held, map) == 1);
    CHECK(held.nparts == 1 && held.parts[0].def == P_TANK_2x4 && held.parts[0].parent == -1);
    CHECK(bp.nparts == 3 && connected(&bp));
    CHECK(map[t1] == -1);
    int pod = find_def(&bp, P_POD1), t2 = find_def(&bp, P_TANK_2x2), e = find_def(&bp, P_ENG_LUMEN);
    CHECK(pod == 0 && map[0] == 0);
    CHECK(bp.parts[t2].parent == pod && bp.parts[t2].attach == ATT_BOTTOM);
    CHECK(bp.parts[e].parent == t2);
    // drop it on the pod's top node
    int idx = bpe_graft(&bp, &held, pod, ATT_TOP, 0.0f, 1);
    CHECK(idx >= 0);
    CHECK(bp.nparts == 4 && connected(&bp));
    CHECK(bp.parts[idx].def == P_TANK_2x4 && bp.parts[idx].parent == pod &&
          bp.parts[idx].attach == ATT_TOP);
    int kids = 0;
    for (int i = 0; i < bp.nparts; i++) kids += bp.parts[i].parent == idx;
    CHECK(kids == 0);   // the tank's old children did not come with it
    const PartDef *pd = &g_parts[P_POD1], *td = &g_parts[P_TANK_2x4], *t2d = &g_parts[P_TANK_2x2];
    CHECK_NEAR(bp.parts[idx].y, (pd->h + td->h) * 0.5f, 1e-4);
    CHECK_NEAR(bp.parts[pod].x, 0.0, 1e-6);
    CHECK_NEAR(bp.parts[pod].y, 0.0, 1e-6);   // the ship did not move
    CHECK_NEAR(bp.parts[t2].y, -(pd->h + t2d->h) * 0.5f, 1e-4);
}

// pod / tank / engine: drag the tank off -> pod / engine, engine right under the pod.
TEST(bedit_gap_close) {
    static Craft bp, held;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(bpe_detach(&bp, t, 0, &held, NULL) == 1);
    CHECK(bp.nparts == 2 && connected(&bp));
    int e = find_def(&bp, P_ENG_LUMEN);
    CHECK(e == 1 && bp.parts[e].parent == 0 && bp.parts[e].attach == ATT_BOTTOM);
    CHECK_NEAR(bp.parts[e].y, -(g_parts[P_POD1].h + g_parts[P_ENG_LUMEN].h) * 0.5f, 1e-4);
    CHECK(find_def(&bp, P_TANK_2x4) < 0);
}

// Root: its first stack child becomes the new root; a root with no stack child cannot go.
TEST(bedit_root_removal) {
    static Craft bp, held;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_FIN, t, ATT_SIDE_R, 0.0f, 1);   // fins on the tank stay on it
    CHECK(bpe_can_detach(&bp, 0));
    CHECK(bpe_detach(&bp, 0, 1, &held, NULL) == 1);
    CHECK(held.nparts == 1 && held.parts[0].def == P_POD1);
    CHECK(bp.nparts == 4 && connected(&bp));
    CHECK(bp.parts[0].def == P_TANK_2x4 && bp.parts[0].parent == -1 && bp.parts[0].attach == ATT_ROOT);
    CHECK_NEAR(bp.parts[0].y, 0.0, 1e-6);
    int e = find_def(&bp, P_ENG_LUMEN);
    CHECK(bp.parts[e].parent == 0);
    CHECK_NEAR(bp.parts[e].y, -(g_parts[P_TANK_2x4].h + g_parts[P_ENG_LUMEN].h) * 0.5f, 1e-4);
    // lone root (with only fins): refused, nothing changes
    static Craft one;
    blueprint_clear(&one);
    blueprint_place_root(&one, P_TANK_2x4);
    blueprint_attach(&one, P_FIN, 0, ATT_SIDE_R, 0.0f, 1);
    CHECK(!bpe_can_detach(&one, 0));
    CHECK(bpe_detach(&one, 0, 1, &held, NULL) == 0);
    CHECK(one.nparts == 3);
}

// Radial children of a dragged tank: re-homed to the part taking its place when they fit,
// else they come with the dragged tank.
TEST(bedit_radial_children) {
    static Craft bp, held;
    // pod / tank 2x4 (+2 fins) / tank 2x4 / engine: the fins move to the lower tank
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t1 = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_FIN, t1, ATT_SIDE_R, -1.0f, 1);
    int t2 = blueprint_attach(&bp, P_TANK_2x4, t1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, t2, ATT_BOTTOM, 0.0f, 0);
    CHECK(bp.nparts == 6);
    CHECK(bpe_detach(&bp, t1, 1, &held, NULL) == 1);
    CHECK(held.nparts == 1);
    CHECK(bp.nparts == 5 && connected(&bp));
    int nt = find_def(&bp, P_TANK_2x4), fins = 0;
    for (int i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_FIN) {
            fins++;
            CHECK(bp.parts[i].parent == nt);
            CHECK_NEAR(bp.parts[i].attOff, -1.0, 1e-5);
        }
    CHECK(fins == 2);
    // pod / tank 2x4 (+2 fins) / engine: the engine has no side surface -> fins come along
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t1 = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_FIN, t1, ATT_SIDE_R, -1.0f, 1);
    blueprint_attach(&bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    CHECK(bpe_detach(&bp, t1, 1, &held, NULL) == 3);
    CHECK(held.nparts == 3 && held.parts[1].parent == 0 && held.parts[2].parent == 0);
    CHECK(bp.nparts == 2 && connected(&bp) && find_def(&bp, P_FIN) < 0);
    // and dropping it back brings both fins with it
    int idx = bpe_graft(&bp, &held, find_def(&bp, P_ENG_LUMEN), ATT_BOTTOM, 0.0f, 1);
    CHECK(idx >= 0 && bp.nparts == 5 && connected(&bp));
    int nf = 0;
    for (int i = 0; i < bp.nparts; i++) nf += bp.parts[i].def == P_FIN && bp.parts[i].parent == idx;
    CHECK(nf == 2);
}

// Symmetry: dragging one side booster takes its twin too (as the old delete did).
TEST(bedit_symmetry_twin) {
    static Craft bp, held;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x8, pod, ATT_BOTTOM, 0.0f, 0);
    int s = blueprint_attach(&bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 1);
    CHECK(bp.nparts == 4);
    int bt = blueprint_attach(&bp, P_TANK_1x4, s, ATT_SIDE_R, 0.0f, 1);
    CHECK(bt >= 0 && bp.nparts == 6);
    CHECK(bpe_twin(&bp, bt) >= 0);
    CHECK(bpe_detach(&bp, bt, 1, &held, NULL) == 2);   // tank + its twin
    CHECK(bp.nparts == 4 && connected(&bp) && held.nparts == 1);
    CHECK(find_def(&bp, P_TANK_1x4) < 0);
    // without symmetry only the one
    int bt2 = blueprint_attach(&bp, P_TANK_1x4, s, ATT_SIDE_R, 0.0f, 1);
    CHECK(bt2 >= 0 && bp.nparts == 6);
    CHECK(bpe_detach(&bp, bt2, 0, &held, NULL) == 1);
    CHECK(bp.nparts == 5 && connected(&bp));
}

// A moved part keeps its stage and the stack's stages are untouched.
TEST(bedit_move_keeps_stage) {
    static Craft bp, held;
    pod_tanks_engine(&bp);
    blueprint_autostage(&bp);
    int e = find_def(&bp, P_ENG_LUMEN);
    CHECK(bp.parts[e].stage == 0);
    int map[CRAFT_MAX_PARTS];
    CHECK(bpe_detach(&bp, e, 0, &held, map) == 1);
    CHECK(held.parts[0].stage == 0);
    int idx = bpe_graft(&bp, &held, find_def(&bp, P_TANK_2x4), ATT_BOTTOM, 0.0f, 0);
    CHECK(idx < 0);   // that node is taken by the other tank
    idx = bpe_graft(&bp, &held, find_def(&bp, P_TANK_2x2), ATT_BOTTOM, 0.0f, 0);
    CHECK(idx >= 0 && bp.parts[idx].stage == 0);
}

// Delete by drag: releasing over the tabs or the part grid deletes, over the view does not.
TEST(bedit_delete_zone) {
    CHECK(bl_in_delete_zone(10.0f, 10.0f));                       // a tab
    CHECK(bl_in_delete_zone(BL_LEFT_W - 1.0f, BL_GRID_Y + 30.0f)); // the grid
    CHECK(bl_in_delete_zone(5.0f, BL_GRID_Y + BL_GRID_H - 1.0f));
    CHECK(!bl_in_delete_zone(BL_VIEW_X + 10.0f, 100.0f));          // the build view
    CHECK(!bl_in_delete_zone(30.0f, BL_BAR_Y + 10.0f));            // the bottom-left buttons
    // and a deleted middle part leaves the rest joined
    static Craft bp;
    pod_tanks_engine(&bp);
    CHECK(bpe_detach(&bp, 1, 1, NULL, NULL) == 1);
    CHECK(bp.nparts == 3 && connected(&bp));
}

// The build view takes the old tool strip and button bar: full height, fit uses it.
TEST(bedit_view_bigger) {
    CHECK(BL_VIEW_Y == 0 && BL_VIEW_Y + BL_VIEW_H == 240);
    CHECK(BL_FIT_H > 184);   // the old view was 186 x 184
    float cx, cy, s;
    // a 2 m x 30 m rocket: height-limited, must fill the new fit height
    bl_view_fit(-1.0f, -15.0f, 1.0f, 15.0f, &cx, &cy, &s);
    CHECK_NEAR(s, (float)BL_FIT_H / 36.0f, 1e-4);
    CHECK(s > 184.0f / 36.0f + 0.1f);
}

// Stage list geometry: rows from the top, scrolled; drag target clamps into the list.
TEST(bedit_stage_rows) {
    CHECK(bl_stage_row_hit(1.0f, 0.0f, 5) == 0);
    CHECK(bl_stage_row_hit(BL_SROW_H * 2.5f, 0.0f, 5) == 2);
    CHECK(bl_stage_row_hit(BL_SROW_H * 6.5f, 0.0f, 5) == -1);   // under the last row
    CHECK(bl_stage_row_hit(BL_SROW_H * 0.5f, (float)BL_SROW_H, 5) == 1);
    CHECK(bl_stage_row_hit(BL_SLIST_H + 2.0f, 0.0f, 20) == -1);  // below the list area
    CHECK(bl_stage_drag_target(-40.0f, 0.0f, 5) == 0);
    CHECK(bl_stage_drag_target(BL_SROW_H * 3.5f, 0.0f, 5) == 3);
    CHECK(bl_stage_drag_target(BL_SLIST_H - 1.0f, 0.0f, 5) == 4);
    CHECK_NEAR(bl_stage_max_scroll(3), 0.0, 1e-6);
    CHECK(bl_stage_max_scroll(20) > 0.0f);
}

static void stages_of(const Craft *bp, int *st) {
    for (int i = 0; i < bp->nparts; i++) st[i] = bp->parts[i].stage;
}

TEST(bedit_stage_add_delete) {
    static Craft bp;
    blueprint_clear(&bp);
    bp.nparts = 4;
    int init[4] = { 0, 1, 1, 2 };
    for (int i = 0; i < 4; i++) { bp.parts[i].def = P_ENG_WREN; bp.parts[i].stage = (int8_t)init[i]; }
    CHECK(bpe_stage_rows(&bp, 0) == 3);
    CHECK(bpe_stage_rows(&bp, 5) == 5);
    // "+" after stage 1 (index 0): new empty stage at 1
    int n = bpe_stage_insert(&bp, 3, 1);
    int st[4];
    stages_of(&bp, st);
    CHECK(n == 4 && st[0] == 0 && st[1] == 2 && st[2] == 2 && st[3] == 3);
    n = bpe_stage_insert(&bp, n, 99);   // at the end
    CHECK(n == 5);
    stages_of(&bp, st);
    CHECK(st[3] == 3);
    // "-" on stage 2 (index 2): its parts become unstaged, later stages move down
    n = bpe_stage_delete(&bp, n, 2);
    stages_of(&bp, st);
    CHECK(n == 4 && st[0] == 0 && st[1] == -1 && st[2] == -1 && st[3] == 2);
    CHECK(bpe_stage_delete(&bp, n, 7) == n);
    CHECK(bpe_unstaged(&bp) == 2);
}

TEST(bedit_stage_reorder_toggle) {
    static Craft bp;
    blueprint_clear(&bp);
    bp.nparts = 5;
    int init[5] = { 0, 1, 2, 3, 3 };
    for (int i = 0; i < 5; i++) { bp.parts[i].def = P_ENG_WREN; bp.parts[i].stage = (int8_t)init[i]; }
    int st[5];
    bpe_stage_move(&bp, 0, 2);   // down: 1,2 move up one
    stages_of(&bp, st);
    CHECK(st[0] == 2 && st[1] == 0 && st[2] == 1 && st[3] == 3 && st[4] == 3);
    bpe_stage_move(&bp, 3, 0);   // up: 0..2 move down one
    stages_of(&bp, st);
    CHECK(st[0] == 3 && st[1] == 1 && st[2] == 2 && st[3] == 0 && st[4] == 0);
    // toggle: into a stage, then out (unstaged)
    CHECK(bpe_stage_toggle(&bp, 1, 3) == 3);
    CHECK(bp.parts[1].stage == 3);
    CHECK(bpe_stage_toggle(&bp, 1, 3) == -1);
    CHECK(bp.parts[1].stage == -1);
    bp.parts[2].def = P_TANK_2x4;   // no stage
    CHECK(bpe_stage_toggle(&bp, 2, 0) == -2);
    CHECK(bp.parts[2].stage == 2);
}

// Which parts of `def` fired in any craft (engine/decoupler/legs active, chute armed).
static int fired(const World *w, int def) {
    for (int c = 0; c < WORLD_MAX_CRAFTS; c++) {
        const Craft *cr = &w->crafts[c];
        if (!cr->alive) continue;
        for (int i = 0; i < cr->nparts; i++)
            if (cr->parts[i].def == def && (cr->parts[i].state & (PS_ACTIVE | PS_ARMED))) return 1;
    }
    return 0;
}

// Build, edit the stage list through the builder's functions, compact for launch, spawn,
// then fire stage by stage: each press fires exactly the parts the list showed for it.
TEST(bedit_launch_staging_order) {
    static Craft bp;
    static World w;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    int d1 = blueprint_attach(&bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    int t1 = blueprint_attach(&bp, P_TANK_1x2, d1, ATT_BOTTOM, 0.0f, 0);
    int e1 = blueprint_attach(&bp, P_ENG_WREN, t1, ATT_BOTTOM, 0.0f, 0);
    int d2 = blueprint_attach(&bp, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    int t2 = blueprint_attach(&bp, P_TANK_2x4, d2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LEGS, t2, ATT_SIDE_R, 0.0f, 1);
    CHECK(bp.nparts == 10);
    blueprint_autostage(&bp);
    int n = bpe_stage_rows(&bp, 0);
    int sHeron = bp.parts[find_def(&bp, P_ENG_HERON)].stage, sWren = bp.parts[e1].stage;
    int sLegs = bp.parts[find_def(&bp, P_LEGS)].stage, sChute = bp.parts[find_def(&bp, P_CHUTE)].stage;
    printf("  autostage: %d stages, heron %d wren %d dec2 %d dec1 %d legs %d chute %d\n", n, sHeron,
           sWren, bp.parts[d2].stage, bp.parts[d1].stage, sLegs, sChute);
    // edits: drop the legs' stage (legs unstaged), add an empty stage after the Heron's,
    // put the Wren alone into it, move the chute stage up to before the pod decoupler's,
    // and leave one empty stage in the middle (dropped on launch).
    n = bpe_stage_delete(&bp, n, sLegs);
    int sh = bp.parts[find_def(&bp, P_ENG_HERON)].stage;
    n = bpe_stage_insert(&bp, n, sh + 1);
    CHECK(bpe_stage_toggle(&bp, e1, sh + 1) == sh + 1);
    int sc = bp.parts[find_def(&bp, P_CHUTE)].stage, sd1 = bp.parts[d1].stage;
    bpe_stage_move(&bp, sc, sd1);
    n = bpe_stage_insert(&bp, n, sh + 2);   // empty, between the Wren and decoupler 2
    // expected firing order, as the list shows it (empty stages skipped)
    static const int order[5] = { P_ENG_HERON, P_ENG_WREN, P_DECOUPLER_2, P_CHUTE, P_DECOUPLER_1 };
    int row = 0;
    for (int s = 0; s < n; s++) {
        int ids[CRAFT_MAX_PARTS], k = bl_stage_parts(&bp, s, ids, CRAFT_MAX_PARTS);
        if (k == 0) continue;
        CHECK_MSG(row < 5 && k == 1 && bp.parts[ids[0]].def == order[row], "row %d stage %d: %d parts",
                  row, s, k);
        row++;
    }
    CHECK(row == 5);
    CHECK(bpe_unstaged(&bp) == 2);   // the two legs
    bl_compact_stages(&bp);          // launch drops empty stages
    tf_spawn(&w, &bp);
    static const int all[6] = { P_ENG_HERON, P_ENG_WREN, P_DECOUPLER_2, P_CHUTE, P_DECOUPLER_1, P_LEGS };
    for (int press = 0; press < 5; press++) {
        world_stage(&w);
        w.nevents = 0;
        for (int k = 0; k < 6; k++) {
            int want = k <= press && k < 5;
            CHECK_MSG(fired(&w, all[k]) == want, "press %d: def %d fired %d want %d", press + 1,
                      all[k], fired(&w, all[k]), want);
        }
    }
}
