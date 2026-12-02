// test_orbit.c - state <-> orbit round trips, propagation vs RK4, invariants.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "sim/orbit.h"
#include "sim/bodies.h"

#define MU 9.954611e11   // ~Earth
#define R0 418550.0      // ~100 km above the scaled Earth

typedef struct { const char *name; Vec2d r, v; } OCase;

static double vesc(double r) { return sqrt(2.0 * MU / r); }
static double vcirc(double r) { return sqrt(MU / r); }

// The shared set of awkward cases.
static int make_cases(OCase *c) {
    int n = 0;
    Vec2d u = v2d_norm(v2d(0.6, -0.8)), w = v2d_perp(u);
    c[n].name = "circular";      c[n].r = v2d_scale(u, R0); c[n].v = v2d_scale(w, vcirc(R0)); n++;
    c[n].name = "near-circular"; c[n].r = v2d_scale(u, R0); c[n].v = v2d_scale(w, vcirc(R0) * (1.0 + 3e-11)); n++;
    c[n].name = "elliptic";      c[n].r = v2d(-3e5, 7e5);  c[n].v = v2d(-1400.0, -350.0); n++;
    c[n].name = "high-e";        c[n].r = v2d_scale(u, R0); c[n].v = v2d_add(v2d_scale(w, vesc(R0) * 0.99), v2d_scale(u, 30.0)); n++;
    c[n].name = "retrograde";    c[n].r = v2d(5e5, 2e5);   c[n].v = v2d(300.0, -1300.0); n++;
    c[n].name = "hyperbolic";    c[n].r = v2d_scale(u, R0); c[n].v = v2d_add(v2d_scale(w, vesc(R0) * 1.5), v2d_scale(u, 400.0)); n++;
    c[n].name = "hyper-retro";   c[n].r = v2d(-6e5, 1e5);  c[n].v = v2d(-2500.0, -2600.0); n++;
    c[n].name = "near-parab-";   c[n].r = v2d_scale(u, R0); c[n].v = v2d_add(v2d_scale(w, vesc(R0) * 0.8), v2d_scale(u, vesc(R0) * 0.6 * (1.0 - 4e-8))); n++;
    c[n].name = "near-parab+";   c[n].r = v2d_scale(u, R0); c[n].v = v2d_add(v2d_scale(w, vesc(R0) * 0.8), v2d_scale(u, vesc(R0) * 0.6 * (1.0 + 4e-8))); n++;
    c[n].name = "parab-exactish"; c[n].r = v2d(R0, 0.0); c[n].v = v2d(0.0, vesc(R0)); n++;
    c[n].name = "radial-up-bound";  c[n].r = v2d_scale(u, R0); c[n].v = v2d_scale(u, 1500.0); n++;
    c[n].name = "radial-down";      c[n].r = v2d_scale(u, 2e6); c[n].v = v2d_scale(u, -500.0); n++;
    c[n].name = "radial-up-escape"; c[n].r = v2d_scale(u, R0); c[n].v = v2d_scale(u, vesc(R0) * 1.3); n++;
    c[n].name = "radial-at-rest";   c[n].r = v2d(0.0, 1e6); c[n].v = v2d(0.0, 0.0); n++;
    c[n].name = "near-radial";      c[n].r = v2d_scale(u, R0); c[n].v = v2d_add(v2d_scale(u, 1500.0), v2d_scale(w, 1e-6)); n++;
    return n;
}

static double rel_err(Vec2d a, Vec2d b, double scale) { return v2d_len(v2d_sub(a, b)) / scale; }

TEST(orbit_round_trip) {
    OCase c[32];
    int n = make_cases(c), i;
    for (i = 0; i < n; i++) {
        Orbit o;
        Vec2d r, v;
        int rc = orbit_from_state(&o, BODY_EARTH, MU, c[i].r, c[i].v, 1234.5);
        orbit_state_at(&o, 1234.5, &r, &v);
        CHECK_MSG(rc == 0, "%s: rc %d", c[i].name, rc);
        CHECK_MSG(rel_err(r, c[i].r, v2d_len(c[i].r)) < 1e-6, "%s: r err %g", c[i].name, rel_err(r, c[i].r, v2d_len(c[i].r)));
        CHECK_MSG(rel_err(v, c[i].v, v2d_len(c[i].v) + vcirc(v2d_len(c[i].r)) * 1e-3) < 1e-6, "%s: v err %g (%g,%g vs %g,%g)",
                  c[i].name, rel_err(v, c[i].v, v2d_len(c[i].v) + 1.0), v.x, v.y, c[i].v.x, c[i].v.y);
        CHECK_MSG(isfinite(o.a) || fabs(o.e - 1.0) < 1e-6, "%s: a inf but e=%g", c[i].name, o.e);
        CHECK_MSG(o.p >= 0.0 && o.rp >= 0.0 && isfinite(o.e) && isfinite(o.argp) && isfinite(o.meanAnom0),
                  "%s: bad elements", c[i].name);
    }
    // direction flags
    {
        Orbit o;
        orbit_from_state(&o, 0, MU, c[4].r, c[4].v, 0.0);
        CHECK(o.dir == -1);
        orbit_from_state(&o, 0, MU, c[2].r, c[2].v, 0.0);
        CHECK(o.dir == 1);
        CHECK(o.e > 0.0 && o.e < 1.0 && o.a > 0.0 && isfinite(o.period));
        orbit_from_state(&o, 0, MU, c[5].r, c[5].v, 0.0);
        CHECK(o.e > 1.0 && o.a < 0.0 && isinf(o.period) && isinf(o.ra));
        orbit_from_state(&o, 0, MU, c[0].r, c[0].v, 0.0);
        CHECK(o.e < 1e-9);
        CHECK(orbit_from_state(&o, 0, MU, v2d(0.0, 0.0), v2d(1.0, 0.0), 0.0) == -1);
    }
}

// Two-body RK4 (fixed step) for reference.
static void rk4(Vec2d *r, Vec2d *v, double dt, int steps) {
    int i;
    for (i = 0; i < steps; i++) {
        Vec2d r0 = *r, v0 = *v, k1r, k1v, k2r, k2v, k3r, k3v, k4r, k4v, rr;
        double d;
#define ACC(p) (d = v2d_len(p), v2d_scale(p, -MU / (d * d * d)))
        k1r = v0; k1v = ACC(r0);
        rr = v2d_add(r0, v2d_scale(k1r, dt * 0.5)); k2r = v2d_add(v0, v2d_scale(k1v, dt * 0.5)); k2v = ACC(rr);
        rr = v2d_add(r0, v2d_scale(k2r, dt * 0.5)); k3r = v2d_add(v0, v2d_scale(k2v, dt * 0.5)); k3v = ACC(rr);
        rr = v2d_add(r0, v2d_scale(k3r, dt));       k4r = v2d_add(v0, v2d_scale(k3v, dt));       k4v = ACC(rr);
#undef ACC
        *r = v2d_add(r0, v2d_scale(v2d_add(v2d_add(k1r, k4r), v2d_scale(v2d_add(k2r, k3r), 2.0)), dt / 6.0));
        *v = v2d_add(v0, v2d_scale(v2d_add(v2d_add(k1v, k4v), v2d_scale(v2d_add(k2v, k3v), 2.0)), dt / 6.0));
    }
}

TEST(orbit_matches_rk4) {
    OCase c[32];
    int n = make_cases(c), i;
    for (i = 0; i < n; i++) {
        Orbit o;
        Vec2d r = c[i].r, v = c[i].v, ro, vo;
        double span, rmin = 2e5;
        int steps = 200000, k;
        orbit_from_state(&o, 0, MU, r, v, 50.0);
        if (o.rp < rmin && o.p > 0.0) continue; // would dive through the centre: not a fair RK4 case
        span = isfinite(o.period) && o.period < 2e5 ? o.period : 2e4;
        if (o.p == 0.0) {
            // radial: stay well clear of the centre (stop before falling below 2e5 m)
            double tc = orbit_time_to_radius(&o, 50.0, rmin, 0);
            span = (tc > 0.0 ? tc - 50.0 : 4000.0) * 0.97;
            if (span > 4000.0) span = 4000.0;
        }
        if (o.rp < 5e5 && isfinite(o.period) && o.e > 0.9) steps = 2000000; // sharp periapsis
        // compare at several checkpoints across the span
        for (k = 1; k <= 4; k++) {
            rk4(&r, &v, span / 4.0 / steps, steps);
            orbit_state_at(&o, 50.0 + span * k / 4.0, &ro, &vo);
            CHECK_MSG(rel_err(ro, r, v2d_len(r)) < 1e-4, "%s: k=%d pos err %g", c[i].name, k, rel_err(ro, r, v2d_len(r)));
            CHECK_MSG(rel_err(vo, v, v2d_len(v) + 1.0) < 1e-4, "%s: k=%d vel err %g", c[i].name, k, rel_err(vo, v, v2d_len(v) + 1.0));
        }
    }
}

TEST(orbit_invariants_along_path) {
    OCase c[32];
    int n = make_cases(c), i, k;
    for (i = 0; i < n; i++) {
        Orbit o;
        double E0, h0, span;
        orbit_from_state(&o, 0, MU, c[i].r, c[i].v, 0.0);
        E0 = 0.5 * v2d_len2(c[i].v) - MU / v2d_len(c[i].r);
        h0 = v2d_cross(c[i].r, c[i].v);
        span = isfinite(o.period) && o.period < 1e7 ? 3.0 * o.period : 1e6;
        for (k = 0; k <= 60; k++) {
            Vec2d r, v;
            double t = -span + 2.0 * span * k / 60.0, E, h, sc;
            orbit_state_at(&o, t, &r, &v);
            if (v2d_len(r) < 1000.0) continue; // radial passing the centre: speed blows up
            E = 0.5 * v2d_len2(v) - MU / v2d_len(r);
            h = v2d_cross(r, v);
            sc = MU / v2d_len(r);
            CHECK_MSG(isfinite(r.x) && isfinite(r.y) && isfinite(v.x) && isfinite(v.y), "%s: non-finite at t=%g", c[i].name, t);
            CHECK_MSG(fabs(E - E0) < 1e-8 * sc, "%s: energy drift %g at t=%g", c[i].name, (E - E0) / sc, t);
            CHECK_MSG(fabs(h - h0) < 1e-8 * sqrt(MU * v2d_len(r)), "%s: h drift %g", c[i].name, h - h0);
            // the true anomaly reproduces the position
            if (o.p > 0.0) {
                Vec2d pt = orbit_pos_at_true(&o, orbit_true_at(&o, t));
                CHECK_MSG(rel_err(pt, r, v2d_len(r)) < 1e-7, "%s: pos_at_true mismatch %g", c[i].name, rel_err(pt, r, v2d_len(r)));
            }
        }
    }
}

TEST(orbit_rebuild_consistent) {
    // propagate, rebuild from the propagated state, propagate again: same answer
    OCase c[32];
    int n = make_cases(c), i;
    for (i = 0; i < n; i++) {
        Orbit o1, o2;
        Vec2d r1, v1, ra, rb;
        double t1 = 777.0, t2 = 2500.0;
        orbit_from_state(&o1, 0, MU, c[i].r, c[i].v, 0.0);
        orbit_state_at(&o1, t1, &r1, &v1);
        if (v2d_len(r1) < 1e4) continue;
        orbit_from_state(&o2, 0, MU, r1, v1, t1);
        orbit_state_at(&o1, t2, &ra, 0);
        orbit_state_at(&o2, t2, &rb, 0);
        if (v2d_len(ra) < 1e4) continue;
        CHECK_MSG(rel_err(ra, rb, v2d_len(ra)) < 1e-6, "%s: rebuild drift %g", c[i].name, rel_err(ra, rb, v2d_len(ra)));
    }
}

TEST(orbit_long_times_no_nan) {
    OCase c[32];
    int n = make_cases(c), i, k;
    for (i = 0; i < n; i++) {
        Orbit o;
        orbit_from_state(&o, 0, MU, c[i].r, c[i].v, 0.0);
        for (k = -12; k <= 12; k++) {
            Vec2d r, v;
            double t = (k < 0 ? -1.0 : 1.0) * pow(10.0, abs(k)) * 0.37;
            orbit_state_at(&o, t, &r, &v);
            CHECK_MSG(isfinite(r.x) && isfinite(r.y) && isfinite(v.x) && isfinite(v.y),
                      "%s: NaN/inf at t=%g", c[i].name, t);
            CHECK_MSG(isfinite(orbit_true_at(&o, t)), "%s: true anomaly NaN at t=%g", c[i].name, t);
        }
    }
}
