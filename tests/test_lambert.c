// test_lambert.c - the 2D Lambert solver: the velocity it returns, propagated on a real
// Kepler orbit for tof seconds, must land on r2 (both directions, short and long way round).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/lambert.h"
#include "sim/orbit.h"

static double miss(double gm, Vec2d r1, Vec2d r2, double tof, int dir, double *dvOut) {
    Vec2d v1, v2, p, q;
    Orbit o;
    if (!lambert2d(gm, r1, r2, tof, dir, &v1, &v2)) return 1e30;
    if (orbit_from_state(&o, BODY_EARTH, gm, r1, v1, 0.0) != 0) return 1e30;
    orbit_state_at(&o, tof, &p, &q);
    if (dvOut) *dvOut = v2d_len(v1);
    return v2d_len(v2d_sub(p, r2)) + 100.0 * v2d_len(v2d_sub(q, v2));
}

TEST(lambert_lands_on_target_both_ways) {
    double gm = g_bodies[BODY_EARTH].gm, ra = g_bodies[BODY_EARTH].radius + 100000.0, worst = 0.0, m;
    int dir, k;
    for (dir = -1; dir <= 1; dir += 2)
        for (k = 1; k < 12; k++) {
            double ang = 0.5 * k, rb = ra * (1.0 + 0.05 * (k % 4));
            double T = 0.45 * 2.0 * SKY_PI * sqrt(ra * ra * ra / gm) * (0.6 + 0.07 * k);
            Vec2d r1 = v2d(ra, 0.0), r2 = v2d(rb * cos(dir * ang), rb * sin(dir * ang));
            m = miss(gm, r1, r2, T, dir, NULL);
            if (m > worst) worst = m;
            CHECK_MSG(m < 1.0, "dir %d k %d miss %.3f", dir, k, m);
        }
    printf("    lambert worst miss %.4f m\n", worst);
}

TEST(lambert_hohmann_dv_matches_textbook) {
    double gm = g_bodies[BODY_EARTH].gm, r1 = g_bodies[BODY_EARTH].radius + 100000.0, r2 = r1 * 1.3;
    double a = 0.5 * (r1 + r2), T = SKY_PI * sqrt(a * a * a / gm), vc = sqrt(gm / r1);
    double dv1 = sqrt(gm * (2.0 / r1 - 1.0 / a)) - vc, dv;
    Vec2d v1, v2;
    CHECK(lambert2d(gm, v2d(r1, 0.0), v2d(-r2, 0.0), T, 1, &v1, &v2));
    dv = v2d_len(v2d_sub(v1, v2d(0.0, vc)));
    CHECK_NEAR(dv, dv1, 0.5);
}

TEST(lambert_rejects_impossible) {
    Vec2d v1, v2;
    double gm = g_bodies[BODY_EARTH].gm, r = g_bodies[BODY_EARTH].radius + 100000.0;
    CHECK(!lambert2d(gm, v2d(r, 0.0), v2d(0.0, r), -5.0, 1, &v1, &v2));
    CHECK(!lambert2d(gm, v2d(r, 0.0), v2d(r, 0.0), 1000.0, 1, &v1, &v2));   // same point: no angle
}
