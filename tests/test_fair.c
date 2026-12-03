// test_fair.c - SFS-style fairings, resizable tanks and the tank fill slider (2026-12-02):
// size scaling and clamps, fill, re-stacking, the shell split into two debris halves that move
// apart and tip outward, shielding on / off, the builder's shell slot, and old designs
// (SKYTILLER_CRAFT 1) loading as base + fitted shells. Old world buffers: test_fair_save.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/fairing.h"

// Probe / fairing base / 1x1 tank payload (+ both shell halves when `shells`).
static int fair_craft(Craft *bp, int shells, int *base, int *pay) {
    int probe = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    *base = blueprint_attach(bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    *pay = blueprint_attach(bp, P_TANK_1x1, *base, ATT_TOP, 0.0f, 0);
    if (!shells) return 0;
    return blueprint_attach(bp, P_FAIRING_SHELL, *base, ATT_SIDE_L, 0.0f, 1);
}

static int count_def(const Craft *c, int def) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += c->parts[i].def == def;
    return n;
}

TEST(fair_tank_size_scales_fuel_and_mass) {
    Part p;
    float cap0, dry0;
    memset(&p, 0, sizeof p);
    p.def = P_TANK_2x4;
    cap0 = part_cap(&p);
    dry0 = part_dry(&p);
    CHECK(cap0 > 0.0f && dry0 > 0.0f);
    CHECK_NEAR(cap0, part_capacity(P_TANK_2x4), 1e-3);
    part_set_size(&p, 2.0f, 8.0f);                     // twice as long
    CHECK_NEAR(part_h(&p), 8.0, 1e-6);
    CHECK_NEAR(part_cap(&p), 2.0f * cap0, 1e-2);
    CHECK_NEAR(part_dry(&p), 2.0f * dry0, 1e-3);
    CHECK(p.sizeW == 0.0f);                            // catalogue width saves as 0
    part_set_size(&p, 3.0f, 4.0f);                     // 1.5x wide: 2.25x the volume
    CHECK(p.sizeH == 0.0f);
    CHECK_NEAR(part_cap(&p), 2.25f * cap0, 1e-2);
    CHECK_NEAR(part_dry(&p), 2.25f * dry0, 1e-3);
    part_set_size(&p, 9.0f, 0.01f);                    // clamped
    CHECK_NEAR(part_w(&p), 3.0, 1e-6);
    CHECK_NEAR(part_h(&p), TANK_LEN_MIN, 1e-6);
    part_set_size(&p, 0.2f, 99.0f);
    CHECK_NEAR(part_w(&p), 0.6, 1e-6);
    CHECK_NEAR(part_h(&p), TANK_LEN_MAX, 1e-6);
    part_set_size(&p, 2.0f, 4.0f);                     // back to the catalogue size
    CHECK(p.sizeW == 0.0f && p.sizeH == 0.0f);
    CHECK(part_resizable(P_TANK_2x4) && part_resizable(P_FAIRING_SHELL));
    CHECK(!part_resizable(P_PROBE) && !part_resizable(P_ENG_HERON));
}

TEST(fair_resized_tank_restacks_neighbours) {
    Craft bp;
    int probe, t, e;
    float ey0, ey1;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    t = blueprint_attach(&bp, P_TANK_2x4, probe, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(&bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(t >= 0 && e >= 0);
    if (e < 0) return;
    ey0 = bp.parts[e].y;
    part_set_size(&bp.parts[t], 2.0f, 8.0f);
    blueprint_layout(&bp);
    ey1 = bp.parts[e].y;
    CHECK_MSG(fabsf(ey1 - (ey0 - 4.0f)) < 1e-3f, "engine y %.3f -> %.3f (want 4 m lower)",
              (double)ey0, (double)ey1);
    CHECK_NEAR(bp.parts[t].y, bp.parts[probe].y - g_parts[P_PROBE].h * 0.5f - 4.0f, 1e-3);
}

TEST(fair_fill_sets_launch_fuel_and_dv) {
    Craft bp, live;
    float dvF[4], dvH[4], tw[4];
    int probe, t, n1, n2;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    t = blueprint_attach(&bp, P_TANK_2x4, probe, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    n1 = craft_stage_stats(&bp, 9.81f, dvF, tw, 4);
    CHECK(part_fillable(P_TANK_2x4) && !part_fillable(P_PROBE) && !part_fillable(P_FAIRING_SHELL));
    part_set_fill(&bp.parts[t], 0.5f);
    bp.parts[t].fuel = part_fill0(&bp.parts[t]);
    CHECK_NEAR(part_fill_frac(&bp.parts[t]), 0.5, 1e-6);
    CHECK_NEAR(bp.parts[t].fuel, 0.5f * part_capacity(P_TANK_2x4), 1e-2);
    n2 = craft_stage_stats(&bp, 9.81f, dvH, tw, 4);
    CHECK(n1 >= 1 && n1 == n2);
    CHECK_MSG(dvH[0] > 0.0f && dvH[0] < dvF[0] * 0.8f, "dv full %.0f half %.0f", (double)dvF[0],
              (double)dvH[0]);
    blueprint_spawn(&bp, &live, 0.0, 1, 0);
    t = tf_find(&live, P_TANK_2x4);
    CHECK(t >= 0 && fabsf(live.parts[t].fuel - 0.5f * part_capacity(P_TANK_2x4)) < 0.01f);
    part_set_fill(&bp.parts[1], 1.7f);   // clamped
    CHECK(bp.parts[1].emptyFrac == 0.0f);
    part_set_fill(&bp.parts[1], -1.0f);
    CHECK_NEAR(part_fill_frac(&bp.parts[1]), 0.0, 1e-6);
}

TEST(fair_shielding_needs_both_halves_covering) {
    Craft bp;
    int base, pay, l, r;
    blueprint_clear(&bp);
    l = fair_craft(&bp, 1, &base, &pay);
    CHECK(l >= 0 && count_def(&bp, P_FAIRING_SHELL) == 2);
    if (l < 0) return;
    r = fairing_twin(&bp, l);
    CHECK(r >= 0 && r != l && bp.parts[l].flip != bp.parts[r].flip);
    CHECK(part_h(&bp.parts[l]) >= part_h(&bp.parts[pay]));   // fitted over the payload
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
    CHECK(!(bp.parts[base].state & PS_SHIELDED));
    fairing_size_shell(&bp, l, part_w(&bp.parts[base]), 0.5f);   // shorter than the payload
    CHECK_NEAR(part_h(&bp.parts[r]), SHELL_H_MIN, 1e-6);         // twin follows, clamped
    part_set_size(&bp.parts[pay], 1.2f, 3.0f);                   // payload sticks out of the top
    blueprint_layout(&bp);
    craft_update_shielding(&bp);
    CHECK(!(bp.parts[pay].state & PS_SHIELDED));
    fairing_size_shell(&bp, l, part_w(&bp.parts[base]), 5.0f);
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
    blueprint_remove(&bp, l, 0);                                  // one half only
    CHECK(count_def(&bp, P_FAIRING_SHELL) == 1);
    pay = tf_find(&bp, P_TANK_1x1);
    craft_update_shielding(&bp);
    CHECK(pay >= 0 && !(bp.parts[pay].state & PS_SHIELDED));
}

TEST(fair_builder_finds_shell_slot_on_base) {
    Craft bp;
    int base, pay, parent = -1, attach = -1, flip = -1;
    float off = 0.0f, x, y;
    blueprint_clear(&bp);
    fair_craft(&bp, 0, &base, &pay);
    const Part *B = &bp.parts[base];
    CHECK(blueprint_find_attach(&bp, P_FAIRING_SHELL, B->x - 1.0f, B->y + 1.0f, 2.0f, &parent,
                                &attach, &off));
    CHECK(parent == base && (attach == ATT_SIDE_L || attach == ATT_SIDE_R));
    CHECK(fairing_shell_slot(&bp, base, ATT_SIDE_R, &x, &y, &flip) && flip == 0 && x > B->x);
    CHECK(!fairing_shell_slot(&bp, pay, ATT_SIDE_R, &x, &y, &flip));   // only on a base
    CHECK(blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_R, 0.0f, 1) >= 0);
    CHECK(count_def(&bp, P_FAIRING_SHELL) == 2);
    CHECK(!fairing_shell_slot(&bp, base, ATT_SIDE_L, &x, &y, &flip));   // both sides taken
    CHECK(!g_parts[P_FAIRING_2].stageable && g_parts[P_FAIRING_SHELL].stageable);
}

TEST(fair_shell_halves_split_apart_tipping_outward) {
    static World w;
    Craft bp;
    int base, pay, ci, i, k, halves = 0, hi[2] = { -1, -1 };
    double gap0, gap1;
    blueprint_clear(&bp);
    fair_craft(&bp, 1, &base, &pay);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 90000.0, 0, 0.0, 7800.0);
    for (k = 0; k < 4 && tf_find(&w.crafts[ci], P_FAIRING_SHELL) >= 0; k++) world_stage(&w);
    world_step(&w, TF_DT);
    w.nevents = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w.crafts[i];
        if (!c->alive || c->kind != CRAFT_DEBRIS || c->nparts != 1) continue;
        if (c->parts[0].def != P_FAIRING_SHELL || !(c->parts[0].state & PS_HALF)) continue;
        if (halves < 2) hi[halves] = i;
        halves++;
    }
    CHECK(halves == 2);
    if (halves != 2) return;
    for (k = 0; k < 2; k++) {   // left half (flip) tips anticlockwise, the right one clockwise
        const Craft *c = &w.crafts[hi[k]];
        double want = c->parts[0].flip ? 1.0 : -1.0;
        CHECK_MSG(c->angv * want > 0.1, "half flip %d angv %.3f", c->parts[0].flip, c->angv);
        CHECK(part_h(&c->parts[0]) > 1.0f);   // keeps its size as debris
    }
    gap0 = v2d_len(v2d_sub(w.crafts[hi[0]].pos, w.crafts[hi[1]].pos));
    tf_run(&w, 2.0);
    gap1 = v2d_len(v2d_sub(w.crafts[hi[0]].pos, w.crafts[hi[1]].pos));
    CHECK_MSG(gap1 > gap0 + 4.0, "halves gap %.2f -> %.2f m", gap0, gap1);
    pay = tf_find(&w.crafts[ci], P_TANK_1x1);
    CHECK(pay >= 0 && !(w.crafts[ci].parts[pay].state & PS_SHIELDED));
}

// A design written before 2026-12-02 (version 1: no size columns, the fairing part carried
// its own shell) loads as base + two halves fitted over the payload, base unstaged.
TEST(fair_old_design_v1_loads_with_fitted_shell) {
    const char *path = "build/fair_test_v1.craft";
    Craft bp;
    int base, pay, l, r, i;
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (!f) return;
    fprintf(f, "SKYTILLER_CRAFT 1\nname OLD_FAIR\nparts 4\n"
               "probe -1 0 0 0.0000 -1\n"
               "tank_2x2 0 2 0 0.0000 -1\n"
               "fairing_2 0 1 0 0.0000 0\n"
               "tank_1x1 2 1 0 0.0000 -1\n");
    fclose(f);
    memset(&bp, 0x5A, sizeof bp);
    CHECK(blueprint_load(&bp, path) == 0);
    remove(path);
    CHECK(bp.nparts == 6 && count_def(&bp, P_FAIRING_SHELL) == 2);
    base = tf_find(&bp, P_FAIRING_2);
    pay = tf_find(&bp, P_TANK_1x1);
    l = tf_find(&bp, P_FAIRING_SHELL);
    CHECK(base >= 0 && pay >= 0 && l >= 0);
    if (base < 0 || pay < 0 || l < 0) return;
    r = fairing_twin(&bp, l);
    CHECK(r >= 0 && bp.parts[l].parent == base && bp.parts[r].parent == base);
    CHECK(bp.parts[base].stage == -1 && bp.parts[l].stage == 0 && bp.parts[r].stage == 0);
    CHECK_NEAR(part_w(&bp.parts[l]) * 2.0f, part_w(&bp.parts[base]), 1e-4);
    CHECK_NEAR(part_h(&bp.parts[l]), fairing_fit_height(&bp, base), 1e-4);
    craft_update_shielding(&bp);
    CHECK(bp.parts[pay].state & PS_SHIELDED);
    for (i = 0; i < bp.nparts; i++)   // v1 tanks: catalogue size, full
        if (g_parts[bp.parts[i].def].kind == PK_TANK)
            CHECK(bp.parts[i].sizeW == 0.0f && bp.parts[i].sizeH == 0.0f && bp.parts[i].emptyFrac == 0.0f);
}

TEST(fair_design_v2_roundtrip_keeps_sizes_and_fill) {
    const char *path = "build/fair_test_v2.craft";
    Craft bp, got;
    int base, pay, l, t, gl;
    char line[64] = "";
    FILE *f;
    blueprint_clear(&bp);
    l = fair_craft(&bp, 1, &base, &pay);
    t = tf_find(&bp, P_TANK_2x2);
    CHECK(l >= 0 && t >= 0);
    if (l < 0 || t < 0) return;
    part_set_size(&bp.parts[t], 3.0f, 3.5f);
    part_set_fill(&bp.parts[t], 0.3f);
    fairing_size_shell(&bp, l, 2.6f, 4.5f);
    blueprint_layout(&bp);
    blueprint_autostage(&bp);
    CHECK(blueprint_save(&bp, path) == 0);
    f = fopen(path, "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    CHECK(strncmp(line, "SKYTILLER_CRAFT 2", 17) == 0);
    CHECK(blueprint_load(&got, path) == 0);
    remove(path);
    CHECK(got.nparts == bp.nparts && count_def(&got, P_FAIRING_SHELL) == 2);   // no second upgrade
    t = tf_find(&got, P_TANK_2x2);
    gl = tf_find(&got, P_FAIRING_SHELL);
    CHECK(t >= 0 && gl >= 0);
    if (t < 0 || gl < 0) return;
    CHECK_NEAR(part_w(&got.parts[t]), 3.0, 1e-3);
    CHECK_NEAR(part_h(&got.parts[t]), 3.5, 1e-3);
    CHECK_NEAR(part_fill_frac(&got.parts[t]), 0.3, 1e-3);
    CHECK_NEAR(got.parts[t].fuel, 0.3f * part_cap(&got.parts[t]), 0.5);
    CHECK_NEAR(part_w(&got.parts[gl]), 1.3, 1e-3);
    CHECK_NEAR(part_h(&got.parts[gl]), 4.5, 1e-3);
    CHECK_NEAR(got.parts[gl].y, bp.parts[tf_find(&bp, P_FAIRING_SHELL)].y, 1e-3);
}
