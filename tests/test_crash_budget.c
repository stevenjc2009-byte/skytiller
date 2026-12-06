// test_crash_budget.c - ASK-A18: how many parts one hit on the ground may break.
// A starter ship is dropped nose-up onto the pad; the counts are the whole damage after 1 s.
#include <stdio.h>
#include "t.h"
#include "sim/blueprint.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/starters.h"
#include "sim/terrain.h"

static World s_w;

static int lost(double v, int *total) {
    Craft bp;
    float x0, y0, x1, y1;
    int ci, i, j, n, left = 0;
    starter_build(2, &bp);   // LANDER, 19 parts
    ci = tf_spawn(&s_w, &bp);
    n = *total = s_w.crafts[ci].nparts;
    craft_bounds(&s_w.crafts[ci], &x0, &y0, &x1, &y1);
    tf_place(&s_w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, (double)(s_w.crafts[ci].com.y - y0) + 0.2, 1, -v, 0.0);
    s_w.crafts[ci].sas = 0;
    tf_run(&s_w, 1.0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (s_w.crafts[i].alive)
            for (j = 0; j < s_w.crafts[i].nparts; j++) left += !(s_w.crafts[i].parts[j].state & PS_DESTROYED);
    return n - left;
}

TEST(crash_breaks_fewer_parts) {
    static const double V[] = { 10.0, 14.0, 25.0, 30.0, 40.0, 60.0 };
    static const int want[] = { 1, 1, 2, 3, 5, 10 };   // 0.2.0 broke 2, 3, 5, 6, 9, 19
    int k, n, got;
    for (k = 0; k < 6; k++) {
        got = lost(V[k], &n);
        printf("  %.0f m/s broke %d of %d\n", V[k], got, n);
        CHECK_MSG(got == want[k], "%.0f m/s broke %d, want %d", V[k], got, want[k]);
    }
    got = lost(80.0, &n);
    CHECK_MSG(got == n, "80 m/s broke %d of %d", got, n);
}

// A long ship lying flat comes down on dozens of corners at once. They must not fling it back up
// (0.2.0: 4.9 m/s from a 1 m/s drop with nothing broken, 13.5 m/s from 5 m/s).
TEST(crash_long_flat_ship_does_not_bounce) {
    static const double V[] = { 1.0, 3.0, 4.0, 9.0, 12.0, 15.0 };
    int k, i, j, p, t, ci;
    for (k = 0; k < 6; k++) {
        Craft bp;
        double up = 0.0;
        blueprint_clear(&bp);
        t = p = blueprint_place_root(&bp, P_POD1);
        for (i = 0; i < 20; i++) t = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&bp, P_ENG_KESTREL, t, ATT_BOTTOM, 0.0f, 0);
        ci = tf_spawn(&s_w, &bp);
        tf_place(&s_w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 1.0, 1, -V[k], 0.0);
        s_w.crafts[ci].rot += 0.5 * SKY_PI;
        s_w.crafts[ci].sas = 0;
        for (j = 0; j < 60; j++) {
            double u = v2d_dot(tf_rel_vel(&s_w, 0), v2d_norm(tf_rel_pos(&s_w, 0)));
            if (u > up) up = u;
            tf_run(&s_w, TF_DT);
        }
        printf("  flat drop at %.0f m/s: back up at %.1f m/s\n", V[k], up);
        CHECK_MSG(up < 1.5, "%.0f m/s came back up at %.1f m/s", V[k], up);
    }
}
