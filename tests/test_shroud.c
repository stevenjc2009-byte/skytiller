// test_shroud.c - a stage decoupler under an engine grows a shroud around it (ASK-4, 2026-12-02).
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"

static int find_nth(const Craft *c, int def, int n) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].def == def && n-- == 0) return i;
    return -1;
}

// tf_ref2: pod / shield / decoupler / tank / Lumen / decoupler / tank / Heron. The lower decoupler sits
// right under the Lumen, so it covers it; the upper one sits under the heat shield, so it covers nothing.
TEST(shroud_covers_engine_above_decoupler) {
    Craft bp, c;
    int d1, d2, lumen, heron;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    d1 = find_nth(&c, P_DECOUPLER_2, 0);
    d2 = find_nth(&c, P_DECOUPLER_2, 1);
    lumen = tf_find(&c, P_ENG_LUMEN);
    heron = tf_find(&c, P_ENG_HERON);
    CHECK(d1 >= 0 && d2 >= 0 && lumen >= 0 && heron >= 0);
    if (c.parts[d1].y < c.parts[d2].y) { int t = d1; d1 = d2; d2 = t; }   // d1 = upper
    CHECK(part_shroud_engine(&c, d2) == lumen);
    CHECK_NEAR(part_shroud_h(&c, d2), g_parts[P_ENG_LUMEN].h, 1e-5);
    CHECK(part_shroud_engine(&c, d1) == -1);
    CHECK_NEAR(part_shroud_h(&c, d1), 0.0, 1e-6);
    CHECK(c.parts[lumen].state & PS_SHIELDED);
    CHECK(!(c.parts[heron].state & PS_SHIELDED));
}

// An engine wider than the decoupler under it is not covered.
TEST(shroud_skips_engine_wider_than_decoupler) {
    Craft bp, c;
    int pod, t1, e, d, g;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    t1 = blueprint_attach(&bp, P_TANK_3x2, pod, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(&bp, P_ENG_GOLIATH, t1, ATT_BOTTOM, 0.0f, 0);
    d = blueprint_attach(&bp, P_DECOUPLER_2, e, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_2x2, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    d = tf_find(&c, P_DECOUPLER_2);
    g = tf_find(&c, P_ENG_GOLIATH);
    CHECK(d >= 0 && g >= 0);
    CHECK(part_shroud_engine(&c, d) == -1);
    CHECK_NEAR(part_shroud_h(&c, d), 0.0, 1e-6);
    CHECK(!(c.parts[g].state & PS_SHIELDED));
}

// Firing the decoupler leaves the shroud on the lower stage (aux keeps its height) and the engine that
// flies on is no longer covered.
TEST(shroud_stays_with_lower_stage) {
    static World w;
    Craft bp;
    int ci, n, k, found = 0;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    (void)ci;
    for (n = 0; n < 6 && !found; n++) {
        world_stage(&w);
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
            const Craft *c = &w.crafts[k];
            int d = find_nth(c, P_DECOUPLER_2, 0);
            if (!c->alive || d < 0 || tf_find(c, P_TANK_2x8) < 0 || !(c->parts[d].state & PS_ACTIVE))
                continue;
            if (tf_find(c, P_ENG_LUMEN) >= 0) continue;   // not split yet
            found = 1;
            CHECK_NEAR(c->parts[d].aux, g_parts[P_ENG_LUMEN].h, 1e-5);
            CHECK_NEAR(part_shroud_h(c, d), g_parts[P_ENG_LUMEN].h, 1e-5);
        }
    }
    printf("  lower stage split after %d stagings\n", n);
    CHECK(found);
    for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
        const Craft *c = &w.crafts[k];
        int l = c->alive ? tf_find(c, P_ENG_LUMEN) : -1;
        if (l < 0) continue;
        CHECK(!(c->parts[l].state & PS_SHIELDED));
    }
}
