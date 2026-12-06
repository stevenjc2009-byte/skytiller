// test_terrain_cache.c - TECH-2: the terrain height cache matches the noise and is faster.
#include <math.h>
#include <stdio.h>
#include <time.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

double terrain_debug_exact(int body, double ang, double *dh);   // hooks in terrain.c
unsigned terrain_debug_cache_n(int body);
void terrain_debug_use_cache(int on);

static double pad_dist(int b, double a) {   // metres of arc from the Earth pad centre (else huge)
    double d;
    if (b != BODY_EARTH) return 1e30;
    d = remainder(a - TERRAIN_PAD_ANGLE, SKY_TAU) * g_bodies[b].radius;
    if (d < 0.0 && d > -(TERRAIN_STRIP_LEN + 260.0)) return 0.0;   // the runway beside it is flattened too
    return fabs(d);
}

// Every body, 200k scattered angles + a dense 1 cm walk: cached height within 2 cm of the
// noise, slope close too (outside the Earth pad blend, which the cache does not change).
TEST(terrain_cache_matches_noise) {
    int b, i;
    uint32_t s = 12345u;
    for (b = 0; b < BODY_COUNT; b++) {
        double worst = 0.0, worstS = 0.0, R = g_bodies[b].radius;
        unsigned n = terrain_debug_cache_n(b);
        if (!g_bodies[b].hasSurface) continue;
        CHECK_MSG(n >= 16 && (n & (n - 1)) == 0 && SKY_TAU * R / n <= 1.0, "%s cache n %u", g_bodies[b].name, n);
        for (i = 0; i < 200000 + 20000; i++) {
            double a, sl, de, h, he, err;
            if (i < 200000) {
                s = s * 1664525u + 1013904223u;
                a = (double)s / 4294967296.0 * SKY_TAU * 3.0 - SKY_TAU;
            } else {
                a = 1.234 + (double)(i - 200000) * 0.01 / R;
            }
            if (pad_dist(b, a) < TERRAIN_PAD_HALFWIDTH + 260.0) continue;
            h = terrain_height_slope(b, a, &sl);
            he = terrain_debug_exact(b, a, &de);
            err = fabs(h - he);
            if (err > worst) worst = err;
            err = fabs(sl - de) / R;   // m per m of ground
            if (err > worstS) worstS = err;
        }
        printf("  cache %-8s n=%-8u spacing %.2f m  max |dh| %.4f m  max |dslope| %.4f\n", g_bodies[b].name, n,
               SKY_TAU * R / n, worst, worstS);
        CHECK_MSG(worst < 0.02, "%s cache error %g m", g_bodies[b].name, worst);
        CHECK_MSG(worstS < 0.05, "%s cache slope error %g", g_bodies[b].name, worstS);
    }
}

// On a cache sample the value is the noise itself (float storage: < 1 mm).
TEST(terrain_cache_exact_on_samples) {
    int b, k, bad = 0;
    for (b = 0; b < BODY_COUNT; b++) {
        unsigned n = terrain_debug_cache_n(b);
        if (!g_bodies[b].hasSurface) continue;
        for (k = 0; k < 500; k++) {
            unsigned g = (unsigned)((k * 2654435761u) % n);
            double a = SKY_TAU * (double)g / (double)n, de;
            if (pad_dist(b, a) < TERRAIN_PAD_HALFWIDTH + 260.0) continue;
            if (fabs(terrain_height(b, a) - terrain_debug_exact(b, a, &de)) > 1e-3) bad++;
        }
    }
    CHECK_MSG(bad == 0, "%d samples off the noise", bad);
}

static double ns_per(clock_t c0, long n) { return (double)(clock() - c0) / CLOCKS_PER_SEC * 1e9 / (double)n; }

// Host benchmark of the real calls, cache bypassed (= before TECH-2) vs cache on, on the
// three ways the game asks:
//  landing: 120 corner probes within 20 m around a craft moving 1 m per step (Moon);
//  skimming: the same at 30 m per step;
//  drawing: 65 world-anchored samples 1.5 km apart, panning 1 sample every 8 frames (Earth);
//  scattered: every call somewhere new (worst case for the cache, Moon).
TEST(terrain_cache_benchmark) {
    volatile double sink = 0.0;
    double R = g_bodies[BODY_MOON].radius, Re = g_bodies[BODY_EARTH].radius, d, nb[4][2];
    long n = 0;
    int pass, rep, st, k;
    for (rep = 0; rep < 2; rep++)            // 2 rounds, best of: less timer noise
        for (pass = 0; pass < 2; pass++) {   // 0 = no cache, 1 = cache
            double t[4];
            clock_t c0;
            int sp;
            terrain_debug_use_cache(pass);
            for (sp = 0; sp < 2; sp++) {
                c0 = clock();
                n = 0;
                for (st = 0; st < 20000; st++) {
                    double a0 = 0.3 + (double)st * (sp ? 30.0 : 1.0) / R;
                    for (k = 0; k < 120; k++, n++)
                        sink += terrain_height_slope(BODY_MOON, a0 + ((double)(k % 40) * 0.5 - 10.0) / R, &d);
                }
                t[3 * sp] = ns_per(c0, n);
            }
            c0 = clock();
            n = 0;
            for (st = 0; st < 20000; st++)
                for (k = 0; k < 65; k++, n++) sink += terrain_height(BODY_EARTH, 2.0 + (double)(st / 8 + k) * 1500.0 / Re);
            t[1] = ns_per(c0, n);
            c0 = clock();
            n = 0;
            for (st = 0; st < 2000000; st++, n++) sink += terrain_height(BODY_MOON, (double)st * 0.7548776662);
            t[2] = ns_per(c0, n);
            for (k = 0; k < 4; k++)
                if (rep == 0 || t[k] < nb[k][pass]) nb[k][pass] = t[k];
        }
    terrain_debug_use_cache(1);
    printf("  terrain bench ns/call (no cache -> cache): landing %.1f -> %.1f, skimming %.1f -> %.1f, "
           "drawing %.1f -> %.1f, scattered %.1f -> %.1f\n", nb[0][0], nb[0][1], nb[3][0], nb[3][1],
           nb[1][0], nb[1][1], nb[2][0], nb[2][1]);
    CHECK_MSG(nb[0][1] < nb[0][0] && nb[3][1] < nb[3][0] && nb[1][1] < nb[1][0], "cache not faster where it matters");
    (void)sink;
}
