// test_builder_gap2.c - ASK-1: undo / redo with a loose piece, and a design whose pod is at the bottom.
#include <math.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_join.h"
#include "sim/undo.h"

static int find_def(const Craft *bp, int def) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].def == def) return i;
    return -1;
}

static int same_place(const Craft *a, int i, const Craft *b, int j) {
    return fabsf(a->parts[i].x - b->parts[j].x) < 1e-4f && fabsf(a->parts[i].y - b->parts[j].y) < 1e-4f;
}

// What the builder does after every edit (builder_gap.c bld_settle).
static int settle(Craft *bp) {
    blueprint_layout(bp);
    bpj_push(bp);
    int n = bpj_join(bp, NULL);
    if (n) blueprint_layout(bp);
    return n;
}

// pod / tank 2x4 / heron / decoupler / tank 2x2 / lumen, root = part `first` of that list
static void two_stage(Craft *bp, int first) {
    static const int d[6] = { P_POD1, P_TANK_2x4, P_ENG_LUMEN, P_DECOUPLER_2, P_TANK_2x2, P_ENG_HERON };
    blueprint_clear(bp);
    blueprint_place_root(bp, d[first]);
    int up = 0, dn = 0;
    for (int k = first - 1; k >= 0; k--) up = blueprint_attach(bp, d[k], up, ATT_TOP, 0.0f, 0);
    for (int k = first + 1; k < 6; k++) dn = blueprint_attach(bp, d[k], dn, ATT_BOTTOM, 0.0f, 0);
}

// The pod is the lowest part: the piece above it is the loose one, it joins from above.
TEST(bgap_pod_below) {
    static Craft bp, was;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_TANK_2x4);
    int t = blueprint_attach(&bp, P_TANK_2x2, 0, ATT_BOTTOM, 0.0f, 0);
    CHECK(t > 0 && blueprint_attach(&bp, P_POD1, t, ATT_BOTTOM, 0.0f, 0) > 0);
    settle(&bp);
    was = bp;
    CHECK(bpe_detach(&bp, t, 1, NULL, NULL) == 1);
    settle(&bp);
    CHECK(bp.nparts == 2 && bpj_pieces(&bp, NULL) == 2);
    int pod = find_def(&bp, P_POD1);
    CHECK(bpj_main(&bp) == pod && same_place(&bp, pod, &was, 2));
    CHECK(blueprint_attach(&bp, P_TANK_2x2, pod, ATT_TOP, 0.0f, 0) >= 0);
    settle(&bp);
    CHECK(bp.nparts == 3 && bpj_pieces(&bp, NULL) == 1);
    CHECK(same_place(&bp, find_def(&bp, P_POD1), &was, 2));
    CHECK(same_place(&bp, find_def(&bp, P_TANK_2x2), &was, 1));
    CHECK(same_place(&bp, find_def(&bp, P_TANK_2x4), &was, 0));
}

// Undo / redo with a loose piece, and moving only the loose piece is a step of its own.
TEST(bgap_undo_redo) {
    static UndoRing u;
    static Craft bp, whole, gap, moved;
    int e0, e1;
    undo_clear(&u);
    two_stage(&bp, 0);
    settle(&bp);
    whole = bp;
    undo_push(&u, &bp, 0, 0);
    CHECK(bpe_detach(&bp, find_def(&bp, P_ENG_LUMEN), 1, NULL, NULL) == 1);
    settle(&bp);
    gap = bp;
    CHECK(craft_seats(&bp) == 1);
    CHECK(undo_push(&u, &bp, 0, 0) == 1);
    int r = find_def(&bp, P_DECOUPLER_2);
    CHECK(bp.parts[r].parent < 0);
    for (int i = r; i < bp.nparts; i++) bp.parts[i].y -= 2.0f;
    settle(&bp);
    moved = bp;
    CHECK(undo_push(&u, &bp, 0, 0) == 1);   // same parts, only the loose piece moved: its own step
    undo_discard_last(&u);
    int pod = find_def(&bp, P_POD1);   // without its pod: no seats, GO refuses
    static Craft np;
    np = bp;
    char msg[48];
    CHECK(bpe_detach(&np, pod, 1, NULL, NULL) == 1 && craft_seats(&np) == 0);
    CHECK(blueprint_validate(&np, msg, sizeof msg) == 0 && strcmp(msg, "NEEDS A COMMAND POD") == 0);
    CHECK(undo_undo(&u, &bp, 0, 0, &e0, &e1) == 1);
    settle(&bp);   // the builder lays the design out again after every undo
    CHECK(bp.nparts == 5 && bpj_pieces(&bp, NULL) == 2);
    for (int i = 0; i < 5; i++) CHECK(same_place(&bp, i, &gap, i));
    CHECK(undo_undo(&u, &bp, 0, 0, &e0, &e1) == 1);
    settle(&bp);
    CHECK(bp.nparts == 6 && bpj_pieces(&bp, NULL) == 1);
    for (int i = 0; i < 6; i++) CHECK(same_place(&bp, i, &whole, i) && bp.parts[i].def == whole.parts[i].def);
    CHECK(undo_redo(&u, &bp, &e0, &e1) == 1 && undo_redo(&u, &bp, &e0, &e1) == 1);
    settle(&bp);
    CHECK(bp.nparts == 5);
    for (int i = 0; i < 5; i++) CHECK(same_place(&bp, i, &moved, i));
}

// A loose piece can be put down anywhere it has room; its mirrored piece moves the other way.
TEST(bgap_move_piece) {
    static Craft bp, was;
    two_stage(&bp, 0);
    settle(&bp);
    CHECK(bpe_detach(&bp, find_def(&bp, P_ENG_LUMEN), 1, NULL, NULL) == 1);
    settle(&bp);
    was = bp;
    int h = find_def(&bp, P_ENG_HERON), pod = find_def(&bp, P_POD1);
    CHECK(bpe_move_piece(&bp, pod, 0.0f, 5.0f, 1) == 0);                // the main piece stays
    CHECK(bpe_move_piece(&bp, h, 0.0f, 5.0f, 1) == 0);                  // into the tank above
    for (int i = 0; i < bp.nparts; i++) CHECK(same_place(&bp, i, &was, i));
    CHECK(bpe_move_piece(&bp, h, 4.0f, -3.0f, 1) == 1);
    settle(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 2);
    for (int i = 0; i < bp.nparts; i++) {
        int loose = bp.parts[i].def == P_DECOUPLER_2 || bp.parts[i].def == P_TANK_2x2 || bp.parts[i].def == P_ENG_HERON;
        CHECK_NEAR(bp.parts[i].x - was.parts[i].x, loose ? 4.0f : 0.0f, 1e-4);
        CHECK_NEAR(bp.parts[i].y - was.parts[i].y, loose ? -3.0f : 0.0f, 1e-4);
    }
    // up against the tank above: joined
    float gap = (bp.parts[find_def(&bp, P_TANK_2x4)].y - part_h(&bp.parts[find_def(&bp, P_TANK_2x4)]) * 0.5f) -
                (bp.parts[find_def(&bp, P_DECOUPLER_2)].y + part_h(&bp.parts[find_def(&bp, P_DECOUPLER_2)]) * 0.5f);
    CHECK(gap > 1.0f && bpe_move_piece(&bp, h, -4.0f, gap, 1) == 1);
    settle(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 1);
    // two boosters left by their deleted clamps: both move out
    two_stage(&bp, 0);
    int c = blueprint_attach(&bp, P_SIDESEP, find_def(&bp, P_TANK_2x4), ATT_SIDE_R, 0.0f, 1);
    CHECK(c >= 0 && blueprint_attach(&bp, P_SRB_S, c, ATT_SIDE_R, 0.0f, 1) >= 0);
    settle(&bp);
    CHECK(bpe_detach(&bp, find_def(&bp, P_SIDESEP), 1, NULL, NULL) == 2 && bpj_pieces(&bp, NULL) == 3);
    int a = find_def(&bp, P_SRB_S), b = bpe_twin(&bp, a);
    float out = bp.parts[a].x > 0.0f ? 1.0f : -1.0f, x0 = fabsf(bp.parts[a].x);
    CHECK(b >= 0 && bpe_move_piece(&bp, a, out, 0.0f, 1) == 2);
    CHECK_NEAR(fabsf(bp.parts[a].x), x0 + 1.0f, 1e-4);
    CHECK_NEAR(bp.parts[b].x, -bp.parts[a].x, 1e-4);
    CHECK(bpe_move_piece(&bp, a, -out, 0.0f, 0) == 1);   // symmetry off: only this one
    CHECK_NEAR(fabsf(bp.parts[b].x), x0 + 1.0f, 1e-4);
}
