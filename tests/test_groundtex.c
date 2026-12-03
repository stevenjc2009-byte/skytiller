// test_groundtex.c - the ground's pixel texture: pixel size on screen, no pop while zooming,
// tiles close up round the body, never above the ground; a body is textured at every zoom.
#include <math.h>
#include "t.h"
#include "core/mathx.h"
#include "sim/bodies.h"
#include "render/groundtex_geom.c"
#include "render/planettex.h"

TEST(groundtex_texel_size) {
    double prevT = 0.0, prevMix = 0.0;
    for (double s = 0.0005; s < 60.0; s *= 1.01) {
        double t, e;
        float f;
        gt_level((float)s, &t, &f);
        CHECK_MSG(t * s >= 1.999 && t * s <= 4.001, "scale %.4f: texel %.2f px", s, t * s);
        CHECK(frexp(t, (int[1]){ 0 }) == 0.5);   // a power of two: levels nest
        CHECK(f >= 0.0f && f <= 1.0f);
        // Opacity-weighted size moves smoothly (no pop): log2 of the mixed texel size.
        e = log2(t) + (1.0 - (double)f);
        if (prevT > 0.0) CHECK_MSG(fabs(e - prevMix) < 0.2, "scale %.4f: size jump %.2f", s, e - prevMix);
        prevT = t;
        prevMix = e;
    }
}

TEST(groundtex_columns_close_up) {
    for (int b = 0; b < BODY_COUNT; b++)
        for (int e = -5; e < 12; e++) {
            double t = ldexp(1.0, e), c = gt_columns(g_bodies[b].radius, t), w;
            CHECK((int)c % (GT_N / GT_COL) == 0 && c > 0);
            w = SKY_TAU * g_bodies[b].radius / c / t;   // texels across a column
            if (g_bodies[b].radius / t > 100.0 && g_bodies[b].radius / t < 1e8)
                CHECK_MSG(w > GT_COL * 0.8 && w < GT_COL * 1.25, "%s e %d: %.2f texels", g_bodies[b].name, e, w);
        }
}

TEST(groundtex_below_ground) {
    static const float g[5] = { 10.0f, 4.0f, 8.0f, 20.0f, 6.0f };
    CHECK_NEAR(gt_low(g, 5, 0.0, 2.0), 4.0, 1e-9);      // the dip between the ends counts
    CHECK_NEAR(gt_low(g, 5, 2.25, 2.75), 11.0, 1e-9);
    CHECK_NEAR(gt_low(g, 5, 0.5, 0.5), 7.0, 1e-9);
    CHECK_NEAR(gt_low(g, 5, -3.0, 0.5), 7.0, 1e-9);     // off the ends: the end sample
    CHECK_NEAR(gt_low(g, 5, 3.5, 9.0), 6.0, 1e-9);
}

// Every body at every size of 6 px up carries a texture: the disc's, the ground's, or both.
TEST(groundtex_body_never_plain) {
    for (float r = 6.0f; r < 5000.0f; r *= 1.03f) {
        float a = pt_tex_alpha(r), b = gt_alpha(r);
        CHECK_MSG(a + b > 0.95f, "disc %.0f px: disc texture %.2f + ground %.2f", (double)r, (double)a, (double)b);
    }
    for (int b = 0; b < BODY_COUNT; b++) CHECK(gt_kind(b) >= 0 && gt_kind(b) <= 4);
}
