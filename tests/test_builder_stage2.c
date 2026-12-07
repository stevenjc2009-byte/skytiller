// test_builder_stage2.c - builder stage 2 (2026-12-07): tanks that hang on the side of a tank, loose parts
// put down anywhere ("parked"), and the SFS-style width match of a fresh tank. No save-format change.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_adapt.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_join.h"
#include "sim/blueprint_qr.h"
#include "sim/part_flip.h"
#include "sim/simint.h"
#include "sim/undo.h"

static int find_def(const Craft *bp, int def) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].def == def) return i;
    return -1;
}

// What the builder does after every edit (builder_gap.c bld_settle).
static int settle(Craft *bp) {
    blueprint_layout(bp);
    bpj_push(bp);
    int n = bpj_join(bp, NULL);
    if (n) blueprint_layout(bp);
    return n;
}

static int parents_first(const Craft *bp) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].parent >= i) return 0;
    return 1;
}

// pod (y 0) over a Tank 2x4 (y -2.7); returns the tank's index
static int core(Craft *bp) {
    blueprint_clear(bp);
    int pod = blueprint_place_root(bp, P_POD1);
    return blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
}

static void check_same(const Craft *a, const Craft *b, float tol) {
    CHECK(a->nparts == b->nparts);
    for (int i = 0; i < a->nparts && i < b->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
        CHECK(p->def == q->def && p->parent == q->parent && p->attach == q->attach);
        CHECK_NEAR(p->x, q->x, tol);
        CHECK_NEAR(p->y, q->y, tol);
        CHECK_NEAR(p->attOff, q->attOff, tol);
        CHECK_NEAR(part_w(p), part_w(q), tol);
        CHECK_NEAR(part_h(p), part_h(q), tol);
    }
}

// ================= B: a tank on the side of a tank =================

// Both sides at once with symmetry: x = +/- (half the parent + half the tank), the parent's own stack
// nodes are untouched, the twin sits at the same height.
TEST(bs2_side_tank_sym) {
    static Craft bp;
    int t = core(&bp), n0 = bp.nparts;
    float ty = bp.parts[t].y;
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_SIDE_R, 0.3f, 1);
    CHECK(a == n0 && bp.nparts == n0 + 2);
    const Part *r = &bp.parts[a], *l = &bp.parts[a + 1];
    CHECK(r->parent == t && r->attach == ATT_SIDE_R && l->parent == t && l->attach == ATT_SIDE_L);
    CHECK_NEAR(r->x, 1.0f + 0.6f, 1e-4);
    CHECK_NEAR(l->x, -(1.0f + 0.6f), 1e-4);
    CHECK_NEAR(r->y, ty + 0.3f, 1e-4);
    CHECK_NEAR(l->y, ty + 0.3f, 1e-4);
    CHECK_NEAR(r->attOff, 0.3f, 1e-6);
    CHECK(r->flip == 0 && l->flip == 0);
    CHECK(bp.parts[t].parent == 0 && bp.parts[t].attach == ATT_BOTTOM);   // the stack is as it was
    // the core's bottom node is still free: a tank still goes under it
    CHECK(blueprint_attach(&bp, P_TANK_2x2, t, ATT_BOTTOM, 0.0f, 0) > 0);
    CHECK(parents_first(&bp));
    CHECK(settle(&bp) == 0 && bpj_pieces(&bp, NULL) == 1);
    char msg[48];
    CHECK(blueprint_validate(&bp, msg, sizeof msg));
}

TEST(bs2_side_tank_one_side) {
    static Craft bp;
    int t = core(&bp), n0 = bp.nparts;
    int a = blueprint_attach(&bp, P_TANK_1x4, t, ATT_SIDE_L, -0.5f, 0);
    CHECK(a == n0 && bp.nparts == n0 + 1);
    CHECK(bp.parts[a].attach == ATT_SIDE_L && bp.parts[a].parent == t);
    CHECK_NEAR(bp.parts[a].x, -(1.0f + 0.6f), 1e-4);
    // a second one on the same side, clear of the first, is fine; the same place is not
    CHECK(blueprint_attach(&bp, P_TANK_1x4, t, ATT_SIDE_L, -0.5f, 0) < 0);
}

// The builder finds it: the nearest place beside the tank, and the vertical offset snaps so the
// side tank lines up (centres, tops or bottoms) when within 0.12 m, otherwise it stays where it is.
TEST(bs2_side_tank_find_attach) {
    static Craft bp;
    int t = core(&bp), par, att;
    float off, ty = bp.parts[t].y;
    // parent h 4, child 1x2 h 2.4: tops line up at +0.8, bottoms at -0.8
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, 1.6f, ty + 0.05f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK_NEAR(off, 0.0f, 1e-5);   // centres line up
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, 1.6f, ty + 0.85f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK_NEAR(off, 0.8f, 1e-5);   // tops line up
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, -1.6f, ty - 0.75f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_L);
    CHECK_NEAR(off, -0.8f, 1e-5);  // bottoms line up
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, 1.6f, ty + 0.45f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK_NEAR(off, 0.45f, 1e-4);  // nothing within 0.12: left where the stylus is
    // any height along the parent: 1.9 m above its middle (the child 2.4 m long hangs 1.1 m over the end)
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, 1.6f, ty + 1.9f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK_NEAR(off, 1.9f, 1e-4);
    // the offset is limited to the parent's length: far above, it stops at its end
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, 1.6f, ty + 2.4f, 0.6f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK_NEAR(off, 2.0f, 1e-4);
}

// Offsets beyond the parent's length are refused (the tank would hang off the end).
TEST(bs2_side_tank_offset_limit) {
    static Craft bp;
    int t = core(&bp);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, t, ATT_SIDE_R, 2.2f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, t, ATT_SIDE_R, -2.2f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, t, ATT_SIDE_R, 2.0f, 0) >= 0);
}

// Never on a command pod or probe: the part and the toast text both say so.
TEST(bs2_side_tank_refused_on_pod) {
    static Craft bp;
    int par, att;
    float off;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    CHECK(blueprint_attach(&bp, P_TANK_1x2, pod, ATT_SIDE_R, 0.0f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_TANK_1x2, pod, ATT_SIDE_L, 0.0f, 1) < 0);
    CHECK(!blueprint_find_attach(&bp, P_TANK_1x2, 1.3f, 0.0f, 0.3f, &par, &att, &off));
    const char *why = blueprint_side_refusal(&bp, P_TANK_1x2, 1.3f, 0.0f, 0.3f);
    CHECK(why != NULL && why[0] != 0);
    CHECK(blueprint_side_refusal(&bp, P_ENG_LUMEN, 1.3f, 0.0f, 0.3f) == NULL);   // only tanks
    CHECK(blueprint_side_refusal(&bp, P_TANK_1x2, 30.0f, 0.0f, 0.3f) == NULL);   // nowhere near
    // a probe too
    blueprint_clear(&bp);
    int pr = blueprint_place_root(&bp, P_PROBE);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, pr, ATT_SIDE_R, 0.0f, 0) < 0);
    // beside a tank there is nothing to refuse
    int t = core(&bp);
    CHECK(blueprint_side_refusal(&bp, P_TANK_1x2, 1.6f, bp.parts[t].y, 0.5f) == NULL);
}

// Everything else still has no side on a plain tank (regression), the radial parts still do.
TEST(bs2_side_other_parts_still_refused) {
    static Craft bp;
    int t = core(&bp);
    CHECK(blueprint_attach(&bp, P_ENG_LUMEN, t, ATT_SIDE_R, 0.0f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_DECOUPLER_2, t, ATT_SIDE_R, 0.0f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_ADAPTER_21, t, ATT_SIDE_R, 0.0f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_POD1, t, ATT_SIDE_L, 0.0f, 0) < 0);
    // an adapter body takes a tank on its side like a tank does
    static Craft adp;
    blueprint_clear(&adp);
    int ad = blueprint_place_root(&adp, P_ADAPTER_21);
    CHECK(ad == 0 && blueprint_attach(&adp, P_TANK_1x1, ad, ATT_SIDE_R, 0.0f, 0) > 0);
    CHECK(blueprint_attach(&bp, P_FIN, t, ATT_SIDE_R, -1.0f, 0) >= 0);   // radial: as before
    // an engine has no surface to hang a tank on
    int e = blueprint_attach(&bp, P_ENG_LUMEN, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(e > 0);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, e, ATT_SIDE_R, 0.0f, 0) < 0);
}

// Booster tank on a side clamp: the numbers do not change (one booster per clamp, hangs on the outer face).
TEST(bs2_clamp_booster_unchanged) {
    static Craft bp;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x8, pod, ATT_BOTTOM, 0.0f, 0);
    int c = blueprint_attach(&bp, P_SIDESEP, t, ATT_SIDE_R, 0.5f, 1);
    CHECK(c > 0);
    int b = blueprint_attach(&bp, P_TANK_1x4, c, ATT_SIDE_R, 0.3f, 1);
    CHECK(b > 0 && bp.nparts == 6);
    const Part *C = &bp.parts[c], *B = &bp.parts[b];
    CHECK(B->parent == c && B->attach == ATT_SIDE_R);
    CHECK_NEAR(B->x - C->x, blueprint_side_hw_for(C, P_TANK_1x4, 0.3f) + 0.6f, 1e-4);
    CHECK_NEAR(B->y, C->y + 0.3f, 1e-4);
    CHECK(blueprint_attach(&bp, P_TANK_1x4, c, ATT_SIDE_R, -0.3f, 0) < 0);   // one booster per clamp
    CHECK(blueprint_attach(&bp, P_TANK_1x4, c, ATT_SIDE_L, 0.0f, 0) < 0);    // inner face: no
    // the clamp itself still hangs only on a side, and a tank on the same parent clamp-side limit holds
}

// A tank beside a wider neighbour is refused where it would sink in, accepted where there is room.
TEST(bs2_side_tank_overlap) {
    static Craft bp;
    blueprint_clear(&bp);
    int wide = blueprint_place_root(&bp, P_TANK_3x2);
    int t = blueprint_attach(&bp, P_TANK_2x2, wide, ATT_BOTTOM, 0.0f, 0);
    CHECK(t > 0);
    CHECK(blueprint_attach(&bp, P_TANK_1x2, t, ATT_SIDE_R, 0.0f, 0) < 0);   // would sink into the 3 m tank
    CHECK(blueprint_attach(&bp, P_TANK_1x2, t, ATT_SIDE_R, -0.9f, 0) >= 0);
}

// Lift a side tank off and put it back: same place; its symmetry twin goes with it.
TEST(bs2_side_tank_detach_graft) {
    static Craft bp, was, held;
    int t = core(&bp), map[CRAFT_MAX_PARTS];
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_SIDE_R, 0.4f, 1);
    CHECK(a > 0);
    settle(&bp);
    was = bp;
    CHECK(bpe_can_detach(&bp, a));
    CHECK(bpe_detach(&bp, a, 1, &held, map) == 2 && held.nparts == 1);
    settle(&bp);
    CHECK(bp.nparts == was.nparts - 2 && bpj_pieces(&bp, NULL) == 1);
    int par, att;
    float off;
    CHECK(blueprint_find_attach(&bp, P_TANK_1x2, was.parts[a].x + 0.05f, was.parts[a].y + 0.05f, 0.5f, &par, &att, &off));
    CHECK(par == t && att == ATT_SIDE_R);
    CHECK(bpe_graft(&bp, &held, par, att, off, 1) >= 0);
    settle(&bp);
    CHECK(bp.nparts == was.nparts);
    int r = find_def(&bp, P_TANK_1x2);
    CHECK(r >= 0 && bp.parts[r].attach == ATT_SIDE_R);
    CHECK_NEAR(bp.parts[r].x, was.parts[a].x, 1e-3);
    CHECK_NEAR(bp.parts[r].y, bp.parts[t].y + off, 1e-4);   // it hangs where the stylus put it
    CHECK_NEAR(bp.parts[r + 1].x, -bp.parts[r].x, 1e-4);
}

// A side tank belongs to its parent's fuel group (no fuel line needed), and an off-centre mirror
// keeps working: the whole design saves and loads, as text and as a QR code.
TEST(bs2_side_tank_fuel_and_roundtrip) {
    static Craft bp, in;
    static char text[BPQR_TEXT_MAX];
    int t = core(&bp);
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_SIDE_R, 0.3f, 1);
    CHECK(a > 0);
    int lab[CRAFT_MAX_PARTS];
    sim_label(&bp, lab, 1);
    CHECK(lab[a] == lab[t] && lab[a + 1] == lab[t]);
    CHECK(blueprint_save(&bp, "build-host/bs2_side.txt") == 0);
    CHECK(blueprint_load(&in, "build-host/bs2_side.txt") == 0);
    check_same(&bp, &in, 1e-3f);
    remove("build-host/bs2_side.txt");
    int n = bpqr_pack(&bp, NULL, text, sizeof text);
    CHECK(n > 0);
    CHECK(bpqr_unpack(text, n, &in) == 0);
    check_same(&bp, &in, 2e-3f);
}

// ================= A: parked loose parts =================

// A fresh tank put down far from the design: a piece of its own, not joined, GO refuses, and it
// saves, loads and travels by QR with the design.
TEST(bs2_park_far) {
    static Craft bp, held, in, ref;
    static char text[BPQR_TEXT_MAX];
    char msg[48], head[40] = "";
    core(&bp);
    int n0 = bp.nparts;
    CHECK(bpe_fresh(&held, P_TANK_1x2) && held.nparts == 1);
    CHECK(bpe_can_park(&bp, &held, 6.0f, -1.0f));
    int idx = bpe_park(&bp, &held, 6.0f, -1.0f);
    CHECK(idx == n0 && bp.nparts == n0 + 1);
    CHECK(bp.parts[idx].parent == -1 && bp.parts[idx].attach == ATT_ROOT);
    CHECK_NEAR(bp.parts[idx].x, 6.0f, 1e-5);
    CHECK_NEAR(bp.parts[idx].y, -1.0f, 1e-5);
    CHECK(settle(&bp) == 0 && bpj_pieces(&bp, NULL) == 2);   // too far to join
    CHECK(!blueprint_validate(&bp, msg, sizeof msg) && strcmp(msg, "PARTS NOT CONNECTED") == 0);
    CHECK(bp.parts[0].x == 0.0f && bp.parts[1].x == 0.0f);   // the main piece did not move
    ref = bp;
    CHECK(blueprint_save(&bp, "build-host/bs2_park.txt") == 0);
    FILE *f = fopen("build-host/bs2_park.txt", "r");
    CHECK(f && fgets(head, sizeof head, f) && strcmp(head, "SKYTILLER_CRAFT 3\n") == 0);
    if (f) fclose(f);
    CHECK(blueprint_load(&in, "build-host/bs2_park.txt") == 0);
    check_same(&ref, &in, 1e-3f);
    remove("build-host/bs2_park.txt");
    int n = bpqr_pack(&bp, NULL, text, sizeof text);
    CHECK(n > 0 && bpqr_unpack(text, n, &in) == 0);
    check_same(&ref, &in, 2e-3f);
    CHECK(settle(&in) == 0 && bpj_pieces(&in, NULL) == 2);
}

// Put down touching a node: the settle step joins it (no gap left to GO).
TEST(bs2_park_touching_joins) {
    static Craft bp, held;
    char msg[48];
    int t = core(&bp);
    float y = bp.parts[t].y - 2.0f - 1.2f;   // right under the Tank 2x4: Tank 1x2 is 2.4 m long
    CHECK(bpe_fresh(&held, P_TANK_1x2));
    CHECK(bpe_can_park(&bp, &held, 0.0f, y));
    CHECK(bpe_park(&bp, &held, 0.0f, y) > 0);
    CHECK(bpj_pieces(&bp, NULL) == 2);
    CHECK(settle(&bp) == 1 && bpj_pieces(&bp, NULL) == 1);
    CHECK(blueprint_validate(&bp, msg, sizeof msg));
}

// Refusals leave the design exactly as it was.
TEST(bs2_park_refusals) {
    static Craft bp, held, was;
    core(&bp);
    was = bp;
    CHECK(bpe_fresh(&held, P_TANK_1x2));
    CHECK(!bpe_can_park(&bp, &held, 0.0f, bp.parts[1].y) && bpe_park(&bp, &held, 0.0f, bp.parts[1].y) == -1);
    CHECK(!bpe_can_park(&bp, &held, 0.8f, bp.parts[1].y + 0.3f));   // half into the tank
    CHECK(bp.nparts == was.nparts && memcmp(bp.parts, was.parts, sizeof(Part) * (size_t)was.nparts) == 0);
    // too far from the main piece, either way; just inside is fine
    CHECK(!bpe_can_park(&bp, &held, 40.0f, 0.0f));
    CHECK(!bpe_can_park(&bp, &held, 0.0f, -60.0f));
    CHECK(!bpe_can_park(&bp, &held, 1.0f + BPE_PARK_REACH + 1.0f, bp.parts[1].y));
    CHECK(bpe_can_park(&bp, &held, 1.0f + BPE_PARK_REACH - 1.0f, bp.parts[1].y));
    CHECK(bpe_park(&bp, &held, 40.0f, 0.0f) == -1 && bp.nparts == was.nparts);
    // a fairing half has no place of its own
    static Craft shell;
    CHECK(bpe_fresh(&shell, P_FAIRING_SHELL));
    CHECK(!bpe_can_park(&bp, &shell, 6.0f, 0.0f));
    // nothing to park beside: an empty design takes its first part the usual way
    static Craft empty;
    blueprint_clear(&empty);
    CHECK(!bpe_can_park(&empty, &held, 0.0f, 0.0f));
    CHECK(!bpe_fresh(&shell, -1));
}

// The part limit: a full design takes no more (spots (12,0) and (12,3) are clear and in reach all along).
TEST(bs2_park_part_limit) {
    static Craft bp, held, pair;
    core(&bp);
    CHECK(bpe_fresh(&held, P_TANK_1x1));
    blueprint_clear(&pair);
    int tk = blueprint_place_root(&pair, P_TANK_1x2);
    CHECK(tk == 0 && blueprint_attach(&pair, P_ENG_LUMEN, 0, ATT_BOTTOM, 0.0f, 0) > 0);
    int guard = 0;
    for (float y = -9.0f; y <= 9.0f && bp.nparts < CRAFT_MAX_PARTS - 1 && guard < 1000; y += 1.5f)
        for (float x = -9.0f; x <= 9.0f && bp.nparts < CRAFT_MAX_PARTS - 1; x += 1.5f, guard++)
            if (bpe_can_park(&bp, &held, x, y)) bpe_park(&bp, &held, x, y);
    CHECK(bp.nparts == CRAFT_MAX_PARTS - 1);
    CHECK(!bpe_can_park(&bp, &pair, 12.0f, 0.0f) && bpe_park(&bp, &pair, 12.0f, 0.0f) == -1);   // two parts: one too many
    CHECK(bp.nparts == CRAFT_MAX_PARTS - 1);
    CHECK(bpe_can_park(&bp, &held, 12.0f, 0.0f) && bpe_park(&bp, &held, 12.0f, 0.0f) > 0);      // the last one fits
    CHECK(bp.nparts == CRAFT_MAX_PARTS);
    CHECK(!bpe_can_park(&bp, &held, 12.0f, 3.0f) && bpe_park(&bp, &held, 12.0f, 3.0f) == -1);
    CHECK(bp.nparts == CRAFT_MAX_PARTS);
}

// A held part with what came along (tank + engine): the pair keeps its shape, parents first.
TEST(bs2_park_two_part_piece) {
    static Craft bp, held, in;
    core(&bp);
    int n0 = bp.nparts;
    blueprint_clear(&held);
    int tk = blueprint_place_root(&held, P_TANK_1x2);
    int en = blueprint_attach(&held, P_ENG_LUMEN, tk, ATT_BOTTOM, 0.0f, 0);
    CHECK(tk == 0 && en == 1);
    float rel = held.parts[en].y - held.parts[tk].y;
    CHECK(bpe_can_park(&bp, &held, 7.0f, 3.0f));
    int idx = bpe_park(&bp, &held, 7.0f, 3.0f);
    CHECK(idx == n0 && bp.nparts == n0 + 2);
    CHECK(bp.parts[idx + 1].parent == idx && bp.parts[idx + 1].attach == ATT_BOTTOM);
    CHECK_NEAR(bp.parts[idx].x, 7.0f, 1e-5);
    CHECK_NEAR(bp.parts[idx].y, 3.0f, 1e-5);
    CHECK_NEAR(bp.parts[idx + 1].x, 7.0f, 1e-5);
    CHECK_NEAR(bp.parts[idx + 1].y - bp.parts[idx].y, rel, 1e-5);
    CHECK(parents_first(&bp) && bpj_pieces(&bp, NULL) == 2);
    CHECK(settle(&bp) == 0 && bpj_pieces(&bp, NULL) == 2);
    CHECK(blueprint_save(&bp, "build-host/bs2_two.txt") == 0 && blueprint_load(&in, "build-host/bs2_two.txt") == 0);
    check_same(&bp, &in, 1e-3f);
    remove("build-host/bs2_two.txt");
    // the held part keeps its size, fill, stage and paint
    static Craft h2;
    CHECK(bpe_fresh(&h2, P_TANK_2x4));
    part_set_size(&h2.parts[0], 3.0f, 5.0f);
    h2.parts[0].fuel = 123.0f;
    h2.parts[0].stage = 2;
    h2.parts[0].paint = 3;
    int j = bpe_park(&bp, &h2, -8.0f, 3.0f);
    CHECK(j > 0);
    CHECK(part_w(&bp.parts[j]) == 3.0f && part_h(&bp.parts[j]) == 5.0f && bp.parts[j].fuel == 123.0f &&
          bp.parts[j].stage == 2 && bp.parts[j].paint == 3);
}

// Take a part out of the stack, park it far away, take it from there and put it back: nothing moved.
TEST(bs2_park_and_regrab) {
    static Craft bp, was, held, held2;
    int map[CRAFT_MAX_PARTS];
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t1 = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int t2 = blueprint_attach(&bp, P_TANK_2x2, t1, ATT_BOTTOM, 0.0f, 0);
    int en = blueprint_attach(&bp, P_ENG_LUMEN, t2, ATT_BOTTOM, 0.0f, 0);
    CHECK(en > 0);
    was = bp;
    CHECK(bpe_detach(&bp, t2, 0, &held, map) == 1);
    settle(&bp);
    int idx = bpe_park(&bp, &held, 8.0f, -3.0f);
    CHECK(idx > 0);
    settle(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 3);   // main, the engine left hanging, the parked tank
    CHECK(bpe_detach_piece(&bp, find_def(&bp, P_TANK_2x2), 0, &held2, NULL) == 1);
    settle(&bp);
    int par, att;
    float off;
    CHECK(blueprint_find_attach(&bp, P_TANK_2x2, was.parts[t2].x + 0.1f, was.parts[t2].y + 0.1f, 1.0f, &par, &att, &off));
    CHECK(bpe_graft(&bp, &held2, par, att, off, 0) >= 0);
    settle(&bp);
    CHECK(bp.nparts == was.nparts && bpj_pieces(&bp, NULL) == 1);
    for (int i = 0; i < was.nparts; i++) {
        int j = find_def(&bp, was.parts[i].def);
        CHECK(j >= 0 && fabsf(bp.parts[j].x - was.parts[i].x) < 1e-4f && fabsf(bp.parts[j].y - was.parts[i].y) < 1e-4f);
    }
}

// The builder's numbers (mass, delta-v, height) ignore parts that are not on the main piece.
TEST(bs2_main_copy_ignores_parked) {
    static Craft bp, held, main1, back;
    core(&bp);
    float m0 = 0.0f;
    for (int i = 0; i < bp.nparts; i++) m0 += part_mass(&bp.parts[i]);
    CHECK(bpe_main_copy(&bp, &main1) == 0 && main1.nparts == bp.nparts);   // one piece: the whole design
    CHECK(bpe_fresh(&held, P_TANK_2x8));
    CHECK(bpe_park(&bp, &held, 8.0f, 0.0f) > 0);
    float mAll = 0.0f, mMain = 0.0f;
    for (int i = 0; i < bp.nparts; i++) mAll += part_mass(&bp.parts[i]);
    CHECK(bpe_main_copy(&bp, &main1) == 1 && main1.nparts == bp.nparts - 1);
    for (int i = 0; i < main1.nparts; i++) mMain += part_mass(&main1.parts[i]);
    CHECK(mAll > m0 + 1000.0f);
    CHECK_NEAR(mMain, m0, 1e-3);
    CHECK(parents_first(&main1) && bpj_pieces(&main1, NULL) == 1);
    for (int i = 0; i < main1.nparts; i++) CHECK(main1.parts[i].def == bp.parts[i].def);
    // a gap piece under the pod's stack is left out too; the piece with the pod is the main one
    static Craft g;
    blueprint_clear(&g);
    int pod = blueprint_place_root(&g, P_POD1);
    int a = blueprint_attach(&g, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int b = blueprint_attach(&g, P_TANK_2x2, a, ATT_BOTTOM, 0.0f, 0);
    CHECK(b > 0 && bpe_detach(&g, a, 0, NULL, NULL) == 1);
    CHECK(bpe_main_copy(&g, &back) == 1 && back.nparts == 1 && back.parts[0].def == P_POD1);
}

// Undo keeps working: the snapshot taken before a park / a side tank / a width match comes back whole.
TEST(bs2_undo) {
    static UndoRing u;
    static Craft bp, held, before;
    int e0, e1;
    undo_clear(&u);
    int t = core(&bp);
    before = bp;
    undo_push(&u, &bp, 0, 0);
    CHECK(bpe_fresh(&held, P_TANK_1x2) && bpe_park(&bp, &held, 6.0f, 0.0f) > 0);
    CHECK(undo_push(&u, &bp, 0, 0) == 1);
    CHECK(blueprint_attach(&bp, P_TANK_1x1, t, ATT_SIDE_R, 0.0f, 1) > 0);
    int n1 = bp.nparts;
    CHECK(undo_undo(&u, &bp, 0, 0, &e0, &e1) == 1);
    settle(&bp);
    CHECK(bp.nparts == n1 - 2 && bpj_pieces(&bp, NULL) == 2);
    CHECK(undo_undo(&u, &bp, 0, 0, &e0, &e1) == 1);
    settle(&bp);
    check_same(&bp, &before, 1e-5f);
}

// ================= C: width match =================

static float tank_fuel_scaled(int def, float w) {   // catalogue fuel x (w / catalogue w)^2, length unchanged
    float k = w / g_parts[def].w;
    return part_capacity(def) * k * k;
}

TEST(bs2_adapt_narrow_under_wide) {
    static Craft bp;
    int t = core(&bp), n0 = bp.nparts;
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(a == n0);
    float y = bp.parts[a].y;
    float mass0 = part_mass(&bp.parts[a]);
    CHECK(bpa_adapt_from(&bp, n0) == 1);
    const Part *p = &bp.parts[a];
    CHECK(p->sizeW == 2.0f && p->sizeH == 0.0f);   // length untouched, still the catalogue 2.4 m
    CHECK_NEAR(part_w(p), 2.0f, 1e-6);
    CHECK_NEAR(part_h(p), g_parts[P_TANK_1x2].h, 1e-6);
    CHECK_NEAR(p->fuel, tank_fuel_scaled(P_TANK_1x2, 2.0f), 0.5);
    CHECK(part_mass(p) > mass0);
    CHECK_NEAR(p->y, y, 1e-5);   // same length: nothing moved
    CHECK_NEAR(p->x, 0.0f, 1e-6);
    CHECK(bpj_pieces(&bp, NULL) == 1);
}

TEST(bs2_adapt_to_three_metres) {
    static Craft bp;
    blueprint_clear(&bp);
    int big = blueprint_place_root(&bp, P_TANK_3x4);
    int a = blueprint_attach(&bp, P_TANK_1x2, big, ATT_BOTTOM, 0.0f, 0);
    CHECK(bpa_adapt_from(&bp, a) == 1);
    CHECK(bp.parts[a].sizeW == 3.0f);
    CHECK_NEAR(bp.parts[a].fuel, tank_fuel_scaled(P_TANK_1x2, 3.0f), 1.0);
    // and above: a tank on the TOP node of the 3 m tank
    int b = blueprint_attach(&bp, P_TANK_2x1, big, ATT_TOP, 0.0f, 0);
    CHECK(b > 0 && bpa_adapt_from(&bp, b) == 1 && bp.parts[b].sizeW == 3.0f);
}

// An adapter has two joint widths: the one the tank sits on counts (and upside down they swap).
TEST(bs2_adapt_adapter_joints) {
    static Craft bp;
    blueprint_clear(&bp);
    int ad = blueprint_place_root(&bp, P_ADAPTER_21);   // top 1.2, bottom 2.0
    float w = 0.0f;
    CHECK(bpa_joint_width(&bp, ad, ATT_TOP, &w) && fabsf(w - 1.2f) < 1e-4f);
    CHECK(bpa_joint_width(&bp, ad, ATT_BOTTOM, &w) && fabsf(w - 2.0f) < 1e-4f);
    int up = blueprint_attach(&bp, P_TANK_2x1, ad, ATT_TOP, 0.0f, 0);   // 2 m tank on the 1.2 m end
    int dn = blueprint_attach(&bp, P_TANK_1x2, ad, ATT_BOTTOM, 0.0f, 0);   // 1.2 m tank on the 2 m end
    CHECK(up > 0 && dn > 0);
    CHECK(bpa_adapt_from(&bp, up) == 2);
    CHECK(bp.parts[up].sizeW == 1.2f);
    CHECK(bp.parts[dn].sizeW == 2.0f);
    if (part_flip_ok(P_ADAPTER_21)) {   // turned upside down the two ends swap
        static Craft fl;
        blueprint_clear(&fl);
        int a2 = blueprint_place_root(&fl, P_ADAPTER_21);
        fl.parts[a2].flip = 1;
        CHECK(part_vflip(&fl.parts[a2]));
        CHECK(bpa_joint_width(&fl, a2, ATT_TOP, &w) && fabsf(w - 2.0f) < 1e-4f);
        CHECK(bpa_joint_width(&fl, a2, ATT_BOTTOM, &w) && fabsf(w - 1.2f) < 1e-4f);
    }
    // nothing to read from a part with no joint on that node (an engine's lower end is a nozzle)
    static Craft e;
    blueprint_clear(&e);
    int en = blueprint_place_root(&e, P_ENG_LUMEN);
    CHECK(!bpa_joint_width(&e, en, ATT_BOTTOM, &w));
}

// Both of a symmetric pair adapt.
TEST(bs2_adapt_sym_twins) {
    static Craft bp;
    int t = core(&bp);
    int s = blueprint_attach(&bp, P_TANK_2x2, t, ATT_SIDE_R, 0.0f, 1);   // 2 m side tanks, x = +/- 2
    CHECK(s > 0 && bp.nparts == 4);
    int n0 = bp.nparts;
    int a = blueprint_attach(&bp, P_TANK_1x1, s, ATT_BOTTOM, 0.0f, 1);   // under the right one, twin under the left
    CHECK(a == n0 && bp.nparts == n0 + 2);
    CHECK(bpa_adapt_from(&bp, n0) == 2);
    CHECK(bp.parts[a].sizeW == 2.0f && bp.parts[a + 1].sizeW == 2.0f);
    CHECK_NEAR(bp.parts[a + 1].x, -bp.parts[a].x, 1e-5);
    CHECK_NEAR(bp.parts[a].fuel, bp.parts[a + 1].fuel, 1e-3);
}

// What the player set by hand, or carried, is never overridden; neither is a part that is not a stacked tank.
TEST(bs2_adapt_leaves_alone) {
    static Craft bp;
    int t = core(&bp);
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
    part_set_size(&bp.parts[a], 1.2f, 4.0f);   // lengthened by hand: width stays 1.2
    CHECK(bp.parts[a].sizeW == 0.0f && bp.parts[a].sizeH == 4.0f);
    CHECK(bpa_adapt_tank(&bp, a) == 0 && bp.parts[a].sizeW == 0.0f);
    part_set_size(&bp.parts[a], 1.2f, 2.4f);
    bp.parts[a].sizeW = 1.7f;                  // widened by hand
    CHECK(bpa_adapt_tank(&bp, a) == 0 && bp.parts[a].sizeW == 1.7f);
    bp.parts[a].sizeW = 0.0f;
    float fuel = bp.parts[a].fuel;
    int s = blueprint_attach(&bp, P_TANK_1x1, t, ATT_SIDE_R, 0.0f, 0);   // on a side: catalogue width
    CHECK(s > 0 && bpa_adapt_tank(&bp, s) == 0 && bp.parts[s].sizeW == 0.0f);
    CHECK(bpa_adapt_tank(&bp, 0) == 0);                                  // the pod: not a tank
    static Craft root;                                                   // a tank that is a piece's root: no joint above it
    blueprint_clear(&root);
    CHECK(blueprint_place_root(&root, P_TANK_2x4) == 0 && bpa_adapt_tank(&root, 0) == 0 && root.parts[0].sizeW == 0.0f);
    static Craft nose;                                                   // on a joint that is no part's lower end: engine bottom, nothing to read
    blueprint_clear(&nose);
    CHECK(blueprint_place_root(&nose, P_ENG_LUMEN) == 0);
    int nt = blueprint_attach(&nose, P_TANK_2x2, 0, ATT_BOTTOM, 0.0f, 0);
    CHECK(nt < 0 || bpa_adapt_tank(&nose, nt) == 0);
    CHECK(bpa_adapt_tank(&bp, -1) == 0 && bpa_adapt_tank(&bp, 99) == 0);
    CHECK(bp.parts[a].fuel == fuel);
    // a tank that already matches stays catalogue (sizeW 0): the save is exactly as before
    int m = blueprint_attach(&bp, P_TANK_2x1, a, ATT_BOTTOM, 0.0f, 0);   // under the 1x2: its 1.2 m joint
    CHECK(m > 0);
    bp.parts[a].sizeW = 0.0f;
    // a joint that is no class width (a hand-set 1.5 m tank): nothing to match, tank stays catalogue
    static Craft odd;
    blueprint_clear(&odd);
    int o = blueprint_place_root(&odd, P_TANK_2x2);
    part_set_size(&odd.parts[o], 1.5f, 2.0f);
    int oc = blueprint_attach(&odd, P_TANK_2x2, o, ATT_BOTTOM, 0.0f, 0);
    CHECK(oc > 0 && odd.parts[o].sizeW > 0.0f);
    CHECK(bpa_adapt_tank(&odd, oc) == 0 && odd.parts[oc].sizeW == 0.0f && odd.parts[oc].sizeH == 0.0f);
    static Craft same;
    blueprint_clear(&same);
    int r = blueprint_place_root(&same, P_TANK_2x4);
    int q = blueprint_attach(&same, P_TANK_2x2, r, ATT_BOTTOM, 0.0f, 0);
    CHECK(bpa_adapt_from(&same, q) == 0 && same.parts[q].sizeW == 0.0f && same.parts[q].sizeH == 0.0f);
}

// The wider tank is not forced in where it would sink into another part.
TEST(bs2_adapt_overlap_keeps_catalogue) {
    static Craft bp;
    int t = core(&bp);
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(a > 0);
    // a loose tank beside it: clear of the 1.2 m tank, but the 2 m width would sink into it
    Part *x = &bp.parts[bp.nparts];
    memset(x, 0, sizeof *x);
    x->def = P_TANK_1x1;
    x->parent = -1;
    x->attach = ATT_ROOT;
    x->stage = -1;
    x->x = 1.5f;
    x->y = bp.parts[a].y;
    bp.nparts++;
    CHECK(!bpj_overlap(&bp.parts[a], x));
    CHECK(bpa_adapt_from(&bp, a) == 0 && bp.parts[a].sizeW == 0.0f);
}

// An adapted design saves and loads: text and QR keep the width.
TEST(bs2_adapt_roundtrip) {
    static Craft bp, in;
    static char text[BPQR_TEXT_MAX];
    int t = core(&bp);
    int a = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(bpa_adapt_from(&bp, a) == 1);
    CHECK(blueprint_save(&bp, "build-host/bs2_adapt.txt") == 0);
    CHECK(blueprint_load(&in, "build-host/bs2_adapt.txt") == 0);
    check_same(&bp, &in, 1e-3f);
    CHECK(in.parts[a].sizeW == 2.0f);
    remove("build-host/bs2_adapt.txt");
    int n = bpqr_pack(&bp, NULL, text, sizeof text);
    CHECK(n > 0 && bpqr_unpack(text, n, &in) == 0);
    check_same(&bp, &in, 2e-3f);
}
