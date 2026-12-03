// test_builder_mis.c - wave 3 "mis" bugs M1-M3: moves past the save limit, symmetry taking the
// main piece, and symmetric placing that leaves the twins inside each other.
#include <math.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_join.h"
#include "sim/blueprint_qr.h"

static int find_def(const Craft *bp, int def) {
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].def == def) return i;
    return -1;
}

// pod (root) with a loose tank piece far to the side
static void pod_and_loose(Craft *bp) {
    blueprint_clear(bp);
    blueprint_place_root(bp, P_POD1);
    int t = bp->nparts++;
    memset(&bp->parts[t], 0, sizeof bp->parts[t]);
    bp->parts[t].def = P_TANK_2x2;
    bp->parts[t].parent = -1;
    bp->parts[t].attach = ATT_ROOT;
    bp->parts[t].x = 6.0f;
    bp->parts[t].y = 0.0f;
    bp->parts[t].stage = -1;
}

// M1: five drags of 50 m must not reach a design the save and the QR code refuse.
TEST(mis_move_limit) {
    static Craft bp, was, back;
    char txt[BPQR_TEXT_MAX];
    pod_and_loose(&bp);
    int moved = 0, ok = 1;
    for (int k = 0; k < 5; k++) {
        was = bp;
        if (bpe_move_piece(&bp, 1, 50.0f, 0.0f, 0)) moved++;
        else if (memcmp(&was, &bp, sizeof bp) != 0) ok = 0;   // a refusal leaves the design as it was
    }
    CHECK(ok);
    CHECK(moved >= 1 && moved < 5);
    CHECK(fabsf(bp.parts[1].x) <= 150.0f);
    int n = bpqr_pack(&bp, "FAR", txt, sizeof txt);
    CHECK(n > 0 && bpqr_unpack(txt, n, &back) == 0 && back.nparts == bp.nparts);
}

// M2: with symmetry on, moving or deleting the loose twin of the main piece leaves the main piece.
TEST(mis_sym_keeps_main) {
    static Craft bp;
    for (int mode = 0; mode < 2; mode++) {
        blueprint_clear(&bp);
        blueprint_place_root(&bp, P_TANK_2x4);
        int c = blueprint_attach(&bp, P_SIDESEP, 0, ATT_SIDE_R, 0.0f, 1);
        CHECK(c >= 0 && blueprint_attach(&bp, P_SRB_S, c, ATT_SIDE_R, 0.0f, 1) >= 0);
        blueprint_layout(&bp);
        CHECK(bpe_detach(&bp, find_def(&bp, P_SIDESEP), 1, NULL, NULL) == 2);
        int a = find_def(&bp, P_SRB_S), b = bpe_twin(&bp, a);
        CHECK(b >= 0 && bp.parts[a].parent < 0 && bp.parts[b].parent < 0);
        Part tmp = bp.parts[0];   // the SRB at +x becomes part 0 (the main piece), the tank is loose
        bp.parts[0] = bp.parts[a];
        bp.parts[a] = tmp;
        for (int i = 0; i < bp.nparts; i++) CHECK(bp.parts[i].parent < 0);
        int n0 = bp.nparts, m = bpj_main(&bp);
        CHECK(m == 0);
        int twin = bpe_twin(&bp, 0);
        CHECK(twin > 0);
        int r = mode ? bpe_detach_piece(&bp, twin, 1, NULL, NULL) : bpe_detach(&bp, twin, 1, NULL, NULL);
        CHECK_MSG(r >= 1, "mode %d r %d", mode, r);
        CHECK_MSG(bp.nparts == n0 - 1, "mode %d: %d parts left of %d (main must stay)", mode, bp.nparts, n0);
        CHECK(find_def(&bp, P_SRB_S) >= 0 && find_def(&bp, P_TANK_2x4) >= 0);
    }
}

// M3: after a symmetric graft no part of one copy may sit inside a part of the other copy.
static int copies_overlap(const Craft *bp, int n0) {
    for (int i = n0; i < bp->nparts; i++)
        for (int j = i + 1; j < bp->nparts; j++)
            if (bp->parts[i].x * bp->parts[j].x < 0.0f && bpj_overlap(&bp->parts[i], &bp->parts[j])) return 1;
    return 0;
}

TEST(mis_graft_twin_overlap) {
    static Craft bp, held;
    static const int core[3] = { P_TANK_0S, P_TANK_0M, P_TANK_1S };
    static const int mid[3] = { P_TANK_0S, P_TANK_0M, P_TANK_1S };
    static const int top[3] = { P_TANK_3S, P_TANK_3L, P_TANK_3x4 };
    static const int deco[2] = { P_SIDESEP_L, P_SIDESEP };
    int refused = 0, accepted = 0;
    for (int c = 0; c < 3; c++)
        for (int m = 0; m < 3; m++)
            for (int t = 0; t < 3; t++)
                for (int d = 0; d < 2; d++) {
                    blueprint_clear(&bp);
                    blueprint_place_root(&bp, core[c]);
                    blueprint_clear(&held);
                    blueprint_place_root(&held, deco[d]);
                    int a = blueprint_attach(&held, mid[m], 0, ATT_SIDE_R, 0.0f, 0);
                    if (a < 0 || blueprint_attach(&held, top[t], a, ATT_TOP, 0.0f, 0) < 0) continue;
                    int n0 = bp.nparts;
                    int idx = bpe_graft(&bp, &held, 0, ATT_SIDE_R, 0.0f, 1);
                    if (idx < 0) { refused++; CHECK(bp.nparts == n0); continue; }
                    accepted++;
                    CHECK_MSG(!copies_overlap(&bp, n0), "core %d mid %d top %d deco %d: twins overlap", c, m, t, d);
                }
    CHECK(accepted + refused > 0);
}
