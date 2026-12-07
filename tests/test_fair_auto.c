// test_fair_auto.c - lane-b2 (2026-12-07): the flat fairing disc fits its own ogive shell.
// fairing_autofit derives the two halves from the stack above the disc every time; no new save,
// QR or net field. Covers: bare disc gets both halves, fit = stack height + nose, width = widest
// part (clamped), idempotent, existing manual halves are refitted (never doubled), nothing above =
// nothing added, shielding, drag, jettison, an old manual design still flies.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/fairing.h"
#include "sim/aero.h"
#include "sim/simint.h"

static int fa_count(const Craft *c, int def) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += c->parts[i].def == def;
    return n;
}

// Probe / tank / disc / 1x1 tank payload. No halves.
static int fa_craft(Craft *bp, int *base, int *pay) {
    int probe = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    *base = blueprint_attach(bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    *pay = blueprint_attach(bp, P_TANK_1x1, *base, ATT_TOP, 0.0f, 0);
    return probe;
}

TEST(fairauto_bare_disc_gets_both_halves_fitted_to_the_stack) {
    Craft bp;
    int base, pay, l, r;
    float fw = 0.0f, h;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);
    CHECK(fairing_autofit(&bp) > 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 2);
    l = tf_find(&bp, P_FAIRING_SHELL);
    CHECK(l >= 0);
    if (l < 0) return;
    r = fairing_twin(&bp, l);
    CHECK(r >= 0 && bp.parts[l].parent == base && bp.parts[r].parent == base);
    h = fairing_fit(&bp, base, &fw);
    CHECK(h > g_parts[P_TANK_1x1].h);                      // payload height + the nose above it
    CHECK_NEAR(fw, part_w(&bp.parts[pay]) > part_w(&bp.parts[base]) ? part_w(&bp.parts[pay]) : part_w(&bp.parts[base]), 1e-4);
    CHECK_NEAR(part_h(&bp.parts[l]), h, 1e-3);
    CHECK_NEAR(part_h(&bp.parts[r]), h, 1e-3);
    CHECK_NEAR(part_w(&bp.parts[l]) * 2.0f, part_w(&bp.parts[base]), 1e-3);   // payload not wider than the disc
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
}

TEST(fairauto_is_idempotent_and_never_doubles) {
    Craft bp;
    int base, pay, n;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    CHECK(fairing_autofit(&bp) > 0);
    n = bp.nparts;
    CHECK(fairing_autofit(&bp) == 0);                      // second pass: nothing changes
    CHECK(fairing_autofit(&bp) == 0);
    CHECK(bp.nparts == n && fa_count(&bp, P_FAIRING_SHELL) == 2);
}

TEST(fairauto_existing_manual_halves_are_refitted_not_doubled) {
    Craft bp;
    int base, pay, l, n;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    l = blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_L, 0.0f, 1);   // old manual halves, default size
    CHECK(l >= 0);
    n = bp.nparts;
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 2);
    fairing_autofit(&bp);
    CHECK(bp.nparts == n && fa_count(&bp, P_FAIRING_SHELL) == 2);   // no double shell
    CHECK_NEAR(part_h(&bp.parts[tf_find(&bp, P_FAIRING_SHELL)]), fairing_fit(&bp, base, NULL), 1e-3);
    CHECK(fairing_autofit(&bp) == 0);
}

TEST(fairauto_one_missing_half_is_completed) {
    Craft bp;
    int base, pay, l, r, i, n;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    l = tf_find(&bp, P_FAIRING_SHELL);
    r = fairing_twin(&bp, l);
    CHECK(l >= 0 && r >= 0);
    bp.parts[r].state |= PS_DESTROYED;                          // half lost (not alive): treated as missing
    n = 0;
    for (i = 0; i < bp.nparts; i++) n += bp.parts[i].def == P_FAIRING_SHELL && part_alive(&bp.parts[i]);
    CHECK(n == 1);
    fairing_autofit(&bp);
    n = 0;
    for (i = 0; i < bp.nparts; i++) n += bp.parts[i].def == P_FAIRING_SHELL && part_alive(&bp.parts[i]);
    CHECK(n == 2);
}

TEST(fairauto_disc_with_nothing_above_gets_no_shell) {
    Craft bp;
    int probe, f;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    CHECK(f >= 0);
    CHECK(fairing_autofit(&bp) == 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);
    CHECK_NEAR(fairing_fit(&bp, f, NULL), 0.0, 1e-6);
}

// A disc ON TOP of the payload (payload below it): upward-only, so the disc stays a bare ring.
TEST(fairauto_disc_on_top_of_payload_is_a_plain_ring) {
    Craft bp;
    int probe, pay, f;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    pay = blueprint_attach(&bp, P_TANK_1x1, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    CHECK(pay >= 0 && f >= 0);
    CHECK(fairing_autofit(&bp) == 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);
}

TEST(fairauto_part_wider_than_the_clamp_is_not_wrapped) {
    Craft bp;
    int probe, f, wide;
    float fw = 0.0f, bw;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_1x1, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_1, probe, ATT_TOP, 0.0f, 0);   // the small disc
    wide = blueprint_attach(&bp, P_TANK_2x2, f, ATT_TOP, 0.0f, 0);     // a 2 m tank above a 1 m disc
    CHECK(f >= 0 && wide >= 0);
    bw = part_w(&bp.parts[f]);
    fairing_fit(&bp, f, &fw);
    CHECK(fw <= bw * FAIRING_WIDE + 0.01f);                // never wider than 1.6 x the disc
    fairing_autofit(&bp);
    CHECK(part_w(&bp.parts[wide]) > bw * FAIRING_WIDE + 0.01f);   // 2.0 m over a 1.2 m disc: too wide to wrap
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);            // the fit stops before it, nothing above: no shell
}

TEST(fairauto_second_disc_ends_the_first_ones_shell) {
    Craft bp;
    int base, pay, f2, top;
    float h1, h2;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    f2 = blueprint_attach(&bp, P_FAIRING_2, pay, ATT_TOP, 0.0f, 0);
    top = blueprint_attach(&bp, P_TANK_1x1, f2, ATT_TOP, 0.0f, 0);
    CHECK(f2 >= 0 && top >= 0);
    h1 = fairing_fit(&bp, base, NULL);
    h2 = fairing_fit(&bp, f2, NULL);
    CHECK(h1 > 0.0f && h2 > 0.0f);
    CHECK(h1 < 6.0f);                                      // stops at the next disc, does not swallow it
    fairing_autofit(&bp);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 4);            // two shells, two halves each
    CHECK(fairing_autofit(&bp) == 0);
}

// Drag: the derived shell hides the payload from the airstream (exposed -> 0) and the shelled
// craft is not draggier than the bare stack behind the same wide disc.
TEST(fairauto_shell_hides_payload_from_the_air) {
    static World wa, wb;
    Craft a, b;
    AeroOut oa, ob;
    int base, pay, ca, cb;
    blueprint_clear(&a);
    blueprint_clear(&b);
    fa_craft(&a, &base, &pay);
    fa_craft(&b, &base, &pay);
    fairing_autofit(&b);
    blueprint_autostage(&a);
    blueprint_autostage(&b);
    ca = tf_spawn(&wa, &a);
    cb = tf_spawn(&wb, &b);
    wa.crafts[ca].rot = 0.0;
    wb.crafts[cb].rot = 0.0;
    aero_compute(&wa.crafts[ca], v2d(0.0, 300.0), 0.5, &oa);
    aero_compute(&wb.crafts[cb], v2d(0.0, 300.0), 0.5, &ob);
    pay = tf_find(&wb.crafts[cb], P_TANK_1x1);
    CHECK(pay >= 0 && wb.crafts[cb].parts[pay].exposed < 0.01f);
    {   // bare stack: payload in the air stream; shelled: far less drag
        int pa = tf_find(&wa.crafts[ca], P_TANK_1x1);
        CHECK(pa >= 0 && wa.crafts[ca].parts[pa].exposed > 0.5f);
    }
    CHECK_MSG(-ob.force.y > 0.0 && -ob.force.y < -oa.force.y, "shelled %.1f N vs bare %.1f N", -ob.force.y, -oa.force.y);
    printf("  fairauto drag: bare %.0f N, shelled %.0f N\n", -oa.force.y, -ob.force.y);
}

// Jettison: fire the stages in a world; the two derived halves leave as debris, the payload is
// unshielded and the disc remains.
TEST(fairauto_halves_jettison_and_unshield) {
    static World w;
    Craft bp;
    int base, pay, ci, k, fp;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    pay = tf_find(&w.crafts[ci], P_TANK_1x1);
    CHECK(pay >= 0 && (w.crafts[ci].parts[pay].state & PS_SHIELDED));
    CHECK(tf_count(&w, CRAFT_DEBRIS) == 0);
    for (k = 0; k < 6; k++) {
        if (tf_find(&w.crafts[ci], P_FAIRING_SHELL) < 0) break;
        world_stage(&w);
    }
    world_step(&w, TF_DT);
    fp = tf_find(&w.crafts[ci], P_FAIRING_2);
    CHECK(fp >= 0 && tf_find(&w.crafts[ci], P_FAIRING_SHELL) < 0);
    pay = tf_find(&w.crafts[ci], P_TANK_1x1);
    CHECK(pay >= 0 && !(w.crafts[ci].parts[pay].state & PS_SHIELDED));
    CHECK(tf_count(&w, CRAFT_DEBRIS) == 2);
}

// Side parts on the wrapped stack widen the shell and end up inside it (disc 1: 1.2 m, tank 1.2 m,
// a Sun Tile each side reaches 1.5 m across).
TEST(fairauto_side_parts_widen_the_shell_and_are_covered) {
    Craft bp;
    int probe, f, pay, tile, l;
    float fw = 0.0f;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_1x1, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_1, probe, ATT_TOP, 0.0f, 0);
    pay = blueprint_attach(&bp, P_TANK_1x1, f, ATT_TOP, 0.0f, 0);
    tile = blueprint_attach(&bp, P_SOLAR_TILE, pay, ATT_SIDE_R, 0.0f, 1);
    CHECK(f >= 0 && pay >= 0 && tile >= 0);
    if (f < 0 || pay < 0 || tile < 0) return;
    fairing_fit(&bp, f, &fw);
    CHECK_MSG(fw > part_w(&bp.parts[f]) + 0.2f && fw <= part_w(&bp.parts[f]) * FAIRING_WIDE + 0.01f, "fw %.2f", fw);
    fairing_autofit(&bp);
    l = tf_find(&bp, P_FAIRING_SHELL);
    CHECK(l >= 0);
    if (l < 0) return;
    CHECK_NEAR(part_w(&bp.parts[l]) * 2.0f, fw, 1e-3);
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
    CHECK(bp.parts[tile].state & PS_SHIELDED);
}

// A payload wider than the disc widens the shell up to the clamp (disc 2: 2.0 m under a 3 m tank).
TEST(fairauto_wider_payload_widens_the_shell) {
    Craft bp;
    int probe, f, pay, l;
    float fw = 0.0f;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    pay = blueprint_attach(&bp, P_TANK_3x2, f, ATT_TOP, 0.0f, 0);
    CHECK(f >= 0 && pay >= 0);
    if (f < 0 || pay < 0) return;
    fairing_fit(&bp, f, &fw);
    CHECK_NEAR(fw, 3.0, 1e-4);
    fairing_autofit(&bp);
    l = tf_find(&bp, P_FAIRING_SHELL);
    CHECK(l >= 0);
    if (l < 0) return;
    CHECK_NEAR(part_w(&bp.parts[l]), 1.5, 1e-3);
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
}

// Every disc size gets its shell.
TEST(fairauto_every_disc_size_gets_a_shell) {
    static const int discs[3] = { P_FAIRING_1, P_FAIRING_2, P_FAIRING_3 };
    int k;
    for (k = 0; k < 3; k++) {
        Craft bp;
        int probe, f, pay;
        blueprint_clear(&bp);
        probe = blueprint_place_root(&bp, P_PROBE);
        blueprint_attach(&bp, P_TANK_1x1, probe, ATT_BOTTOM, 0.0f, 0);
        f = blueprint_attach(&bp, discs[k], probe, ATT_TOP, 0.0f, 0);
        pay = blueprint_attach(&bp, P_TANK_1x1, f, ATT_TOP, 0.0f, 0);
        CHECK_MSG(f >= 0 && pay >= 0, "disc %d", k);
        if (f < 0 || pay < 0) continue;
        CHECK_MSG(fairing_autofit(&bp) > 0 && fa_count(&bp, P_FAIRING_SHELL) == 2, "disc %d", k);
        craft_update_shielding(&bp);
        CHECK_MSG(bp.parts[pay].state & PS_SHIELDED, "disc %d payload not shielded", k);
        CHECK(fairing_autofit(&bp) == 0);
    }
}

// 2026-12-07 (cat2): the old pinned behaviour was "halves stay around nothing when the payload is removed".
// Now fairing_autofit deletes the halves of a disc that has nothing above it: payload gone = halves gone.
TEST(fairauto_halves_go_when_the_payload_is_removed) {
    Craft bp;
    int base, pay, n, i;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    n = bp.nparts;
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 2);
    blueprint_remove(&bp, pay, 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 2 && bp.nparts == n - 1);   // not yet: autofit does it
    CHECK(fairing_autofit(&bp) > 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);
    CHECK(bp.nparts == n - 3);
    CHECK(fa_count(&bp, P_FAIRING_2) == 1 && fa_count(&bp, P_PROBE) == 1 && fa_count(&bp, P_TANK_2x2) == 1);   // only the halves went
    for (i = 1; i < bp.nparts; i++) CHECK_MSG(bp.parts[i].parent >= 0 && bp.parts[i].parent < i, "part %d parent %d", i, bp.parts[i].parent);
    CHECK(fairing_autofit(&bp) == 0);                       // idempotent
    CHECK(fairing_autofit(&bp) == 0 && bp.nparts == n - 3);
}

// Remove, rebuild, remove again: the halves follow the payload every time.
TEST(fairauto_halves_follow_the_payload_in_and_out) {
    Craft bp;
    int base, pay, k, p2;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    for (k = 0; k < 3; k++) {
        blueprint_remove(&bp, tf_find(&bp, P_TANK_1x1), 0);
        CHECK(fairing_autofit(&bp) > 0 && fa_count(&bp, P_FAIRING_SHELL) == 0);
        p2 = blueprint_attach(&bp, P_TANK_1x1, tf_find(&bp, P_FAIRING_2), ATT_TOP, 0.0f, 0);
        CHECK(p2 >= 0);
        CHECK(fairing_autofit(&bp) > 0 && fa_count(&bp, P_FAIRING_SHELL) == 2);
        CHECK(fairing_autofit(&bp) == 0);
    }
}

// Old hand-placed halves on a disc with nothing above it are removed too (an old manual design).
TEST(fairauto_hand_placed_halves_on_a_bare_disc_are_removed) {
    Craft bp;
    int probe, f;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    f = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    CHECK(f >= 0 && fairing_add_shells(&bp, f, 2.0f, -1) == 1);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 2);
    CHECK(fairing_autofit(&bp) > 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0 && fairing_autofit(&bp) == 0);
}

// A part added after the halves (so it sits behind them in the array) keeps its place and its parent.
TEST(fairauto_removal_keeps_later_parts_and_their_parents) {
    Craft bp;
    int base, pay, probe, lamp, n;
    blueprint_clear(&bp);
    probe = fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    lamp = blueprint_attach(&bp, P_LIGHT_S, probe, ATT_SIDE_R, 0.0f, 0);
    CHECK(lamp >= 0 && lamp > tf_find(&bp, P_FAIRING_SHELL));   // behind the halves
    n = bp.nparts;
    blueprint_remove(&bp, tf_find(&bp, P_TANK_1x1), 0);
    CHECK(fairing_autofit(&bp) > 0);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0 && bp.nparts == n - 3);
    lamp = tf_find(&bp, P_LIGHT_S);
    CHECK(lamp > 0 && bp.parts[lamp].parent == tf_find(&bp, P_PROBE) && bp.parts[lamp].attach == ATT_SIDE_R);
    CHECK(fairing_autofit(&bp) == 0);
}

// Undo: a snapshot taken before the removal (halves + payload) comes back whole and is still fitted;
// a snapshot with the halves but no payload is cleaned again.
TEST(fairauto_undo_snapshots_stay_consistent) {
    static Craft snap, bare;
    Craft bp;
    int base, pay, n;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    n = bp.nparts;
    snap = bp;                                               // what the undo stack holds
    blueprint_remove(&bp, pay, 0);
    bare = bp;                                               // halves, no payload: a snapshot that raced the fit
    fairing_autofit(&bp);
    CHECK(fa_count(&bp, P_FAIRING_SHELL) == 0);
    bp = snap;                                               // UNDO
    CHECK(bp.nparts == n && fairing_autofit(&bp) == 0 && bp.nparts == n);
    bp = bare;                                               // undo to the racy snapshot
    CHECK(fairing_autofit(&bp) > 0 && fa_count(&bp, P_FAIRING_SHELL) == 0 && fairing_autofit(&bp) == 0);
}

// A disc whose shell is already gone (PS_ACTIVE, flight) is not touched.
TEST(fairauto_jettisoned_disc_is_left_alone) {
    Craft bp;
    int base, pay, n;
    blueprint_clear(&bp);
    fa_craft(&bp, &base, &pay);
    fairing_autofit(&bp);
    blueprint_remove(&bp, pay, 0);
    n = bp.nparts;
    bp.parts[tf_find(&bp, P_FAIRING_2)].state |= PS_ACTIVE;
    CHECK(fairing_autofit(&bp) == 0 && bp.nparts == n);
}
