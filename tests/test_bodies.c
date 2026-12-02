// test_bodies.c - body table, positions, SOI lookup, atmosphere.
#include <math.h>
#include <string.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/atmo.h"

TEST(bodies_surface_gravity) {
    bodies_init();
    CHECK_NEAR(body_surface_g(BODY_EARTH), 9.81, 0.01);
    CHECK_NEAR(body_surface_g(BODY_MOON), 1.62, 0.01);
    CHECK_NEAR(body_surface_g(BODY_MARS), 3.72, 0.01);
    CHECK_NEAR(body_surface_g(BODY_SUN), 274.0, 0.1);
    CHECK_NEAR(g_bodies[BODY_EARTH].radius, 6371e3 / 20.0, 1.0);
    CHECK_NEAR(g_bodies[BODY_SUN].radius, 34.8e6, 1.0);
}

TEST(bodies_table_sane) {
    int i;
    for (i = 0; i < BODY_COUNT; i++) {
        const Body *b = &g_bodies[i];
        CHECK_MSG(b->name && b->name[0], "body %d has no name", i);
        CHECK_MSG(b->radius > 0.0 && b->gm > 0.0, "%s radius/gm", b->name);
        CHECK_MSG(i == 0 ? b->parent == -1 : (b->parent >= 0 && b->parent < i),
                  "%s parent %d", b->name, b->parent);
        if (i > 0) {
            const Body *p = &g_bodies[b->parent];
            double raw = b->orbitRadius * pow(b->gm / p->gm, 0.4);
            double want = raw > 3.0 * b->radius ? raw : 3.0 * b->radius;
            CHECK_MSG(fabs(b->soi / want - 1.0) < 1e-6, "%s soi %g want %g", b->name, b->soi, want);
            // SOI must lie inside the parent's SOI and clear of the parent's surface
            CHECK_MSG(b->orbitRadius + b->soi < p->soi, "%s soi leaks out of %s", b->name, p->name);
            CHECK_MSG(b->orbitRadius - b->soi > p->radius + p->atmoHeight, "%s soi hits %s", b->name, p->name);
            CHECK_MSG(b->soi > b->radius, "%s soi inside body", b->name);
        }
        if (b->atmoHeight > 0.0) CHECK_MSG(b->rho0 > 0.0 && b->scaleH > 0.0, "%s atmo", b->name);
    }
    CHECK(g_bodies[BODY_SUN].soi >= 1e299);
    CHECK(!g_bodies[BODY_JUPITER].hasSurface && !g_bodies[BODY_SUN].hasSurface);
    CHECK(g_bodies[BODY_EARTH].hasSurface && g_bodies[BODY_EARTH].atmoHeight == 30000.0);
    CHECK(g_bodies[BODY_MOON].craterAmt > 0.0 && g_bodies[BODY_CALLISTO].craterAmt > 0.0);
    CHECK(g_bodies[BODY_MOON].atmoHeight == 0.0 && g_bodies[BODY_IO].atmoHeight == 0.0);
    // sibling moons' SOIs must not overlap (else lookup order would matter)
    for (i = 1; i < BODY_COUNT; i++) {
        int j;
        for (j = i + 1; j < BODY_COUNT; j++) {
            if (g_bodies[i].parent != g_bodies[j].parent) continue;
            CHECK_MSG(fabs(g_bodies[i].orbitRadius - g_bodies[j].orbitRadius) > g_bodies[i].soi + g_bodies[j].soi,
                      "%s / %s SOIs overlap", g_bodies[i].name, g_bodies[j].name);
        }
    }
}

TEST(bodies_soi_containment) {
    double t = 12345.0;
    int i;
    Vec2d e = body_pos(BODY_EARTH, t), m = body_pos(BODY_MOON, t);
    CHECK(g_bodies[BODY_MOON].orbitRadius + g_bodies[BODY_MOON].soi < g_bodies[BODY_EARTH].soi);
    CHECK_NEAR(v2d_len(v2d_sub(m, e)), g_bodies[BODY_MOON].orbitRadius, 1e-3);
    CHECK(body_soi_at(m, t) == BODY_MOON);
    CHECK(body_soi_at(v2d_add(e, v2d(0.0, 400e3)), t) == BODY_EARTH);
    CHECK(body_soi_at(v2d_add(e, v2d(5e7, 0.0)), t) == BODY_SUN);
    CHECK(body_soi_at(v2d(1e9, 0.0), t) == BODY_SUN);
    // a point just inside / just outside each body's SOI, in 4 directions
    for (i = 1; i < BODY_COUNT; i++) {
        int k;
        Vec2d c = body_pos(i, t);
        for (k = 0; k < 4; k++) {
            Vec2d dir = v2d_rot(v2d(1.0, 0.0), 0.3 + k * SKY_PI * 0.5);
            Vec2d pin = v2d_add(c, v2d_scale(dir, g_bodies[i].soi * 0.98));
            Vec2d pout = v2d_add(c, v2d_scale(dir, g_bodies[i].soi * 1.02));
            Vec2d psurf = v2d_add(c, v2d_scale(dir, g_bodies[i].radius + 10.0));
            CHECK_MSG(body_soi_at(pin, t) == i, "%s: inside point -> %d", g_bodies[i].name, body_soi_at(pin, t));
            CHECK_MSG(body_soi_at(psurf, t) == i, "%s: surface point", g_bodies[i].name);
            CHECK_MSG(body_soi_at(pout, t) == g_bodies[i].parent, "%s: outside point -> %d",
                      g_bodies[i].name, body_soi_at(pout, t));
        }
    }
}

TEST(bodies_positions_continuous_and_velocity) {
    int i, k;
    for (i = 0; i < BODY_COUNT; i++) {
        for (k = 0; k < 20; k++) {
            double t = k * 7.77e5 + 3.0, h = 0.5;
            Vec2d p0 = body_pos(i, t - h), p1 = body_pos(i, t + h), v = body_vel(i, t);
            Vec2d fd = v2d_scale(v2d_sub(p1, p0), 1.0 / (2.0 * h));
            double vm = v2d_len(v) + 1e-9;
            CHECK_MSG(v2d_len(v2d_sub(fd, v)) / (vm + 1.0) < 1e-5, "%s t=%g vel %g,%g fd %g,%g",
                      g_bodies[i].name, t, v.x, v.y, fd.x, fd.y);
            // continuity: a 1 ms step moves no more than |v| * 1 ms (+ slack)
            {
                Vec2d a = body_pos(i, t), b = body_pos(i, t + 1e-3);
                CHECK_MSG(v2d_len(v2d_sub(b, a)) <= vm * 1e-3 * 1.01 + 1e-3, "%s jump", g_bodies[i].name);
            }
        }
    }
    CHECK(body_pos(BODY_SUN, 1e6).x == 0.0 && body_pos(BODY_SUN, 1e6).y == 0.0);
    CHECK(body_period(BODY_SUN) == 0.0);
    // a full period brings Earth back
    {
        double T = body_period(BODY_EARTH);
        Vec2d a = body_pos(BODY_EARTH, 100.0), b = body_pos(BODY_EARTH, 100.0 + T);
        CHECK(T > 0.0);
        CHECK(v2d_len(v2d_sub(a, b)) < 1.0);
        CHECK_NEAR(v2d_len(body_vel(BODY_EARTH, 5.0)), sqrt(g_bodies[0].gm / g_bodies[BODY_EARTH].orbitRadius), 1e-6);
    }
    // orbits are CCW: angular momentum of Moon about Earth is positive
    {
        Vec2d r = v2d_sub(body_pos(BODY_MOON, 9.0), body_pos(BODY_EARTH, 9.0));
        Vec2d v = v2d_sub(body_vel(BODY_MOON, 9.0), body_vel(BODY_EARTH, 9.0));
        CHECK(v2d_cross(r, v) > 0.0);
    }
}

TEST(atmo_density_profile) {
    int b;
    CHECK_NEAR(atmo_density(BODY_EARTH, 0.0), 1.225, 1e-12);
    CHECK_NEAR(atmo_density(BODY_EARTH, 4400.0), 1.225 * exp(-1.0), 1e-9);
    // No step at the top of the air: drag and heating fade in, they do not switch on.
    for (b = 0; b < BODY_COUNT; b++) {
        double top = g_bodies[b].atmoHeight;
        if (top <= 0.0 || g_bodies[b].rho0 <= 0.0) continue;
        CHECK_MSG(atmo_density(b, top - 10.0) < g_bodies[b].rho0 * 1e-4, "%s density steps at the top", g_bodies[b].name);
        CHECK_MSG(atmo_pressure_frac(b, top - 10.0) < 1e-4, "%s pressure steps at the top", g_bodies[b].name);
        // Below the top quarter the air is the plain exponential (ascent/re-entry tuning).
        CHECK_MSG(fabs(atmo_density(b, 0.7 * top) / (g_bodies[b].rho0 * exp(-0.7 * top / g_bodies[b].scaleH)) - 1.0) < 1e-12,
                  "%s air changed low down", g_bodies[b].name);
    }
    CHECK(atmo_density(BODY_EARTH, 30000.0) == 0.0);
    CHECK(atmo_density(BODY_EARTH, 29999.0) > 0.0);
    CHECK(atmo_density(BODY_EARTH, 1e7) == 0.0);
    CHECK(atmo_density(BODY_MOON, 0.0) == 0.0);
    CHECK(atmo_density(BODY_SUN, 0.0) == 0.0);
    CHECK(atmo_density(-1, 0.0) == 0.0 && atmo_density(BODY_COUNT, 0.0) == 0.0);
    CHECK_NEAR(atmo_density(BODY_VENUS, 0.0), 8.0, 1e-12);
    CHECK_NEAR(atmo_density(BODY_MARS, 0.0), 0.02, 1e-12);
    CHECK_NEAR(atmo_density(BODY_JUPITER, 0.0), 2.0, 1e-12);
    for (b = 0; b < BODY_COUNT; b++) {
        double h, prev = 1e30, top = g_bodies[b].atmoHeight;
        int mono = 1, finite = 1;
        for (h = -3000.0; h < top + 5000.0; h += 97.0) {
            double r = atmo_density(b, h);
            if (r > prev) mono = 0;
            if (!(r >= 0.0) || isinf(r)) finite = 0;
            prev = r;
        }
        CHECK_MSG(mono, "%s density not monotonic", g_bodies[b].name);
        CHECK_MSG(finite, "%s density NaN/inf", g_bodies[b].name);
        CHECK_MSG(atmo_density(b, top + 1.0) == 0.0, "%s above top", g_bodies[b].name);
    }
}

TEST(atmo_pressure_and_sky) {
    CHECK_NEAR(atmo_pressure_frac(BODY_EARTH, 0.0), 1.0, 1e-12);
    CHECK_NEAR(atmo_pressure_frac(BODY_EARTH, -500.0), 1.0, 1e-12);
    CHECK_NEAR(atmo_pressure_frac(BODY_MARS, 0.0), 1.0, 1e-12);
    CHECK(atmo_pressure_frac(BODY_EARTH, 10000.0) < 0.2 && atmo_pressure_frac(BODY_EARTH, 10000.0) > 0.05);
    CHECK(atmo_pressure_frac(BODY_EARTH, 40000.0) == 0.0);
    CHECK(atmo_pressure_frac(BODY_MOON, 0.0) == 0.0);
    CHECK(atmo_sky_t(BODY_EARTH, 0.0) == 0.0f);
    CHECK(atmo_sky_t(BODY_EARTH, 30000.0) == 1.0f);
    CHECK(atmo_sky_t(BODY_EARTH, 5000.0) > 0.0f && atmo_sky_t(BODY_EARTH, 5000.0) < atmo_sky_t(BODY_EARTH, 15000.0));
    CHECK(atmo_sky_t(BODY_MOON, 0.0) == 1.0f);
}
