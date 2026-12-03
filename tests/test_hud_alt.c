// test_hud_alt.c - the HUD ALTITUDE number (BUG-ALT): ground height low down, sea height from
// 10 km, smooth between, never going the wrong way, and the same number when warp starts.
#include <math.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "game/flight_fmt.h"

TEST(hudalt_ground_low_sea_high) {
    CHECK_NEAR(ffmt_hud_alt(850.0, 1400.0), 850.0, 1e-9);
    CHECK_NEAR(ffmt_hud_alt(HUD_ALT_LOW, 5200.0), HUD_ALT_LOW, 1e-9);
    CHECK_NEAR(ffmt_hud_alt(10000.0, 10900.0), 10900.0, 1e-9);
    CHECK_NEAR(ffmt_hud_alt(250000.0, 250300.0), 250300.0, 1e-9);
    CHECK_NEAR(ffmt_hud_alt(7000.0, 8000.0), 7500.0, 1e-6);   // half way: half of each
    CHECK(ffmt_hud_alt(-3.0, 40.0) == 0.0);
}

// Straight up from 0 to 60 km, 1 m at a time, at many places on every body: it always
// rises, and never by more than 2 m for 1 m.
TEST(hudalt_whole_range_never_jumps) {
    int b, k;
    bodies_init();
    for (b = 0; b < BODY_COUNT; b++) {
        double worst = 0.0, back = 1e9, hmin = 1e9, hmax = -1e9;
        if (!g_bodies[b].hasSurface) continue;
        for (k = 0; k < 60; k++) {
            double ang = 0.10472 * (double)k + 0.013, R = g_bodies[b].radius, h, prev = 0.0;
            Vec2d u = v2d(cos(ang), sin(ang));
            h = terrain_surface(b, ang);
            if (h < hmin) hmin = h;
            if (h > hmax) hmax = h;
            for (int m = 0; m < 60000; m += k < 4 ? 1 : 25) {
                double a = ffmt_hud_alt_at(b, v2d_scale(u, R + h + (double)m)), step = k < 4 ? 1.0 : 25.0;
                if (m) {
                    double d = (a - prev) / step;
                    if (d > worst) worst = d;
                    if (d < back) back = d;
                }
                prev = a;
            }
        }
        CHECK_MSG(back > 0.0 && worst < 2.0, "%s: %.3f .. %.3f m shown per m climbed (ground %.0f..%.0f m)",
                  g_bodies[b].name, back, worst, hmin, hmax);
    }
}

// Warp starts (rails) at heights in the whole range: the number one frame later is the
// number the same craft would show without warp.
TEST(hudalt_same_when_warp_starts) {
    static World w;
    static const int bodies[3] = { BODY_MOON, BODY_MARS, BODY_EARTH };
    Craft bp;
    int b, k, n = 0;
    double worst = 0.0;
    tf_ref2(&bp);
    for (b = 0; b < 3; b++) {
        for (k = 0; k < 24; k++) {
            int ci = tf_spawn(&w, &bp);
            Craft *c = &w.crafts[ci];
            double h = world_safe_radius(bodies[b]) - g_bodies[bodies[b]].radius + 50.0 + 900.0 * (double)k;
            double a0, a1, v = sqrt(g_bodies[bodies[b]].gm / (g_bodies[bodies[b]].radius + h));
            tf_place(&w, ci, bodies[b], 0.3 * (double)k, h, 0, 0.0, v);
            tf_run(&w, 2.0 * TF_DT);
            a0 = ffmt_hud_alt_at(c->soi, tf_rel_pos(&w, ci));
            w.warpIndex = 4;   // 10x
            world_step(&w, TF_DT * 0.1);   // one 1/60 s of world time
            if (!c->onRails) continue;
            n++;
            a1 = ffmt_hud_alt_at(c->soi, tf_rel_pos(&w, ci));
            // the craft moves up to v * dt sideways: only the hills below may change the number
            if (fabs(a1 - a0) > worst) worst = fabs(a1 - a0);
        }
    }
    CHECK_MSG(n > 40, "only %d warp starts", n);
    CHECK_MSG(worst < 12.0, "jump of %.1f m at a warp start", worst);
}
