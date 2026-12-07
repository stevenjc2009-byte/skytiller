// test_builder_gap.c - ASK-1: deleting a middle part leaves the parts above and below where they
// are, with a gap; the loose piece can be joined again, moved, saved, sent and staged.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_join.h"
#include "sim/blueprint_qr.h"
#include "sim/fairing.h"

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

static int parents_first(const Craft *bp) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].parent >= i) return 0;
    return 1;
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

// Every middle part, whichever part is the root: the others stay exactly where they were, GO is
// refused, and the same part put back in the gap joins both pieces again.
TEST(bgap_delete_and_refill_any_part) {
    for (int first = 0; first < 6; first++)
        for (int del = 0; del < 6; del++) {
            static Craft bp, was, held;
            int map[CRAFT_MAX_PARTS];
            char msg[48];
            two_stage(&bp, first);
            CHECK(bp.nparts == 6);
            settle(&bp);
            was = bp;
            int nb = 0;
            for (int i = 0; i < 6; i++) {
                int p = bp.parts[i].parent;
                nb += i == del ? p >= 0 : p == del;
            }
            CHECK(bpe_detach(&bp, del, 1, &held, map) == 1);
            settle(&bp);
            CHECK(bp.nparts == 5);
            CHECK_MSG(bpj_pieces(&bp, NULL) == nb, "first %d del %d: %d pieces, want %d", first, del,
                      bpj_pieces(&bp, NULL), nb);
            for (int i = 0; i < 6; i++)
                if (i != del) CHECK_MSG(same_place(&bp, map[i], &was, i), "first %d del %d: part %d moved",
                                        first, del, i);
            CHECK(parents_first(&bp));
            if (was.parts[del].def != P_POD1) {
                int ok = blueprint_validate(&bp, msg, sizeof msg);
                CHECK_MSG(nb == 1 ? ok : !ok && strcmp(msg, "PARTS NOT CONNECTED") == 0,
                          "first %d del %d: %d %s", first, del, ok, msg);
            }
            // back into the gap, found the way the builder finds it
            int par, att;
            float off;
            const Part *d = &was.parts[del];
            CHECK_MSG(blueprint_find_attach(&bp, d->def, d->x + 0.1f, d->y + 0.1f, 1.0f, &par, &att, &off),
                      "first %d del %d: nothing found", first, del);
            CHECK(bpe_graft(&bp, &held, par, att, off, 1) >= 0);
            settle(&bp);
            CHECK_MSG(bpj_pieces(&bp, NULL) == 1 && bp.nparts == 6, "first %d del %d: %d pieces", first, del,
                      bpj_pieces(&bp, NULL));
            CHECK(parents_first(&bp));
            for (int i = 0; i < 6; i++) {
                int j = find_def(&bp, was.parts[i].def);
                CHECK_MSG(same_place(&bp, j, &was, i), "first %d del %d: part %d not back", first, del, i);
            }
            CHECK(blueprint_validate(&bp, msg, sizeof msg));
        }
}

// Three tanks in a stack, the MIDDLE one lifted out the way the builder does it (bpe_detach, then the
// settle step, run twice): every other part stays exactly where it was, nothing joins or moves, and
// the two pieces are left apart. Default tanks, resized lengths, and with symmetry on and off.
TEST(bgap_middle_tank_removal_moves_nothing) {
    static const float len[3][3] = { { 0, 0, 0 }, { 6.5f, 2.5f, 9.0f }, { 1.0f, 12.0f, 0.5f } };   // 0 = catalogue
    for (int k = 0; k < 3; k++)
        for (int sym = 0; sym < 2; sym++) {
            static Craft bp, was, held;
            int map[CRAFT_MAX_PARTS], t[3];
            blueprint_clear(&bp);
            int pod = blueprint_place_root(&bp, P_POD1);
            t[0] = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
            t[1] = blueprint_attach(&bp, P_TANK_2x4, t[0], ATT_BOTTOM, 0.0f, 0);
            t[2] = blueprint_attach(&bp, P_TANK_2x4, t[1], ATT_BOTTOM, 0.0f, 0);
            CHECK(t[0] > 0 && t[1] > t[0] && t[2] > t[1]);
            for (int i = 0; i < 3; i++)
                if (len[k][i] > 0.0f) part_set_size(&bp.parts[t[i]], g_parts[P_TANK_2x4].w, len[k][i]);
            CHECK_MSG(settle(&bp) == 0 && bpj_pieces(&bp, NULL) == 1, "k %d: stack not whole", k);
            was = bp;
            CHECK(bpe_detach(&bp, t[1], sym, &held, map) == 1);
            CHECK(settle(&bp) == 0);   // nothing re-attached
            CHECK(settle(&bp) == 0);
            CHECK_MSG(bp.nparts == was.nparts - 1, "k %d sym %d: %d parts", k, sym, bp.nparts);
            CHECK_MSG(bpj_pieces(&bp, NULL) == 2, "k %d sym %d: %d pieces", k, sym, bpj_pieces(&bp, NULL));
            CHECK(map[t[1]] == -1);
            for (int i = 0; i < was.nparts; i++) {
                if (i == t[1]) continue;
                int j = map[i];
                CHECK_MSG(j >= 0 && bp.parts[j].x == was.parts[i].x && bp.parts[j].y == was.parts[i].y,
                          "k %d sym %d: part %d (%s) moved", k, sym, i, g_parts[was.parts[i].def].name);
                CHECK(j >= 0 && bp.parts[j].def == was.parts[i].def && part_h(&bp.parts[j]) == part_h(&was.parts[i]));
            }
            CHECK(parents_first(&bp));
            CHECK(held.nparts == 1 && held.parts[0].def == P_TANK_2x4);
        }
}

// Deleting the top pod: the rest stays, nothing to launch with; a new pod on top works.
TEST(bgap_top_pod) {
    static Craft bp, was;
    char msg[48];
    two_stage(&bp, 0);
    was = bp;
    CHECK(bpe_detach(&bp, 0, 1, NULL, NULL) == 1);
    settle(&bp);
    CHECK(bp.nparts == 5 && bpj_pieces(&bp, NULL) == 1);
    for (int i = 0; i < 5; i++) CHECK(same_place(&bp, i, &was, i + 1));
    CHECK(!blueprint_validate(&bp, msg, sizeof msg) && strcmp(msg, "NEEDS A COMMAND POD") == 0);
    blueprint_autostage(&bp);
    CHECK(blueprint_attach(&bp, P_POD1, 0, ATT_TOP, 0.0f, 1) >= 0);
    CHECK(blueprint_validate(&bp, msg, sizeof msg));
}

// Fairing base in the middle: its shell halves go with it, the payload and the rest stay.
TEST(bgap_fairing_base) {
    static Craft bp, was, held;
    blueprint_clear(&bp);
    int t = blueprint_place_root(&bp, P_TANK_2x4);
    int f = blueprint_attach(&bp, P_FAIRING_2, t, ATT_TOP, 0.0f, 0);
    CHECK(f > 0);
    int pod = blueprint_attach(&bp, P_POD1, f, ATT_TOP, 0.0f, 0);
    CHECK(pod > 0);
    fairing_upgrade(&bp, 1);
    blueprint_layout(&bp);
    int shells = 0;
    for (int i = 0; i < bp.nparts; i++) shells += g_parts[bp.parts[i].def].kind == PK_SHELL;
    CHECK(shells == 2);
    was = bp;
    int map[CRAFT_MAX_PARTS];
    CHECK(bpe_detach(&bp, f, 1, &held, map) == 3 && held.nparts == 3);
    settle(&bp);
    CHECK(bp.nparts == 2 && bpj_pieces(&bp, NULL) == 2);
    CHECK(same_place(&bp, map[t], &was, t) && same_place(&bp, map[pod], &was, pod));
    int par, att;
    float off;
    CHECK(blueprint_find_attach(&bp, P_FAIRING_2, was.parts[f].x, was.parts[f].y, 0.5f, &par, &att, &off));
    CHECK(bpe_graft(&bp, &held, par, att, off, 1) >= 0);
    settle(&bp);
    CHECK(bp.nparts == was.nparts && bpj_pieces(&bp, NULL) == 1);
}

// Boosters on side clamps: deleting a clamp (and its twin) leaves both boosters floating where
// they are; the clamps put back hold them again. Deleting the core takes clamps and boosters.
static void boosters(Craft *bp, int *clamp, int *tank) {
    blueprint_clear(bp);
    int pod = blueprint_place_root(bp, P_POD1);
    int t = blueprint_attach(bp, P_TANK_2x8, pod, ATT_BOTTOM, 0.0f, 0);
    *clamp = blueprint_attach(bp, P_SIDESEP, t, ATT_SIDE_R, 0.5f, 1);
    *tank = blueprint_attach(bp, P_TANK_1x4, *clamp, ATT_SIDE_R, 0.3f, 1);
    blueprint_attach(bp, P_ENG_WREN, *tank, ATT_BOTTOM, 0.0f, 1);
}

TEST(bgap_side_clamp) {
    static Craft bp, was, held;
    int c, t, map[CRAFT_MAX_PARTS];
    boosters(&bp, &c, &t);
    CHECK(bp.nparts == 8);
    was = bp;
    CHECK(bpe_detach(&bp, c, 1, &held, map) == 2 && held.nparts == 1);
    settle(&bp);
    CHECK(bp.nparts == 6 && bpj_pieces(&bp, NULL) == 3);
    for (int i = 0; i < 8; i++)
        if (map[i] >= 0) CHECK(same_place(&bp, map[i], &was, i));
    int par, att;
    float off;
    CHECK(blueprint_find_attach(&bp, P_SIDESEP, was.parts[c].x, was.parts[c].y, 1.0f, &par, &att, &off));
    CHECK(bpe_graft(&bp, &held, par, att, off, 1) >= 0);
    CHECK(settle(&bp) == 2);
    CHECK(bp.nparts == 8 && bpj_pieces(&bp, NULL) == 1);
    for (int i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_TANK_1x4) {
            CHECK(g_parts[bp.parts[bp.parts[i].parent].def].kind == PK_SIDESEP);
            CHECK_NEAR(fabsf(bp.parts[i].x), fabsf(was.parts[t].x), 1e-4);
            CHECK_NEAR(bp.parts[i].y, was.parts[t].y, 1e-4);
        }
    // a booster tank taken out of the middle: its engine stays, on both sides
    boosters(&bp, &c, &t);
    was = bp;
    CHECK(bpe_detach(&bp, t, 1, &held, map) == 2);
    settle(&bp);
    CHECK(bp.nparts == 6 && bpj_pieces(&bp, NULL) == 3);
    for (int i = 0; i < 8; i++)
        if (map[i] >= 0) CHECK(same_place(&bp, map[i], &was, i));
    // the core gone: clamps and what they hold go too
    boosters(&bp, &c, &t);
    CHECK(bpe_detach(&bp, 1, 1, &held, NULL) == 7);
    CHECK(bp.nparts == 1);
}

// The loose piece as one: taken whole (with its twin), refused for the main piece, dropped back.
TEST(bgap_piece_move) {
    static Craft bp, held;
    two_stage(&bp, 5);   // root = the bottom engine, so the piece must turn round
    settle(&bp);
    int dec = find_def(&bp, P_DECOUPLER_2), map[CRAFT_MAX_PARTS];
    CHECK(bpe_detach(&bp, dec, 1, NULL, NULL) == 1);
    settle(&bp);
    int pod = find_def(&bp, P_POD1), eng = find_def(&bp, P_ENG_HERON);
    CHECK(bpe_detach_piece(&bp, pod, 1, &held, map) == 0 && bp.nparts == 5);
    CHECK(bpe_detach_piece(&bp, eng, 1, &held, map) == 2);
    CHECK(held.nparts == 2 && held.parts[0].def == P_TANK_2x2);   // the end facing the main piece
    CHECK(bp.nparts == 3 && bpj_pieces(&bp, NULL) == 1);
    CHECK(bpe_graft(&bp, &held, find_def(&bp, P_ENG_LUMEN), ATT_BOTTOM, 0.0f, 1) >= 0);
    settle(&bp);
    CHECK(bp.nparts == 5 && bpj_pieces(&bp, NULL) == 1);
    int t2 = find_def(&bp, P_TANK_2x2), h = find_def(&bp, P_ENG_HERON), l = find_def(&bp, P_ENG_LUMEN);
    CHECK(bp.parts[h].y < bp.parts[t2].y && bp.parts[t2].y < bp.parts[l].y);   // not upside down
    // both boosters loose: the twin piece goes along
    int c, t;
    boosters(&bp, &c, &t);
    bpe_detach(&bp, c, 1, NULL, map);
    CHECK(bpe_detach_piece(&bp, map[t], 1, &held, NULL) == 4 && held.nparts == 2 && bp.nparts == 2);
    boosters(&bp, &c, &t);
    bpe_detach(&bp, c, 1, NULL, map);
    CHECK(bpe_detach_piece(&bp, map[t], 0, &held, NULL) == 2 && bp.nparts == 4);
}

// A part too long for the gap is refused; a short one leaves a smaller gap.
TEST(bgap_fit) {
    static Craft bp;
    int par, att;
    float off;
    two_stage(&bp, 0);
    CHECK(bpe_detach(&bp, find_def(&bp, P_DECOUPLER_2), 1, NULL, NULL) == 1);
    settle(&bp);
    CHECK(blueprint_attach(&bp, P_TANK_2x4, find_def(&bp, P_ENG_LUMEN), ATT_BOTTOM, 0.0f, 1) < 0);
    two_stage(&bp, 0);
    CHECK(bpe_detach(&bp, find_def(&bp, P_TANK_2x4), 1, NULL, NULL) == 1);
    settle(&bp);
    float y = bp.parts[find_def(&bp, P_ENG_LUMEN)].y;
    CHECK(blueprint_find_attach(&bp, P_TANK_2x2, 0.0f, -1.5f, 3.0f, &par, &att, &off));
    CHECK(blueprint_attach(&bp, P_TANK_2x2, find_def(&bp, P_POD1), ATT_BOTTOM, 0.0f, 1) >= 0);
    settle(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 2);
    CHECK_NEAR(bp.parts[find_def(&bp, P_ENG_LUMEN)].y, y, 1e-5);
}

// A resized tank goes back into its own gap with its own size (not the catalogue one).
TEST(bgap_resized_tank_back) {
    for (int k = 0; k < 2; k++) {
        static Craft bp, held, was;
        int par, att;
        float off;
        two_stage(&bp, 0);
        int t = find_def(&bp, P_TANK_2x4);
        part_set_size(&bp.parts[t], g_parts[P_TANK_2x4].w, g_parts[P_TANK_2x4].h * (k ? 1.5f : 0.5f));
        blueprint_layout(&bp);
        was = bp;
        CHECK(bpe_detach(&bp, t, 1, &held, NULL) == 1);
        settle(&bp);
        blueprint_place_like(&held.parts[0]);
        CHECK(blueprint_find_attach(&bp, P_TANK_2x4, 0.0f, was.parts[t].y, 0.5f, &par, &att, &off));
        blueprint_place_like(NULL);
        CHECK(bpe_graft(&bp, &held, par, att, off, 1) >= 0);
        CHECK(settle(&bp) == 1 && bpj_pieces(&bp, NULL) == 1);
        CHECK_NEAR(part_h(&bp.parts[find_def(&bp, P_TANK_2x4)]), part_h(&was.parts[t]), 1e-5);
        CHECK_NEAR(bp.parts[find_def(&bp, P_ENG_HERON)].y, was.parts[5].y, 1e-3);
    }
}

// Fins that came with a tank must not sink into another piece when it is dropped.
TEST(bgap_graft_overlap_refused) {
    static Craft bp, held, was;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t1 = blueprint_attach(&bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_SIDESEP, t1, ATT_SIDE_R, 1.9f, 1);
    int c = find_def(&bp, P_SIDESEP);
    CHECK(blueprint_attach(&bp, P_TANK_2x8, c, ATT_SIDE_R, 0.0f, 1) >= 0);
    CHECK(bpe_detach(&bp, t1, 1, &held, NULL) == 5);
    CHECK(blueprint_attach(&bp, P_TANK_3x8, 0, ATT_TOP, 0.0f, 0) >= 0);   // a wide tank above the pod
    was = bp;
    int r = bpe_graft(&bp, &held, 0, ATT_BOTTOM, 0.0f, 1);
    int hit = 0;
    for (int i = was.nparts; i < bp.nparts; i++)
        for (int j = 0; j < was.nparts; j++)
            hit |= bp.parts[i].parent != j && bpj_overlap(&bp.parts[i], &bp.parts[j]);
    CHECK_MSG(!hit, "grafted parts overlap (r %d)", r);
    CHECK(r < 0 && bp.nparts == was.nparts && memcmp(&bp, &was, sizeof bp) == 0);
}

// A longer tank next to the gap pushes the loose piece, never sinks into it.
TEST(bgap_push) {
    static Craft bp;
    two_stage(&bp, 0);
    CHECK(bpe_detach(&bp, find_def(&bp, P_DECOUPLER_2), 1, NULL, NULL) == 1);
    settle(&bp);
    float y = bp.parts[find_def(&bp, P_TANK_2x2)].y;
    int t = find_def(&bp, P_TANK_2x4);
    part_set_size(&bp.parts[t], g_parts[P_TANK_2x4].w, g_parts[P_TANK_2x4].h + 3.0f);
    settle(&bp);
    for (int i = 0; i < bp.nparts; i++)
        for (int j = 0; j < i; j++) CHECK(!bpj_overlap(&bp.parts[i], &bp.parts[j]));
    CHECK(bp.parts[find_def(&bp, P_TANK_2x2)].y < y - 1.0f);   // downwards
    CHECK_NEAR(bp.parts[find_def(&bp, P_POD1)].y, 0.0, 1e-6);
}

static void check_same(const Craft *a, const Craft *b, float tol) {
    CHECK(a->nparts == b->nparts);
    for (int i = 0; i < a->nparts && i < b->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
        CHECK(p->def == q->def && p->parent == q->parent && p->attach == q->attach && p->stage == q->stage);
        CHECK_NEAR(p->x, q->x, tol);
        CHECK_NEAR(p->y, q->y, tol);
    }
}

// Saved, loaded and sent by QR with the gap; a whole design still writes the old formats.
TEST(bgap_save_load_qr) {
    static Craft bp, in;
    static char text[BPQR_TEXT_MAX];
    char head[40] = "";
    two_stage(&bp, 0);
    blueprint_autostage(&bp);
    blueprint_save(&bp, "build-host/bgap.txt");
    FILE *f = fopen("build-host/bgap.txt", "r");
    CHECK(f && fgets(head, sizeof head, f) && strcmp(head, "SKYTILLER_CRAFT 2\n") == 0);
    if (f) fclose(f);
    int n = bpqr_pack(&bp, NULL, text, sizeof text);
    CHECK(n > 0);
    static Craft ref;
    ref = bp;
    CHECK(bpqr_unpack(text, n, &in) == 0);
    check_same(&ref, &in, 1e-3f);

    CHECK(bpe_detach(&bp, find_def(&bp, P_ENG_LUMEN), 1, NULL, NULL) == 1);
    settle(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 2);
    CHECK(blueprint_save(&bp, "build-host/bgap.txt") == 0);
    f = fopen("build-host/bgap.txt", "r");
    CHECK(f && fgets(head, sizeof head, f) && strcmp(head, "SKYTILLER_CRAFT 3\n") == 0);
    if (f) fclose(f);
    CHECK(blueprint_load(&in, "build-host/bgap.txt") == 0);
    check_same(&bp, &in, 1e-3f);
    CHECK(settle(&in) == 0 && bpj_pieces(&in, NULL) == 2);
    n = bpqr_pack(&bp, NULL, text, sizeof text);
    CHECK(n > 0);
    CHECK(bpqr_unpack(text, n, &in) == 0);
    check_same(&bp, &in, 2e-3f);
    remove("build-host/bgap.txt");
    // a damaged file: a loose root in a version 2 file is still refused
    f = fopen("build-host/bgap.txt", "w");
    CHECK(f != NULL);
    if (f) {
        fprintf(f, "SKYTILLER_CRAFT 2\nname X\nparts 2\n%s -1 0 0 0 -1 0 0 0\n%s -1 0 0 0 -1 0 0 0\n",
                g_parts[P_POD1].sprite, g_parts[P_TANK_1x2].sprite);
        fclose(f);
    }
    CHECK(blueprint_load(&in, "build-host/bgap.txt") != 0);
    remove("build-host/bgap.txt");
}

// Stages: the loose lower piece keeps firing first; the design stays launchable once refilled.
TEST(bgap_stages) {
    static Craft bp;
    two_stage(&bp, 0);
    blueprint_autostage(&bp);
    int h0 = bp.parts[find_def(&bp, P_ENG_HERON)].stage;
    CHECK(h0 == 0);
    CHECK(bpe_detach(&bp, find_def(&bp, P_ENG_LUMEN), 1, NULL, NULL) == 1);
    settle(&bp);
    blueprint_autostage(&bp);
    CHECK(bp.parts[find_def(&bp, P_ENG_HERON)].stage == 0);
    CHECK(bp.parts[find_def(&bp, P_DECOUPLER_2)].stage >= 0);
    CHECK(blueprint_attach(&bp, P_ENG_LUMEN, find_def(&bp, P_TANK_2x4), ATT_BOTTOM, 0.0f, 0) >= 0);
    settle(&bp);
    blueprint_autostage(&bp);
    CHECK(bpj_pieces(&bp, NULL) == 1);
    CHECK(bp.parts[find_def(&bp, P_ENG_HERON)].stage < bp.parts[find_def(&bp, P_ENG_LUMEN)].stage);
}
