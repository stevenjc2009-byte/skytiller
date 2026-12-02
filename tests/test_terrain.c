// test_terrain.c - terrain wrap, pad, finiteness, slope, craters, shade, speed.
#include <math.h>
#include <stdio.h>
#include <time.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

TEST(terrain_wraps) {
    int b, k;
    for (b = 0; b < BODY_COUNT; b++) {
        CHECK_MSG(fabs(terrain_height(b, 0.0) - terrain_height(b, SKY_TAU)) < 1e-6, "%s wrap 0/2pi", g_bodies[b].name);
        CHECK_MSG(fabs(terrain_height(b, -1e-12) - terrain_height(b, 0.0)) < 1e-6, "%s wrap -0", g_bodies[b].name);
        for (k = 0; k < 50; k++) {
            double a = 0.1234 + k * 0.37;
            CHECK_MSG(fabs(terrain_height(b, a) - terrain_height(b, a + SKY_TAU)) < 1e-6, "%s wrap %g", g_bodies[b].name, a);
            CHECK_MSG(fabs(terrain_height(b, a) - terrain_height(b, a - 2.0 * SKY_TAU)) < 1e-6, "%s wrap- %g", g_bodies[b].name, a);
        }
    }
}

TEST(terrain_pad_flat) {
    double R = g_bodies[BODY_EARTH].radius;
    double h0 = terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE), d, sl;
    int flat = 1;
    for (d = -TERRAIN_PAD_HALFWIDTH + 0.01; d < TERRAIN_PAD_HALFWIDTH - 0.01; d += 0.25) {
        double h = terrain_height_slope(BODY_EARTH, TERRAIN_PAD_ANGLE + d / R, &sl);
        if (h != h0 || sl != 0.0) flat = 0;
    }
    CHECK_MSG(flat, "pad not exactly flat");
    // blend region is continuous: no step bigger than slope allows
    {
        double prev = h0, maxstep = 0.0;
        for (d = 0.0; d < 400.0; d += 0.25) {
            double h = terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + d / R);
            if (fabs(h - prev) > maxstep) maxstep = fabs(h - prev);
            prev = h;
        }
        CHECK_MSG(maxstep < 0.5, "pad blend step %g m", maxstep);
    }
    // terrain away from the pad is not flat
    CHECK(fabs(terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + 2000.0 / R) - h0) > 1e-3);
}

TEST(terrain_finite_bounded) {
    int b, i, bad = 0;
    for (b = 0; b < BODY_COUNT; b++) {
        double amp = g_bodies[b].terrainAmp, lo = 1e30, hi = -1e30;
        double lim = amp * 1.2 + 0.4 * 0.15 * SKY_TAU * g_bodies[b].radius / 3.0 + 1.0;
        for (i = 0; i < 100000 / BODY_COUNT + 1; i++) {
            double a = (i * 0.61803398875) * 7.0 - 300.0, s;
            double h = terrain_height_slope(b, a, &s);
            if (!isfinite(h) || !isfinite(s)) bad++;
            if (h < lo) lo = h;
            if (h > hi) hi = h;
        }
        CHECK_MSG(lo > -lim && hi < lim, "%s range %g..%g lim %g", g_bodies[b].name, lo, hi, lim);
        if (!g_bodies[b].hasSurface) CHECK_MSG(lo == 0.0 && hi == 0.0, "%s should be flat", g_bodies[b].name);
        else CHECK_MSG(hi - lo > 0.1 * amp, "%s too flat: %g", g_bodies[b].name, hi - lo);
    }
    CHECK_MSG(bad == 0, "%d non-finite samples", bad);
    // a total of >= 1e5 samples on Earth alone, NaN-free
    bad = 0;
    for (i = 0; i < 100000; i++) {
        double s, h = terrain_height_slope(BODY_EARTH, i * 6.2831853e-5, &s);
        if (!isfinite(h) || !isfinite(s)) bad++;
    }
    CHECK(bad == 0);
}

TEST(terrain_slope_matches_fd) {
    int b, i;
    for (b = 0; b < BODY_COUNT; b++) {
        double R = g_bodies[b].radius;
        int badn = 0;
        double worst = 0.0;
        for (i = 0; i < 2000; i++) {
            double a = 0.01 + i * 0.0031415 + (i % 7) * 1.3e-4, s;
            double eps = 0.001 / R; // 1 mm of arc
            double h1 = terrain_height(b, a + eps), h0 = terrain_height(b, a - eps);
            double fd = (h1 - h0) / (2.0 * eps);
            double err;
            terrain_height_slope(b, a, &s);
            err = fabs(fd - s) / (fabs(s) + 0.01 * R); // relative, floor of 0.01 m per m
            if (err > worst) worst = err;
            if (err > 1e-3) badn++;
        }
        CHECK_MSG(badn == 0, "%s slope mismatches: %d (worst %g)", g_bodies[b].name, badn, worst);
    }
    // explicit check near the pad edge, where the blend kicks in
    {
        double R = g_bodies[BODY_EARTH].radius, s, a = TERRAIN_PAD_ANGLE + 120.0 / R, eps = 0.01 / R;
        double fd = (terrain_height(BODY_EARTH, a + eps) - terrain_height(BODY_EARTH, a - eps)) / (2.0 * eps);
        terrain_height_slope(BODY_EARTH, a, &s);
        CHECK_NEAR(s, fd, 1e-3 * (fabs(fd) + R * 0.001));
        a = TERRAIN_PAD_ANGLE - 150.0 / R;
        fd = (terrain_height(BODY_EARTH, a + eps) - terrain_height(BODY_EARTH, a - eps)) / (2.0 * eps);
        terrain_height_slope(BODY_EARTH, a, &s);
        CHECK_NEAR(s, fd, 1e-3 * (fabs(fd) + R * 0.001));
    }
}

double terrain_debug_crater(int body, double ang); // test hook in terrain.c

TEST(terrain_has_craters_and_bumps) {
    int b, i;
    for (b = 0; b < BODY_COUNT; b++) {
        double lo = 0.0, hi = 0.0;
        int n = 0;
        for (i = 0; i < 20000; i++) {
            double c = terrain_debug_crater(b, i * 3.1e-4);
            if (c < lo) lo = c;
            if (c > hi) hi = c;
            if (c != 0.0) n++;
        }
        if (g_bodies[b].craterAmt > 0.0 && g_bodies[b].hasSurface) {
            CHECK_MSG(n > 100 && lo < -5.0, "%s: craters n=%d lo=%g", g_bodies[b].name, n, lo);
            CHECK_MSG(hi > 0.0 && hi < -lo, "%s: rim %g vs bowl %g", g_bodies[b].name, hi, lo);
        } else {
            CHECK_MSG(n == 0, "%s should have no craters (%d)", g_bodies[b].name, n);
        }
    }
    // Earth: at close zoom the 25 m bumps show: height deviates from the straight
    // line between points 12.5 m either side by a visible amount (RMS).
    {
        double Re = g_bodies[BODY_EARTH].radius, ss = 0.0, rms;
        for (i = 0; i < 2000; i++) {
            double a = 1.0 + i * 3.0 / Re, w = 12.5 / Re;
            double dev = terrain_height(BODY_EARTH, a) -
                         0.5 * (terrain_height(BODY_EARTH, a - w) + terrain_height(BODY_EARTH, a + w));
            ss += dev * dev;
        }
        rms = sqrt(ss / 2000.0);
        CHECK_MSG(rms > 0.1 && rms < 5.0, "Earth close-up bumpiness rms %g m", rms);
        printf("  Earth bump rms (12.5 m baseline): %.3f m\n", rms);
    }
}

TEST(terrain_shade_range) {
    int b, i, ok = 1, varied = 0;
    for (b = 0; b < BODY_COUNT; b++) {
        float first = terrain_shade(b, 0.3, 0.0);
        for (i = 0; i < 400; i++) {
            float s = terrain_shade(b, i * 0.0137, i * 0.9);
            if (!(s >= 0.0f && s <= 1.0f)) ok = 0;
            if (fabsf(s - first) > 0.1f) varied = 1;
        }
    }
    CHECK(ok);
    CHECK(varied);
    CHECK(terrain_shade(BODY_EARTH, 1.0, 50.0) == terrain_shade(BODY_EARTH, 1.0 + SKY_TAU, 50.0));
}

TEST(terrain_speed) {
    // Report ns/call (not a pass/fail gate beyond a loose sanity bound).
    volatile double sink = 0.0;
    int i, n = 2000000;
    clock_t c0 = clock();
    for (i = 0; i < n; i++) sink += terrain_height(BODY_MOON, i * 1.7e-6);
    {
        double ns = (double)(clock() - c0) / CLOCKS_PER_SEC * 1e9 / n;
        clock_t c1 = clock();
        double ns2;
        for (i = 0; i < n; i++) sink += terrain_height(BODY_EARTH, 1.5 + i * 1.7e-7);
        ns2 = (double)(clock() - c1) / CLOCKS_PER_SEC * 1e9 / n;
        printf("  terrain_height: Moon %.1f ns/call, Earth (near pad) %.1f ns/call\n", ns, ns2);
        CHECK_MSG(ns < 1000.0 && ns2 < 1000.0, "terrain way too slow: %g / %g ns", ns, ns2);
    }
    (void)sink;
}
