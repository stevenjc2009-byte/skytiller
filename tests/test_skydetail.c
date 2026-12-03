// test_skydetail.c - clouds and Milky Way stars: fixed, on worlds with air only, in their deck.
#include <math.h>
#include "t.h"
#include "core/mathx.h"
#include "core/vec.h"
#include "render/skydetail_geom.c"

TEST(clouds_only_with_air) {
    for (int b = 0; b < BODY_COUNT; b++) {
        CHECK_MSG((sk_cover(b) > 0.0f) == (g_bodies[b].atmoHeight > 0.0), "%s", g_bodies[b].name);
        if (sk_cover(b) <= 0.0f) { CHECK(sk_fade(b, 0.0) == 0.0f); continue; }
        CHECK(sk_fade(b, 0.0) == 1.0f);
        CHECK(sk_fade(b, g_bodies[b].atmoHeight) < 0.05f);   // gone before space
        float prev = 1.0f;
        for (double h = 0.0; h < g_bodies[b].atmoHeight; h += 50.0) {
            float f = sk_fade(b, h);
            CHECK(f <= prev && prev - f < 0.03f);
            prev = f;
        }
    }
}

TEST(clouds_fixed_and_in_deck) {
    for (int b = 0; b < BODY_COUNT; b++) {
        long long N = sk_slots(b);
        int got[2] = { 0, 0 }, all = 0;
        for (long long k = 0; k < 3000 && k < N; k++, all++)
            for (int l = 0; l < 2; l++) {
                SkCloud a, c;
                int x = sk_cloud(b, k, l, &a), y = sk_cloud(b, k - N, l, &c);
                CHECK(x == y);
                if (!x) continue;
                got[l]++;
                CHECK(a.alt == c.alt && a.off == c.off && a.n == c.n && a.p[0].x == c.p[0].x);
                CHECK(a.off >= 0.0f && a.off <= SK_SLOT && a.n >= 4 && a.n <= SK_PUFFS);
                CHECK(a.alt >= 800.0f && (double)a.alt < g_bodies[b].atmoHeight);
                CHECK(sk_fade(b, (double)a.alt) > 0.5f);      // you can fly past every cloud
                for (int i = 0; i < a.n; i++) {
                    CHECK(a.p[i].d > 5.0f && a.p[i].d < 140.0f && fabsf(a.p[i].x) < 140.0f);
                    CHECK(a.p[i].y >= 0.0f && a.p[i].y < 60.0f);             // flat underneath
                    CHECK(a.p[i].a > 0.05f && a.p[i].a < 0.7f);              // see-through
                    CHECK(a.p[i].shade >= 0.0f && a.p[i].shade <= 1.0f);
                }
            }
        if (sk_cover(b) <= 0.0f) { CHECK(got[0] == 0 && got[1] == 0); continue; }
        CHECK_MSG(fabsf((float)got[0] / (float)all - sk_cover(b)) < 0.08f, "%s: %d of %d", g_bodies[b].name, got[0], all);
        CHECK(got[0] != got[1] || sk_cover(b) > 0.9f);       // layers are not copies
    }
}

TEST(milky_band) {
    float in = 0.0f, wide = 0.0f;
    for (int i = 0; i < SK_MILKY; i++) {
        float x, y, b, across;
        sk_milky(i, &x, &y, &b);
        CHECK(x * x + y * y <= 1.0f && b > 0.1f && b < 0.6f);
        across = fabsf(-x * 0.530f + y * 0.848f);
        in += across;
        wide = fmaxf(wide, across);
    }
    CHECK_MSG(in / SK_MILKY < 0.11f && wide < 0.30f, "band %g, widest %g", (double)(in / SK_MILKY), (double)wide);
}
