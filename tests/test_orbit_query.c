// test_orbit_query.c - rp/ra, radius crossings, peri/apo times, sampling, encounters.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "sim/orbit.h"
#include "sim/bodies.h"

#define MU 9.954611e11
#define R0 418550.0

extern int orbit__debug_gap_evals; // test hook in orbit_query.c

static double radial_speed(const Orbit *o, double t) {
    Vec2d r, v;
    orbit_state_at(o, t, &r, &v);
    return v2d_dot(r, v) / v2d_len(r);
}
static double radius_at(const Orbit *o, double t) {
    Vec2d r;
    orbit_state_at(o, t, &r, 0);
    return v2d_len(r);
}

TEST(orbit_rp_ra) {
    Orbit o;
    double rp = 5e5, ra = 3e6, a = 0.5 * (rp + ra), e = (ra - rp) / (ra + rp);
    double vp = sqrt(MU * (2.0 / rp - 1.0 / a));
    orbit_from_state(&o, 0, MU, v2d(0.0, -rp), v2d(vp, 0.0), 0.0);
    CHECK_NEAR(o.rp, rp, rp * 1e-9);
    CHECK_NEAR(o.ra, ra, ra * 1e-9);
    CHECK_NEAR(o.e, e, 1e-9);
    CHECK_NEAR(o.a, a, a * 1e-9);
    CHECK_NEAR(o.p, a * (1.0 - e * e), a * 1e-9);
    CHECK_NEAR(o.period, SKY_TAU * sqrt(a * a * a / MU), 1e-6);
    CHECK_NEAR(wrap_angle(o.argp + SKY_PI * 0.5), 0.0, 1e-9); // periapsis points down (-y)
    CHECK(o.dir == 1);
    // same ellipse flown clockwise
    orbit_from_state(&o, 0, MU, v2d(0.0, -rp), v2d(-vp, 0.0), 0.0);
    CHECK(o.dir == -1);
    CHECK_NEAR(o.ra, ra, ra * 1e-9);
    // hyperbola: rp and infinite ra
    orbit_from_state(&o, 0, MU, v2d(rp, 0.0), v2d(0.0, 1.2 * sqrt(2.0 * MU / rp)), 0.0);
    CHECK_NEAR(o.rp, rp, rp * 1e-9);
    CHECK(isinf(o.ra) && isinf(o.period) && o.e > 1.0);
    // vertical launch (radial): apoapsis = max height, periapsis at the centre
    {
        double v0 = 1000.0, eps = 0.5 * v0 * v0 - MU / R0, top = -MU / eps;
        orbit_from_state(&o, 0, MU, v2d(0.0, R0), v2d(0.0, v0), 0.0);
        CHECK(o.p == 0.0 && o.rp == 0.0);
        CHECK_NEAR(o.ra, top, top * 1e-9);
        CHECK_NEAR(radius_at(&o, orbit_next_apoapsis(&o, 0.0)), top, top * 1e-9);
    }
}

TEST(orbit_time_to_radius) {
    Orbit o;
    double rp = 5e5, ra = 3e6, a = 0.5 * (rp + ra), vp = sqrt(MU * (2.0 / rp - 1.0 / a)), rad = 1.2e6;
    double t0 = 100.0, tr, tf;
    int k;
    orbit_from_state(&o, 0, MU, v2d(rp, 0.0), v2d(0.0, vp), 0.0);
    for (k = 0; k < 12; k++) {
        double ts = t0 + k * o.period / 11.3;
        tr = orbit_time_to_radius(&o, ts, rad, 1);
        tf = orbit_time_to_radius(&o, ts, rad, 0);
        CHECK(tr >= ts && tr <= ts + o.period);
        CHECK(tf >= ts && tf <= ts + o.period);
        CHECK_NEAR(radius_at(&o, tr), rad, rad * 1e-9);
        CHECK_NEAR(radius_at(&o, tf), rad, rad * 1e-9);
        CHECK(radial_speed(&o, tr) > 0.0);
        CHECK(radial_speed(&o, tf) < 0.0);
        // no earlier crossing in the given direction: sampled radius never passes rad before
        {
            int j, early = 0;
            for (j = 1; j < 200; j++) {
                double t1 = ts + (tr - ts) * (j - 1) / 200.0, t2 = ts + (tr - ts) * j / 200.0;
                if (radius_at(&o, t1) < rad && radius_at(&o, t2) >= rad) early = 1;
            }
            CHECK_MSG(!early, "earlier rising crossing missed (start %g)", ts);
        }
    }
    CHECK(orbit_time_to_radius(&o, t0, rp * 0.9, 1) < 0.0);
    CHECK(orbit_time_to_radius(&o, t0, ra * 1.1, 1) < 0.0);
    // hyperbola after periapsis: rising crossing exists, falling does not
    orbit_from_state(&o, 0, MU, v2d(rp, 0.0), v2d(0.0, 1.3 * sqrt(2.0 * MU / rp)), 0.0);
    tr = orbit_time_to_radius(&o, 10.0, 5e7, 1);
    CHECK(tr > 10.0);
    CHECK_NEAR(radius_at(&o, tr), 5e7, 5e7 * 1e-9);
    CHECK(orbit_time_to_radius(&o, 10.0, 5e7, 0) < 0.0);
    // ...but before periapsis the falling crossing is found
    tf = orbit_time_to_radius(&o, -5000.0, 1e6, 0);
    CHECK(tf > -5000.0 && tf < 0.0);
    CHECK_NEAR(radius_at(&o, tf), 1e6, 1e6 * 1e-9);
    // circular orbit never crosses another radius
    orbit_from_state(&o, 0, MU, v2d(R0, 0.0), v2d(0.0, sqrt(MU / R0)), 0.0);
    CHECK(orbit_time_to_radius(&o, 0.0, R0 * 1.5, 1) < 0.0);
    CHECK(orbit_time_to_radius(&o, 0.0, R0 * 0.5, 0) < 0.0);
    // radial fall: time to hit the ground from rest at 2 R0
    orbit_from_state(&o, 0, MU, v2d(0.0, 2.0 * R0), v2d(0.0, 0.0), 0.0);
    tf = orbit_time_to_radius(&o, 0.0, R0, 0);
    CHECK(tf > 0.0);
    CHECK_NEAR(radius_at(&o, tf), R0, R0 * 1e-9);
    {
        // closed form: free fall from rest at rmax to r: t = sqrt(rmax^3/(2mu)) (sqrt(x(1-x)) + acos(sqrt(x)))
        double rm = 2.0 * R0, x = R0 / rm;
        CHECK_NEAR(tf, sqrt(rm * rm * rm / (2.0 * MU)) * (sqrt(x * (1.0 - x)) + acos(sqrt(x))), 1e-6 * tf);
    }
}

TEST(orbit_peri_apo_times) {
    Orbit o;
    Vec2d r = v2d(-4e5, 9e5), v = v2d(-1100.0, -420.0);
    int k;
    orbit_from_state(&o, 0, MU, r, v, 0.0);
    CHECK(isfinite(o.period) && o.e > 0.05);
    for (k = 0; k < 10; k++) {
        double ts = k * o.period * 0.137 - 3000.0;
        double tp = orbit_next_periapsis(&o, ts), ta = orbit_next_apoapsis(&o, ts);
        CHECK(tp >= ts && tp <= ts + o.period * (1.0 + 1e-12));
        CHECK(ta >= ts && ta <= ts + o.period * (1.0 + 1e-12));
        CHECK_NEAR(radius_at(&o, tp), o.rp, o.rp * 1e-9);
        CHECK_NEAR(radius_at(&o, ta), o.ra, o.ra * 1e-9);
        CHECK_NEAR(fabs(ta - tp), 0.5 * o.period, 1e-6 * o.period);
        CHECK(fabs(radial_speed(&o, tp)) < 1e-6 && fabs(radial_speed(&o, ta)) < 1e-6);
    }
    // hyperbola: apoapsis never; periapsis only if not yet passed
    orbit_from_state(&o, 0, MU, v2d(R0, 0.0), v2d(-500.0, 1.4 * sqrt(2.0 * MU / R0)), 0.0);
    CHECK(orbit_next_apoapsis(&o, 0.0) < 0.0);
    {
        double tp = orbit_next_periapsis(&o, 0.0);
        CHECK(tp > 0.0);
        CHECK_NEAR(radius_at(&o, tp), o.rp, o.rp * 1e-9);
        CHECK(orbit_next_periapsis(&o, tp + 10.0) < 0.0);
    }
}

TEST(orbit_sample_on_conic) {
    Vec2d pts[256];
    const struct { Vec2d r, v; double maxR; } cs[] = {
        { { R0, 0.0 }, { 0.0, 1800.0 }, 1e9 },             // ellipse, all inside
        { { R0, 0.0 }, { 0.0, -1800.0 }, 1e9 },            // retrograde
        { { R0, 0.0 }, { 100.0, 2150.0 }, 3e6 },           // ellipse cut by maxR
        { { 0.0, R0 }, { -3000.0, 300.0 }, 2e7 },          // hyperbola
        { { 0.0, R0 }, { 0.0, 2181.0 }, 2e7 },             // ~parabola
        { { 0.0, R0 }, { 0.0, 1000.0 }, 2e7 },             // radial
    };
    int i, k;
    for (i = 0; i < (int)(sizeof(cs) / sizeof(cs[0])); i++) {
        Orbit o;
        int n, bad = 0, over = 0;
        double rmax = 0.0;
        orbit_from_state(&o, 0, MU, cs[i].r, cs[i].v, 0.0);
        n = orbit_sample(&o, pts, 256, cs[i].maxR);
        CHECK_MSG(n == 256, "case %d: n=%d", i, n);
        for (k = 0; k < n; k++) {
            double rr = v2d_len(pts[k]);
            if (o.p > 0.0) {
                double nu = (double)o.dir * (atan2(pts[k].y, pts[k].x) - o.argp);
                double want = o.p / (1.0 + o.e * cos(nu));
                if (!(fabs(rr - want) <= 1e-9 * want)) bad++;
            } else {
                // radial: on the line through the start point
                if (fabs(v2d_cross(pts[k], cs[i].r)) > 1e-6 * rr * R0) bad++;
            }
            if (rr > cs[i].maxR * (1.0 + 1e-9)) over++;
            if (rr > rmax) rmax = rr;
        }
        CHECK_MSG(bad == 0, "case %d: %d points off the conic", i, bad);
        CHECK_MSG(over == 0, "case %d: %d points beyond maxR", i, over);
        if (!(isfinite(o.ra) && o.ra <= cs[i].maxR))
            CHECK_MSG(fabs(rmax - cs[i].maxR) < 1e-6 * cs[i].maxR, "case %d: ends at %g not maxR", i, rmax);
        else
            CHECK_MSG(v2d_len(v2d_sub(pts[0], pts[n - 1])) < 1e-6 * o.ra, "case %d: ellipse not closed", i);
    }
    {
        Orbit o;
        orbit_from_state(&o, 0, MU, v2d(R0, 0.0), v2d(0.0, 1800.0), 0.0);
        CHECK(orbit_sample(&o, pts, 1, 1e9) == 0);
        CHECK(orbit_sample(&o, pts, 64, o.rp * 0.5) == 0);
    }
}

// Hohmann-like Earth -> Moon transfer; lead shifts the burn point (radians),
// ext moves the apoapsis beyond (+) or short of (-) the Moon's orbit (metres).
static void moon_transfer_ext(double r0, double lead, double ext, Orbit *o) {
    double rm = g_bodies[BODY_MOON].orbitRadius + ext, mu = g_bodies[BODY_EARTH].gm;
    double a = 0.5 * (r0 + rm), tof = SKY_PI * sqrt(a * a * a / mu);
    double nM = SKY_TAU / body_period(BODY_MOON);
    double moonArrive = g_bodies[BODY_MOON].phase0 + nM * tof;
    double th = moonArrive - SKY_PI + lead; // burn point is opposite the arrival point
    double vp = sqrt(mu * (2.0 / r0 - 1.0 / a));
    Vec2d r = v2d(r0 * cos(th), r0 * sin(th)), v = v2d(-vp * sin(th), vp * cos(th));
    orbit_from_state(o, BODY_EARTH, mu, r, v, 0.0);
}
static void moon_transfer(double r0, double lead, Orbit *o) { moon_transfer_ext(r0, lead, 0.0, o); }

TEST(orbit_encounter_moon) {
    Orbit o;
    int child = -1, hit;
    double te = -1.0, r0 = g_bodies[BODY_EARTH].radius + 100e3;
    double tof;
    moon_transfer(r0, 0.0, &o);
    tof = 0.5 * o.period;
    orbit__debug_gap_evals = 0;
    hit = orbit_find_encounter(&o, 0.0, tof * 1.5, &child, &te);
    printf("  Moon encounter: hit=%d child=%d tEnter=%.0f s (tof %.0f s), %d samples\n",
           hit, child, te, tof, orbit__debug_gap_evals);
    CHECK(hit == 1 && child == BODY_MOON);
    CHECK(te > 0.5 * tof && te < tof);
    CHECK_MSG(orbit__debug_gap_evals <= 600, "encounter search used %d samples", orbit__debug_gap_evals);
    {
        // at tEnter the craft is on the Moon's SOI boundary
        Vec2d r, m = v2d_sub(body_pos(BODY_MOON, te), body_pos(BODY_EARTH, te));
        orbit_state_at(&o, te, &r, 0);
        CHECK_NEAR(v2d_len(v2d_sub(r, m)), g_bodies[BODY_MOON].soi, 1.0);
    }
    // a transfer whose apoapsis falls short of the Moon's SOI finds nothing
    {
        double mu = g_bodies[BODY_EARTH].gm, ra = g_bodies[BODY_MOON].orbitRadius - 2.0 * g_bodies[BODY_MOON].soi;
        double a = 0.5 * (r0 + ra), vp = sqrt(mu * (2.0 / r0 - 1.0 / a));
        orbit_from_state(&o, BODY_EARTH, mu, v2d(r0, 0.0), v2d(0.0, vp), 0.0);
        orbit__debug_gap_evals = 0;
        CHECK(orbit_find_encounter(&o, 0.0, 10.0 * o.period, &child, &te) == 0);
        CHECK_MSG(orbit__debug_gap_evals <= 600, "miss search used %d samples", orbit__debug_gap_evals);
    }
    // badly timed transfer (Moon is elsewhere): no encounter on the first pass
    moon_transfer(r0, 1.2, &o);
    CHECK(orbit_find_encounter(&o, 0.0, 0.55 * o.period, &child, &te) == 0);
    // body without children never has encounters
    orbit_from_state(&o, BODY_MOON, g_bodies[BODY_MOON].gm, v2d(1e5, 0.0), v2d(0.0, 400.0), 0.0);
    CHECK(orbit_find_encounter(&o, 0.0, 1e6, &child, &te) == 0);
}

TEST(orbit_encounter_grazing) {
    // A long search window (coarse sample floor) must still catch a short SOI pass.
    Orbit o;
    int child = -1;
    double te = -1.0, r0 = g_bodies[BODY_EARTH].radius + 100e3;
    moon_transfer(r0, 0.06, &o); // arrive a little off, skim through the SOI
    orbit__debug_gap_evals = 0;
    CHECK(orbit_find_encounter(&o, 0.0, 40.0 * o.period, &child, &te) == 1 && child == BODY_MOON);
    CHECK_MSG(orbit__debug_gap_evals <= 700, "grazing search used %d samples", orbit__debug_gap_evals);
}

TEST(orbit_encounter_matches_brute) {
    // Long windows (coarse sample floor) and skimming passes: the found entry
    // time must equal a brute-force 5 s scan's first SOI entry.
    static const double cs[][3] = {{0.5, 0.0, 100.0}, {1.0, -0.9, 50.0}, {1.0, -0.5, 100.0}};
    double r0 = g_bodies[BODY_EARTH].radius + 100e3, soi = g_bodies[BODY_MOON].soi;
    int i;
    for (i = 0; i < 3; i++) {
        Orbit o;
        int child = -1, hit;
        double te = -1.0, t, tb = -1.0, tMax;
        moon_transfer_ext(r0, cs[i][0], cs[i][1] * soi, &o);
        tMax = cs[i][2] * o.period;
        hit = orbit_find_encounter(&o, 0.0, tMax, &child, &te);
        for (t = 0.0; t < tMax; t += 5.0) {
            Vec2d r, m = v2d_sub(body_pos(BODY_MOON, t), body_pos(BODY_EARTH, t));
            orbit_state_at(&o, t, &r, 0);
            if (v2d_len(v2d_sub(r, m)) <= soi) { tb = t; break; }
        }
        CHECK_MSG(tb > 0.0 && hit == 1 && child == BODY_MOON, "case %d: hit %d brute %g", i, hit, tb);
        CHECK_MSG(te <= tb && te > tb - 5.0, "case %d: search %g vs brute %g", i, te, tb);
    }
}

TEST(orbit_encounter_sun_planets) {
    // Earth -> Mars Hohmann from the Sun's frame finds Mars.
    double mu = g_bodies[BODY_SUN].gm, r1 = g_bodies[BODY_EARTH].orbitRadius, r2 = g_bodies[BODY_MARS].orbitRadius;
    double a = 0.5 * (r1 + r2), tof = SKY_PI * sqrt(a * a * a / mu), vp = sqrt(mu * (2.0 / r1 - 1.0 / a));
    // depart at ts = half an Earth year so Earth itself is far from the burn point
    double ts = 0.5 * body_period(BODY_EARTH);
    double th = g_bodies[BODY_MARS].phase0 + SKY_TAU / body_period(BODY_MARS) * (ts + tof) - SKY_PI;
    Orbit o;
    int child = -1;
    double te = -1.0;
    orbit_from_state(&o, BODY_SUN, mu, v2d(r1 * cos(th), r1 * sin(th)), v2d(-vp * sin(th), vp * cos(th)), ts);
    orbit__debug_gap_evals = 0;
    CHECK(orbit_find_encounter(&o, ts, ts + tof * 1.2, &child, &te) == 1);
    CHECK_MSG(child == BODY_MARS, "child %d", child);
    CHECK(te > ts + 0.8 * tof && te <= ts + tof * 1.01);
    printf("  Mars encounter: child=%d at %.0f s after departure (tof %.0f), %d samples\n",
           child, te - ts, tof, orbit__debug_gap_evals);
}
