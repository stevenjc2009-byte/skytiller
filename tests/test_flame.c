// test_flame.c - rocket exhaust shape: fits the bell, narrow in air, wide and faint in vacuum,
// closes to nothing at the tip, smooth edges, diamonds only where real engines have them.
#include <math.h>
#include <string.h>
#include "t.h"
#include "core/mathx.h"
#include "render/flame_geom.c"

static FlameIn in(float ex, float thr, int srb) {
    FlameIn f = { 1.0f, thr, ex, srb, 12345u, 3.7f };
    return f;
}

static float widest(const FlameSlice *s, int n) {
    float m = 0.0f;
    for (int i = 0; i <= n; i++) { m = fmaxf(m, s[i].l); m = fmaxf(m, s[i].r); }
    return m;
}

TEST(flame_expand_range) {
    float prev = -1.0f;
    CHECK(flame_expand(1.0f) == 0.0f && flame_expand(4.0f) == 0.0f);
    CHECK(flame_expand(0.0f) == 1.0f && flame_expand(1e-5f) == 1.0f);
    for (float p = 1.0f; p > 1e-5f; p *= 0.9f) {
        float e = flame_expand(p);
        CHECK(e >= 0.0f && e <= 1.0f);
        CHECK_MSG(e - prev < 0.05f || prev < 0.0f, "jump at pressure %g: %g", (double)p, (double)(e - prev));
        CHECK(e >= prev);
        prev = e;
    }
}

TEST(flame_shape) {
    FlameSlice s[FL_SLICES + 1];
    for (int srb = 0; srb < 2; srb++)
        for (int k = 0; k <= 10; k++)
            for (int q = 0; q < 40; q++) {
                FlameIn f = in(k * 0.1f, 0.05f + 0.95f * (float)(q % 5) / 4.0f, srb);
                f.time = q * 0.37f;
                f.seed = (uint32_t)q * 7919u;
                for (int core = 0; core < 2; core++) {
                    if (core) flame_core(&f, s, FL_SLICES); else flame_outer(&f, s, FL_SLICES);
                    // At the bell it is exactly as wide as the bell, or a little narrower.
                    CHECK(s[0].y == 0.0f && s[0].l <= 0.501f && s[0].l > 0.35f && s[0].r == s[0].l);
                    CHECK(fabsf(s[FL_SLICES].l) < 1e-3f && fabsf(s[FL_SLICES].a) < 1e-3f);
                    for (int i = 0; i <= FL_SLICES; i++) {
                        CHECK_MSG(s[i].l >= 0.0f && s[i].r >= 0.0f && s[i].a >= 0.0f && s[i].a <= 1.001f,
                                  "slice %d: %g %g %g", i, (double)s[i].l, (double)s[i].r, (double)s[i].a);
                        if (i > 0) CHECK(s[i].y > s[i - 1].y && s[i].a <= s[i - 1].a + 1e-4f);
                    }
                }
            }
}

TEST(flame_air_vs_vacuum) {
    FlameSlice sea[FL_SLICES + 1], vac[FL_SLICES + 1];
    FlameIn a = in(0.0f, 1.0f, 0), b = in(1.0f, 1.0f, 0), lo = in(0.0f, 0.2f, 0);
    flame_outer(&a, sea, FL_SLICES);
    flame_outer(&b, vac, FL_SLICES);
    CHECK_MSG(widest(sea, FL_SLICES) < 1.1f, "sea level %g", (double)widest(sea, FL_SLICES));
    CHECK_MSG(widest(vac, FL_SLICES) > 1.6f, "vacuum %g", (double)widest(vac, FL_SLICES));
    CHECK(vac[FL_SLICES / 2].a < 0.6f * sea[FL_SLICES / 2].a);     // thinner glow
    CHECK(flame_length(&b) > flame_length(&a));
    CHECK(flame_length(&lo) < 0.6f * flame_length(&a));            // throttle shortens it
}

// Ragged in air and different on both sides; smooth in vacuum. Never a jump from frame to frame.
TEST(flame_edges) {
    FlameSlice s[FL_SLICES + 1], p[FL_SLICES + 1];
    float dSea = 0.0f, dVac = 0.0f, jump = 0.0f;
    for (int q = 0; q < 200; q++) {
        FlameIn f = in(0.0f, 1.0f, 0);
        f.time = q / 60.0f;
        flame_outer(&f, s, FL_SLICES);
        for (int i = 0; i <= FL_SLICES; i++) {
            dSea = fmaxf(dSea, fabsf(s[i].l - s[i].r));
            if (q > 0) jump = fmaxf(jump, fabsf(s[i].l - p[i].l));
        }
        memcpy(p, s, sizeof(s));
        f.ex = 1.0f;
        flame_outer(&f, s, FL_SLICES);
        for (int i = 0; i <= FL_SLICES; i++) dVac = fmaxf(dVac, fabsf(s[i].l - s[i].r) / (s[i].l + s[i].r + 0.01f));
    }
    CHECK_MSG(dSea > 0.1f, "sea edges %g", (double)dSea);
    CHECK_MSG(dVac < 0.12f, "vacuum edges %g", (double)dVac);
    CHECK_MSG(jump < 0.14f, "frame jump %g", (double)jump);
}

TEST(flame_diamonds) {
    FlameDiamond d[FL_DIAMONDS];
    FlameIn f = in(0.0f, 1.0f, 0);
    int n = flame_diamonds(&f, d);
    CHECK(n >= 3);
    for (int i = 0; i < n; i++) {
        CHECK(d[i].w > 0.0f && d[i].w < 0.5f && d[i].a > 0.0f && d[i].a <= 1.0f);
        CHECK(d[i].y + d[i].h < flame_length(&f));
        if (i > 0) CHECK(d[i].y > d[i - 1].y && d[i].w < d[i - 1].w && d[i].h + d[i - 1].h < d[i].y - d[i - 1].y);
    }
    f = in(1.0f, 1.0f, 0); CHECK(flame_diamonds(&f, d) == 0);
    f = in(0.0f, 0.2f, 0); CHECK(flame_diamonds(&f, d) == 0);
    f = in(0.0f, 1.0f, 1); CHECK(flame_diamonds(&f, d) == 0);
}

// However many engines burn, their flames fit what is left to draw; few engines keep full detail.
TEST(flame_slices_share_the_budget) {
    int dia;
    CHECK(flame_slices(20.0f, 2000, &dia) == FL_SLICES && dia);
    CHECK(flame_slices(2.0f, 2000, &dia) == 6 && !dia);
    for (int bells = 1; bells <= 50; bells++) {
        int share = 2400 / bells, n = flame_slices(40.0f, share, &dia);
        CHECK_MSG(n >= 2 && bells * (24 * n + (dia ? 4 * FL_DIAMONDS : 0)) <= 2400, "%d bells, %d slices", bells, n);
    }
    CHECK(flame_slices(40.0f, -100, &dia) == 2 && !dia);
}
