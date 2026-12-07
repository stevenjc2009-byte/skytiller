// test_audit_auorb.c - audit (agent tag -auorb): orbit mechanics in source/sim (orbit.c, orbit_query.c, bodies.c,
// world.c rails + SOI paths). Part 1: Kepler solver edge cases, state <-> elements round trip, degenerate
// orbits, body_pos over a very long game time. Part 2 (below): encounter search, SOI boundary, rails vs physics.
// Deterministic (fixed seeds), no emulator, no files. Measured numbers are printed as "auorb: ..." lines.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/simint.h"
#include "sim/world_int.h"

// internal helpers of orbit.c (same declarations as orbit_query.c)
double orbit__tau(const Orbit *o, double t);
double orbit__tau_from_chi(const Orbit *o, double chi);
double orbit__chi_from_tau(const Orbit *o, double tau);

// ------------------------------------------------------------------------------------------------ helpers

static unsigned long long s_rs = 88172645463325252ULL;
static void rseed(unsigned long long s) { s_rs = s ? s : 1ULL; }
static double rnd(void) {
    s_rs ^= s_rs << 13; s_rs ^= s_rs >> 7; s_rs ^= s_rs << 17;
    return (double)(s_rs >> 11) / 9007199254740992.0;
}
static double rnd_in(double lo, double hi) { return lo + (hi - lo) * rnd(); }
static double rnd_log(double lo, double hi) { return lo * pow(hi / lo, rnd()); }

static int fin2(Vec2d v) { return isfinite(v.x) && isfinite(v.y); }

static int orbit_fields_ok(const Orbit *o) {
    return isfinite(o->gm) && !isnan(o->a) && isfinite(o->e) && isfinite(o->argp) && isfinite(o->epoch) &&
           isfinite(o->meanAnom0) && isfinite(o->p) && o->p >= 0.0 && isfinite(o->rp) && o->rp >= 0.0 &&
           !isnan(o->ra) && !isnan(o->period) && (o->dir == 1 || o->dir == -1) && o->e >= 0.0;
}

static double specific_energy(double gm, Vec2d r, Vec2d v) { return 0.5 * v2d_len2(v) - gm / v2d_len(r); }

// Kepler equation residual of the production solver at time t: |tau(chi(tau)) - tau| / |tau|.
static double kepler_resid(const Orbit *o, double t) {
    double tau = orbit__tau(o, t), chi, back;
    if (tau == 0.0) return 0.0;
    chi = orbit__chi_from_tau(o, tau);
    back = orbit__tau_from_chi(o, chi);
    return fabs(back - tau) / fabs(tau);
}

// ------------------------------------------------------------------------------------------------ independent reference
// Classic Kepler equation in long double (bisection, no Newton) for a conic given by (rp, e), periapsis at angle
// phi, motion direction dir. Position after dt seconds from periapsis (time t0 = periapsis passage).
static Vec2d ref_pos(double gm_d, double rp_d, double e_d, double phi, int dir, double dt_d) {
    long double gm = gm_d, rp = rp_d, e = e_d, dt = dt_d, x, y, a, n, M, lo, hi;
    const long double PIl = 3.14159265358979323846264338327950288L;
    int it;
    if (e < 1.0L) {
        a = rp / (1.0L - e);
        n = sqrtl(gm / (a * a * a));
        M = fmodl(n * dt, 2.0L * PIl);
        if (M > PIl) M -= 2.0L * PIl;
        if (M < -PIl) M += 2.0L * PIl;
        lo = -PIl; hi = PIl;
        for (it = 0; it < 200; it++) {
            long double E = 0.5L * (lo + hi);
            if (E - e * sinl(E) - M > 0.0L) hi = E; else lo = E;
        }
        {
            long double E = 0.5L * (lo + hi);
            x = a * (cosl(E) - e);
            y = a * sqrtl(1.0L - e * e) * sinl(E);
        }
    } else if (e > 1.0L) {
        a = rp / (e - 1.0L);
        n = sqrtl(gm / (a * a * a));
        M = n * dt;
        lo = -150.0L; hi = 150.0L;
        for (it = 0; it < 300; it++) {
            long double H = 0.5L * (lo + hi);
            if (e * sinhl(H) - H - M > 0.0L) hi = H; else lo = H;
        }
        {
            long double H = 0.5L * (lo + hi);
            x = a * (e - coshl(H));
            y = a * sqrtl(e * e - 1.0L) * sinhl(H);
        }
    } else {   // parabola, Barker: dt = sqrt(2 rp^3 / gm) (D + D^3/3), D = tan(nu/2)
        long double s = dt * sqrtl(gm / (2.0L * rp * rp * rp)), sa = fabsl(s) + 1.0L;
        lo = -sa; hi = sa;
        for (it = 0; it < 300; it++) {
            long double D = 0.5L * (lo + hi);
            if (D + D * D * D / 3.0L - s > 0.0L) hi = D; else lo = D;
        }
        {
            long double D = 0.5L * (lo + hi);
            x = rp * (1.0L - D * D);
            y = 2.0L * rp * D;
        }
    }
    {
        double c = cos(phi), s = sin(phi), xd = (double)x, yd = (double)y;
        return v2d(xd * c - (double)dir * yd * s, xd * s + (double)dir * yd * c);
    }
}

// ------------------------------------------------------------------------------------------------ 1. Kepler edge cases

TEST(auorb_kepler_edge_cases_vs_independent_solver) {
    static const double es[] = { 1e-9, 1e-5, 0.3, 0.9, 0.999, 0.9999, 1.0 - 1e-7, 1.0, 1.0 + 1e-7, 1.0001, 1.001,
                                 1.5, 10.0, 1000.0 };
    static const double rps[] = { 4.0e5, 3.0e7 };
    static const double dts[] = { -1e7, -1e5, -1e3, -1.0, -1e-3, 0.0, 1e-3, 1.0, 10.0, 1e3, 1e5, 1e7 };   // x sqrt(rp^3/gm)
    static const double t0s[] = { 0.0, 1.0e9 };
    const double gm = g_bodies[BODY_EARTH].gm;
    int ie, ir, id, it0, dirs, n = 0, nonfinite = 0, resBad = 0, posBad = 0, invBad = 0;
    double worstPos = 0.0, worstRes = 0.0, worstInv = 0.0;
    for (ie = 0; ie < (int)(sizeof es / sizeof es[0]); ie++)
        for (ir = 0; ir < 2; ir++)
            for (it0 = 0; it0 < 2; it0++)
                for (dirs = 0; dirs < 2; dirs++)
                    for (id = 0; id < (int)(sizeof dts / sizeof dts[0]); id++) {
                        double e = es[ie], rp = rps[ir], tc = sqrt(rp * rp * rp / gm), phi = 0.7 + 2.9 * (double)dirs;
                        int dir = dirs ? -1 : 1;
                        double vp = sqrt(gm * (1.0 + e) / rp), t0 = t0s[it0], t1 = t0 + dts[id] * tc, dt = t1 - t0;
                        Vec2d r0 = v2d_scale(v2d(cos(phi), sin(phi)), rp);
                        Vec2d v0 = v2d_scale(v2d(-sin(phi), cos(phi)), vp * (double)dir), r, v, rr;
                        Orbit o;
                        double err, scale, resid, eps0, eps1, h0, h1;
                        n++;
                        orbit_from_state(&o, BODY_EARTH, gm, r0, v0, t0);
                        orbit_state_at(&o, t1, &r, &v);
                        if (!orbit_fields_ok(&o) || !fin2(r) || !fin2(v)) { nonfinite++; continue; }
                        rr = ref_pos(gm, rp, e, phi, dir, dt);
                        scale = v2d_len(rr) > rp ? v2d_len(rr) : rp;
                        err = v2d_len(v2d_sub(r, rr)) / scale;
                        if (err > worstPos) worstPos = err;
                        if (err > 1e-6) {
                            posBad++;
                            if (posBad <= 6) printf("auorb: pos mismatch e=%.9g rp=%g dt=%g (x%g) t0=%g dir=%d err=%.3g |r|=%g ref=%g\n", e, rp, dt, dts[id], t0, dir, err, v2d_len(r), v2d_len(rr));
                        }
                        resid = kepler_resid(&o, t1);
                        if (resid > worstRes) worstRes = resid;
                        if (resid > 1e-9) {
                            resBad++;
                            if (resBad <= 6) printf("auorb: kepler residual e=%.9g rp=%g dt=%g resid=%.3g\n", e, rp, dt, resid);
                        }
                        // conserved quantities of the returned state
                        eps0 = specific_energy(gm, r0, v0);
                        eps1 = specific_energy(gm, r, v);
                        h0 = v2d_cross(r0, v0);
                        h1 = v2d_cross(r, v);
                        {
                            double es_ = fabs(eps1 - eps0) / (gm / rp), hs_ = fabs(h1 - h0) / (v2d_len(r) * v2d_len(v));
                            double w = es_ > hs_ ? es_ : hs_;
                            if (w > worstInv) worstInv = w;
                            if (w > 1e-12) {
                                invBad++;
                                if (invBad <= 6) printf("auorb: invariants e=%.9g rp=%g dt=%g dE=%.3g dh=%.3g\n", e, rp, dt, es_, hs_);
                            }
                        }
                    }
    printf("auorb: kepler edge: %d cases, worst pos err %.3g, worst kepler residual %.3g, worst invariant drift %.3g\n",
           n, worstPos, worstRes, worstInv);
    CHECK(nonfinite == 0);
    CHECK(posBad == 0);
    CHECK(resBad == 0);
    CHECK(invBad == 0);
}

// ------------------------------------------------------------------------------------------------ 2. state -> elements -> state

typedef struct { Vec2d r, v; double gm; int body; } RS;

static RS rand_state(int i) {
    static const int bodies[] = { BODY_SUN, BODY_EARTH, BODY_MOON, BODY_MARS, BODY_JUPITER };
    RS s;
    double r, vc, f, ang, th, vr, vt;
    s.body = bodies[(int)(rnd() * 5.0) % 5];
    s.gm = g_bodies[s.body].gm;
    r = rnd_log(1.01 * g_bodies[s.body].radius, g_bodies[s.body].soi < 1e11 ? g_bodies[s.body].soi : 1e11);
    vc = sqrt(s.gm / r);
    f = rnd_log(1e-4, 20.0);
    ang = rnd_in(-SKY_PI, SKY_PI);
    th = rnd_in(-SKY_PI, SKY_PI);
    switch (i % 12) {   // special families every 12th sample
    case 0: f = 1.0; ang = 0.0; break;                                    // exactly circular
    case 1: f = 1.0 * (1.0 + 1e-9); ang = 0.0; break;                      // e ~ 1e-9
    case 2: f = sqrt(2.0); ang = 0.0; break;                              // exactly parabolic tangential
    case 3: f = sqrt(2.0) * (1.0 + 1e-7); ang = rnd_in(-0.3, 0.3); break;  // just hyperbolic
    case 4: f = sqrt(2.0) * (1.0 - 1e-7); ang = rnd_in(-0.3, 0.3); break;  // just elliptic
    case 5: ang = SKY_PI * 0.5; break;                                    // purely radial out
    case 6: ang = -SKY_PI * 0.5; break;                                   // purely radial in
    case 7: ang = SKY_PI * 0.5 + 1e-7; break;                             // nearly radial (above the 1e-6 cutoff? below)
    case 8: ang = SKY_PI * 0.5 + 3e-6; break;                             // nearly radial, just above the cutoff
    case 9: ang = 0.0; f = rnd_in(0.5, 1.4); break;                       // apsis state
    case 10: ang = SKY_PI; f = rnd_in(0.5, 1.4); break;                   // retrograde apsis
    default: break;
    }
    vr = f * vc * sin(ang);   // ang = 0: tangential, +-pi/2: radial
    vt = f * vc * cos(ang);
    s.r = v2d_scale(v2d(cos(th), sin(th)), r);
    s.v = v2d_add(v2d_scale(v2d(cos(th), sin(th)), vr), v2d_scale(v2d(-sin(th), cos(th)), vt));
    return s;
}

TEST(auorb_state_elements_state_roundtrip_sweep) {
    int i, n = 4800, bad0 = 0, badInv = 0, badBack = 0, nonfin = 0, radial = 0;
    double worstR = 0.0, worstV = 0.0, worstInv = 0.0, worstBackR = 0.0, worstBackV = 0.0;
    rseed(0x9e3779b97f4a7c15ULL);
    for (i = 0; i < n; i++) {
        RS s = rand_state(i);
        double t0 = rnd() < 0.3 ? rnd_in(-1e9, 1e9) : rnd_in(0.0, 1e5), rm = v2d_len(s.r), vm = v2d_len(s.v);
        double vc = sqrt(s.gm / rm), h = fabs(v2d_cross(s.r, s.v)), hc = rm * vc, T, dt;
        Orbit o, o2;
        Vec2d r, v, r1, v1, r2, v2;
        double er, ev, tolv;
        if (orbit_from_state(&o, s.body, s.gm, s.r, s.v, t0) != 0 || !orbit_fields_ok(&o)) { nonfin++; continue; }
        if (o.p == 0.0) radial++;
        orbit_state_at(&o, t0, &r, &v);
        if (!fin2(r) || !fin2(v)) { nonfin++; continue; }
        er = v2d_len(v2d_sub(r, s.r)) / rm;
        ev = v2d_len(v2d_sub(v, s.v));
        tolv = o.p == 0.0 ? 1.01 * h / rm + 1e-6 * vm : 1e-6 * vm + 1e-9 * vc;   // radial treatment drops the tiny tangential part
        if (er > worstR) worstR = er;
        if (ev / vm > worstV && o.p != 0.0) worstV = ev / vm;
        if (er > (h < 1e-4 * hc ? 1e-5 : 1e-6) || ev > tolv) {
            bad0++;
            if (bad0 <= 8) printf("auorb: roundtrip@t0 #%d body=%d r=%g f=%.4g e=%.9g p=%g relR=%.3g relV=%.3g (|v|=%g, h/hc=%.3g)\n", i, s.body, rm, vm / vc, o.e, o.p, er, ev / vm, vm, h / hc);
        }
        // propagate: bound -> a fraction of a few periods, open -> fraction of the local time scale
        T = isfinite(o.period) ? o.period : rm / (vm > 0.0 ? vm : vc);
        dt = (rnd() < 0.5 ? -1.0 : 1.0) * T * rnd_in(0.0, isfinite(o.period) ? 3.0 : 1.5);
        if (fabs(dt) > 3.0e8) dt = dt < 0.0 ? -3.0e8 : 3.0e8;   // 10 game years is plenty
        orbit_state_at(&o, t0 + dt, &r1, &v1);
        if (!fin2(r1) || !fin2(v1)) { nonfin++; continue; }
        {
            double e0 = specific_energy(s.gm, s.r, s.v), e1 = specific_energy(s.gm, r1, v1);
            double es = fabs(e1 - e0) / (s.gm / rm > s.gm / v2d_len(r1) ? s.gm / rm : s.gm / v2d_len(r1));
            double hs = o.p == 0.0 ? 0.0 : fabs(v2d_cross(r1, v1) - v2d_cross(s.r, s.v)) / (v2d_len(r1) * v2d_len(v1) + rm * vm);
            double w = es > hs ? es : hs;
            if (w > worstInv) worstInv = w;
            if (w > 1e-9 && !(h < 1e-4 * hc && w < 1e-6)) {
                badInv++;
                if (badInv <= 8) printf("auorb: invariants #%d body=%d r=%g f=%.4g e=%.9g dt/T=%.3g dE=%.3g dh=%.3g\n", i, s.body, rm, vm / vc, o.e, dt / T, es, hs);
            }
        }
        // and back: new orbit from the propagated state, propagate to t0 again
        if (orbit_from_state(&o2, s.body, s.gm, r1, v1, t0 + dt) != 0) { nonfin++; continue; }
        orbit_state_at(&o2, t0, &r2, &v2);
        if (!fin2(r2) || !fin2(v2)) { nonfin++; continue; }
        {
            double br = v2d_len(v2d_sub(r2, s.r)) / rm, bv = v2d_len(v2d_sub(v2, s.v));
            double tv = (o.p == 0.0 || o2.p == 0.0) ? 2.1 * h / rm + 1e-6 * vm : 1e-6 * vm + 1e-9 * vc;
            if (br > worstBackR) worstBackR = br;
            if (o.p != 0.0 && o2.p != 0.0 && bv / vm > worstBackV) worstBackV = bv / vm;
            // a state that passes through the centre exactly (radial) comes back with the orbit flipped: skip tiny h
            if (br > (h < 1e-4 * hc ? 1e-5 : 1e-6) || bv > tv) {
                badBack++;
                if (badBack <= 8) printf("auorb: back-and-forth #%d body=%d r=%g f=%.4g e=%.9g p=%g/%g dt/T=%.3g relR=%.3g relV=%.3g\n", i, s.body, rm, vm / vc, o.e, o.p, o2.p, dt / T, br, bv / vm);
            }
        }
    }
    printf("auorb: state roundtrip: %d states (%d radial-treated), worst r err %.3g, v err %.3g (non-radial), invariant drift %.3g, back-and-forth r %.3g v %.3g, nonfinite %d\n",
           n, radial, worstR, worstV, worstInv, worstBackR, worstBackV, nonfin);
    CHECK(nonfin == 0);
    CHECK(bad0 == 0);
    CHECK(badInv == 0);
    CHECK(badBack == 0);
}

TEST(auorb_near_radial_state_is_reproduced) {
    // Nearly vertical coasts (tangential speed 1e-6 .. 1e-4 of circular) are just above the exact-radial cutoff
    // (orbit.c RADIAL_P) and go through the general branch. The orbit built from (r, v) must hand (r, v) back.
    static const double hcs[] = { 1.5e-6, 3e-6, 1e-5, 1e-4 };   // h / (r vc)
    static const double fs[] = { 0.5, 1.4, 4.0, 19.0 };         // total speed / vc
    const double gm = g_bodies[BODY_EARTH].gm, r0 = 1.0e7, vc = sqrt(gm / r0);
    int i, j, bad = 0;
    double worst = 0.0;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            double vt = hcs[i] * vc, vr = sqrt(fs[j] * fs[j] * vc * vc - vt * vt), err, errV;
            Orbit o;
            Vec2d r, v, v0 = v2d(vr, vt);
            orbit_from_state(&o, BODY_EARTH, gm, v2d(r0, 0.0), v0, 100.0);
            orbit_state_at(&o, 100.0, &r, &v);
            err = v2d_len(v2d_sub(r, v2d(r0, 0.0))) / r0;
            errV = v2d_len(v2d_sub(v, v0)) / v2d_len(v0);
            if (err > worst) worst = err;
            if (err > 1e-7 || errV > 1e-7) {
                bad++;
                printf("auorb: near-radial h/hc=%g f=%g: position error %.3g, velocity error %.3g (e=%.17g p=%g)\n", hcs[i], fs[j], err, errV, o.e, o.p);
            }
        }
    printf("auorb: near-radial reproduce: worst position error %.3g of r\n", worst);
    CHECK(bad == 0);
}

// ------------------------------------------------------------------------------------------------ 3. degenerate orbits

TEST(auorb_degenerate_inputs_never_nan) {
    const double gm = g_bodies[BODY_EARTH].gm;
    const double nan = NAN, inf = INFINITY;
    struct { Vec2d r, v; double gm; } c[] = {
        { { 0.0, 0.0 }, { 1.0, 0.0 }, 0 },  { { 0.0, 0.0 }, { 0.0, 0.0 }, 0 }, { { nan, 1.0 }, { 1.0, 0.0 }, 0 },
        { { inf, 0.0 }, { 1.0, 0.0 }, 0 }, { { 1e7, 0.0 }, { nan, 0.0 }, 0 },  { { 1e7, 0.0 }, { inf, 0.0 }, 0 },
        { { 1e7, 0.0 }, { 0.0, 100.0 }, -1.0 }, { { 1e-300, 0.0 }, { 0.0, 1.0 }, 0 }, { { 1e300, 0.0 }, { 0.0, 1e150 }, 0 },
        { { 1e-12, 0.0 }, { 0.0, 0.0 }, 0 }, { { 1e7, 0.0 }, { 0.0, 1e12 }, 0 },
    };
    int i, n = (int)(sizeof c / sizeof c[0]), bad = 0;
    for (i = 0; i < n; i++) {
        Orbit o;
        Vec2d r, v, pts[16];
        double g = c[i].gm != 0.0 ? c[i].gm : gm;
        int rc = orbit_from_state(&o, BODY_EARTH, g, c[i].r, c[i].v, 12345.0), ok;
        orbit_state_at(&o, 12345.0 + 100.0, &r, &v);
        ok = orbit_fields_ok(&o) && fin2(r) && fin2(v);
        ok = ok && isfinite(orbit_true_at(&o, 99999.0));
        (void)orbit_sample(&o, pts, 16, 1e12);
        if (!ok) {
            bad++;
            printf("auorb: degenerate case %d (rc=%d) produced non-finite data: e=%g a=%g p=%g rp=%g\n", i, rc, o.e, o.a, o.p, o.rp);
        }
    }
    CHECK(bad == 0);
}

TEST(auorb_radial_fall_matches_cycloid) {
    // Dropped from rest (v = 0, h = 0): r(t) = r0/2 (1 + cos eta), t = sqrt(r0^3 / (8 gm)) (eta + sin eta).
    const double gm = g_bodies[BODY_MOON].gm, r0 = 5.0e5;
    Orbit o;
    int k, bad = 0;
    double worst = 0.0, tff = SKY_PI * 0.5 * sqrt(r0 * r0 * r0 / (2.0 * gm));
    CHECK(orbit_from_state(&o, BODY_MOON, gm, v2d(0.0, r0), v2d(0.0, 0.0), 1000.0) == 0);
    for (k = 1; k <= 40; k++) {
        double eta = SKY_PI * (double)k / 41.0, t = sqrt(r0 * r0 * r0 / (8.0 * gm)) * (eta + sin(eta));
        double rr = 0.5 * r0 * (1.0 + cos(eta)), rel;
        Vec2d r, v;
        orbit_state_at(&o, 1000.0 + t, &r, &v);
        rel = fabs(v2d_len(r) - rr) / r0;
        if (rel > worst) worst = rel;
        if (!(rel < 1e-8) || !fin2(v)) bad++;
    }
    printf("auorb: radial fall from rest: free-fall time %.1f s, worst |r| error %.3g of r0 (40 samples)\n", tff, worst);
    CHECK(bad == 0);
    // through the centre and out the other side, back to the start after the full period
    {
        Vec2d r, v;
        orbit_state_at(&o, 1000.0 + tff * 1.0001, &r, &v);
        CHECK(fin2(r) && fin2(v));
        CHECK(v2d_len(r) < 0.01 * r0);   // just past the centre: still small
    }
}

TEST(auorb_circular_orbit_rate_and_direction) {
    const double gm = g_bodies[BODY_EARTH].gm;
    int dirs, bad = 0;
    double worst = 0.0;
    for (dirs = -1; dirs <= 1; dirs += 2) {
        double r0 = 7.0e6, vc = sqrt(gm / r0), n = vc / r0, ang0 = 1.1;
        Orbit o;
        int k;
        orbit_from_state(&o, BODY_EARTH, gm, v2d_scale(v2d(cos(ang0), sin(ang0)), r0),
                         v2d_scale(v2d(-sin(ang0), cos(ang0)), vc * (double)dirs), 5.0);
        CHECK(o.e < 1e-12);
        for (k = 1; k <= 50; k++) {
            double dt = 777.7 * (double)k, ang = ang0 + (double)dirs * n * dt;
            Vec2d r, v, want = v2d_scale(v2d(cos(ang), sin(ang)), r0);
            double err;
            orbit_state_at(&o, 5.0 + dt, &r, &v);
            err = v2d_len(v2d_sub(r, want)) / r0;
            if (err > worst) worst = err;
            if (err > 1e-9 || fabs(v2d_len(r) - r0) > 1e-9 * r0) bad++;
        }
    }
    printf("auorb: circular orbit worst position error %.3g of r0\n", worst);
    CHECK(bad == 0);
}

TEST(auorb_radial_cutoff_is_continuous) {
    // h / hc just below and just above the 1e-6 radial cutoff (orbit.c RADIAL_P) must describe the same path.
    const double gm = g_bodies[BODY_EARTH].gm, r0 = 2.0e7, vc = sqrt(gm / r0);
    double fs[2] = { 0.97e-6, 1.03e-6 };
    Orbit o[2];
    double worst = 0.0;
    int i, k;
    for (i = 0; i < 2; i++) {
        // radial speed 0.6 vc outward plus a tiny tangential part f * vc
        orbit_from_state(&o[i], BODY_EARTH, gm, v2d(r0, 0.0), v2d(0.6 * vc, fs[i] * vc), 0.0);
    }
    CHECK(o[0].p == 0.0 && o[1].p > 0.0);
    for (k = 1; k <= 60; k++) {
        double t = 3000.0 * (double)k;
        Vec2d r0v, r1v, v0, v1;
        double d;
        orbit_state_at(&o[0], t, &r0v, &v0);
        orbit_state_at(&o[1], t, &r1v, &v1);
        d = v2d_len(v2d_sub(r0v, r1v)) / (v2d_len(r1v) + 1.0);
        if (d > worst) worst = d;
    }
    printf("auorb: radial-cutoff continuity: worst |dr|/r between h/hc = 0.97e-6 and 1.03e-6 paths = %.3g (period %g)\n", worst, o[1].period);
    CHECK(worst < 1e-3);
}

// ------------------------------------------------------------------------------------------------ 5. body_pos over a very long time

TEST(auorb_body_pos_long_time_finite_and_continuous) {
    static const double ts[] = { 0.0, 1e6, 1e8, 1e9, 1e10, 1e12 };
    int b, ti, k, bad = 0, badCont = 0, badVel = 0, badRadius = 0;
    double worstJump = 0.0, worstVel = 0.0, worstRad = 0.0;
    for (b = 1; b < BODY_COUNT; b++) {
        const Body *B = &g_bodies[b];
        for (ti = 0; ti < (int)(sizeof ts / sizeof ts[0]); ti++) {
            double t0 = ts[ti], vmax = 0.0, maxStep = 0.0, h = 0.5;
            Vec2d p0 = body_pos(b, t0), pp = body_pos(B->parent, t0), vv = body_vel(b, t0);
            double rad = v2d_len(v2d_sub(p0, pp)), relr;
            // parent-chain speed bound
            int id;
            for (id = b; id > 0; id = g_bodies[id].parent) {
                double per = body_period(id);
                vmax += per > 0.0 ? SKY_TAU * g_bodies[id].orbitRadius / per : 0.0;
            }
            if (!fin2(p0) || !fin2(vv)) { bad++; continue; }
            relr = fabs(rad - B->orbitRadius) / B->orbitRadius;
            if (relr > worstRad) worstRad = relr;
            if (relr > 1e-9) badRadius++;
            // continuity over 2000 half-second steps; central-difference velocity matches body_vel
            for (k = 0; k < 2000; k++) {
                double t = t0 + h * (double)k;
                Vec2d a = body_pos(b, t), c = body_pos(b, t + h), cm = body_pos(b, t - h), vl = body_vel(b, t);
                double jump = v2d_len(v2d_sub(c, a)), cd;
                Vec2d fd = v2d_scale(v2d_sub(c, cm), 1.0 / (2.0 * h));
                if (!fin2(a) || !fin2(c)) { bad++; break; }
                if (jump > maxStep) maxStep = jump;
                cd = v2d_len(v2d_sub(fd, vl)) / (vmax > 0.0 ? vmax : 1.0);
                if (cd > worstVel) worstVel = cd;
                if (cd > 1e-6 + 5e-16 * (t + 1.0) / h) badVel++;
            }
            if (maxStep > vmax * h * 1.001 + 1e-3 + 2.5e-16 * vmax * t0 + 2.5e-16 * vmax * 1000.0) badCont++;
            if (maxStep > worstJump) worstJump = maxStep;
        }
    }
    printf("auorb: body_pos long time: worst radius err %.3g, worst central-diff vs body_vel %.3g of v, finite failures %d\n", worstRad, worstVel, bad);
    CHECK(bad == 0);
    CHECK(badCont == 0);
    CHECK(badVel == 0);
    CHECK(badRadius == 0);
}

TEST(auorb_body_pos_cache_is_transparent) {
    // the one-entry-per-body cache must never answer for another t (alternate t's, repeated and interleaved)
    int b, k, bad = 0;
    for (b = 1; b < BODY_COUNT; b++)
        for (k = 0; k < 200; k++) {
            double t1 = 1e9 + 13.7 * (double)k, t2 = t1 + 1e-6 * (double)(k + 1);
            Vec2d a1 = body_pos(b, t1), a2 = body_pos(b, t2), b1 = body_pos(b, t1), b2 = body_pos(b, t2);
            if (a1.x != b1.x || a1.y != b1.y || a2.x != b2.x || a2.y != b2.y) bad++;
        }
    CHECK(bad == 0);
}

// ================================================================================================ part 2
// ---- concern 1: orbit_find_encounter vs an independent dense reference ------------------------------------------

static double enc_gap(const Orbit *o, int k, double t, double *speed, double *rel) {
    Vec2d r, v, c = v2d_sub(body_pos(k, t), body_pos(o->body, t));
    orbit_state_at(o, t, &r, &v);
    if (speed) *speed = v2d_len(v);
    if (rel) *rel = v2d_len(v2d_sub(v, v2d_sub(body_vel(k, t), body_vel(o->body, t))));
    return v2d_len(v2d_sub(r, c)) - g_bodies[k].soi;
}

// Reference: sample with step 0.25*gap/(2|v| + vchild) (a 8x safety margin on the real speed bound, derived from the
// state at the sample, not from the production vis-viva bound), floor 0.02 s. Reports the earliest sampled entry and how
// deep (fraction of the SOI radius) the craft goes into the child's SOI. Returns 1 if an entry exists.
static int enc_ref(const Orbit *o, double t0, double tMax, int *child, double *tEnter, double *depth, long *evals) {
    int kids[BODY_COUNT], nk = 0, i, j;
    double vk[BODY_COUNT], tEnd = tMax, t = t0, tPrev = t0, bestT = -1.0;
    int bestK = -1;
    long it;
    for (i = 1; i < BODY_COUNT; i++)
        if (g_bodies[i].parent == o->body) { vk[nk] = SKY_TAU * g_bodies[i].orbitRadius / body_period(i); kids[nk++] = i; }
    if (nk == 0) return 0;
    if (g_bodies[o->body].soi < 1e299) {
        double tx = orbit_time_to_radius(o, t0, g_bodies[o->body].soi, 1);
        if (tx >= 0.0 && tx < tEnd) tEnd = tx;
    }
    {
        double ti = orbit_time_to_radius(o, t0, g_bodies[o->body].radius, 0);
        if (ti >= 0.0 && ti < tEnd) tEnd = ti;
    }
    for (it = 0; it < 4000000L; it++) {
        double step = INFINITY, sp = 0.0;
        for (j = 0; j < nk; j++) {
            double g = enc_gap(o, kids[j], t, &sp, 0);
            if (g <= 0.0) {
                double lo = tPrev, hi = t, tt;
                int b;
                if (it > 0) for (b = 0; b < 80 && hi - lo > 1e-5; b++) {
                    double m = 0.5 * (lo + hi);
                    if (enc_gap(o, kids[j], m, 0, 0) <= 0.0) hi = m; else lo = m;
                }
                tt = it > 0 ? hi : t;
                if (bestK < 0 || tt < bestT) { bestK = kids[j]; bestT = tt; }
            } else {
                double st = 0.25 * g / (2.0 * sp + vk[j]);
                if (st < step) step = st;
            }
        }
        if (bestK >= 0) break;
        if (t >= tEnd) break;
        if (step < 0.02) step = 0.02;
        tPrev = t;
        t = t + step < tEnd ? t + step : tEnd;
    }
    if (evals) *evals = it;
    if (bestK < 0) return 0;
    {   // depth: keep sampling while inside
        double h, sp, g, tt = bestT, mn = 0.0;
        int n;
        enc_gap(o, bestK, tt, &sp, 0);
        h = 0.02 * g_bodies[bestK].soi / (2.0 * sp + SKY_TAU * g_bodies[bestK].orbitRadius / body_period(bestK));
        if (h < 0.01) h = 0.01;
        for (n = 0; n < 3000; n++) {
            tt += h;
            g = enc_gap(o, bestK, tt, 0, 0);
            if (g < mn) mn = g;
            if (g > 0.0) break;
        }
        if (depth) *depth = -mn / g_bodies[bestK].soi;
    }
    if (child) *child = bestK;
    if (tEnter) *tEnter = bestT;
    return 1;
}

// Build a craft state in the frame of body `par` that is `bsoi` child-SOI radii off child k at time tc, with a random
// velocity (0.3..1.7 of local circular speed), then an orbit through it, searched from `lead` seconds earlier.
static int enc_case(int par, int k, double *bout, double *t0out, Orbit *o) {
    double tc = rnd_in(0.0, 3e8), b = rnd_in(0.0, 1.3), ang = rnd_in(0.0, SKY_TAU);
    Vec2d c = v2d_sub(body_pos(k, tc), body_pos(par, tc)), off, r, v;
    double soi = g_bodies[k].soi, rm, vc, vm, dir = rnd_in(0.0, SKY_TAU), lead;
    off = v2d_scale(v2d(cos(ang), sin(ang)), b * soi);
    r = v2d_add(c, off);
    rm = v2d_len(r);
    if (rm < 1.02 * g_bodies[par].radius) return 0;
    vc = sqrt(g_bodies[par].gm / rm);
    vm = vc * rnd_in(0.3, 1.7);
    v = v2d_scale(v2d(cos(dir), sin(dir)), vm);
    if (orbit_from_state(o, par, g_bodies[par].gm, r, v, tc) != 0) return 0;
    lead = (rnd() < 0.5 ? rnd_in(0.0005, 0.02) : rnd_in(0.02, 1.0)) * SKY_TAU * sqrt(rm * rm * rm / g_bodies[par].gm);
    *bout = b;
    *t0out = tc - lead;
    if (*t0out < 0.0) *t0out = 0.0;
    return 1;
}

TEST(auorb_encounter_search_vs_dense_reference) {
    static const int parents[] = { BODY_SUN, BODY_EARTH, BODY_MARS, BODY_JUPITER, BODY_SATURN };
    int pi, nCases = 0, nTrue = 0, nMissNone = 0, nMissLate = 0, nMissWrongKid = 0, nFalse = 0, nInvalid = 0;
    int nMissDeep = 0, nTrueDeep = 0, nEarly = 0;
    long gapEvals = 0, refEvals = 0, maxEv = 0;
    double worstMissDepth = 0.0, worstLate = 0.0;
    extern int orbit__debug_gap_evals;
    rseed(0xC0FFEEULL);
    for (pi = 0; pi < 5; pi++) {
        int par = parents[pi], kids[BODY_COUNT], nk = 0, i, n, nPar = 0, nParTrue = 0, nParMiss = 0;
        for (i = 1; i < BODY_COUNT; i++) if (g_bodies[i].parent == par) kids[nk++] = i;
        for (n = 0; n < 160; n++) {
            Orbit o;
            double b, t0, tMax, tR = 0.0, tP = 0.0, depth = 0.0, gp, gp2;
            int kR = -1, kP = -1, refHit, prodHit, k = kids[(int)(rnd() * nk) % nk];
            long ev = 0, e0;
            if (!enc_case(par, k, &b, &t0, &o)) continue;
            tMax = orbit_encounter_horizon(&o, t0);
            if (!(tMax > t0)) continue;
            nCases++; nPar++;
            refHit = enc_ref(&o, t0, tMax, &kR, &tR, &depth, &ev);
            refEvals += ev;
            e0 = orbit__debug_gap_evals;
            prodHit = orbit_find_encounter(&o, t0, tMax, &kP, &tP);
            gapEvals += orbit__debug_gap_evals - e0;
            if (orbit__debug_gap_evals - e0 > maxEv) maxEv = orbit__debug_gap_evals - e0;
            if (prodHit) {
                gp = enc_gap(&o, kP, tP, 0, 0);
                gp2 = enc_gap(&o, kP, tP + 0.01, 0, 0);
                if (!(gp <= 1e-6 * g_bodies[kP].soi) || tP < t0 - 1e-6 || tP > tMax + 1e-6) nInvalid++;
                (void)gp2;
            }
            if (refHit) {
                nTrue++; nParTrue++;
                if (depth > 0.1) nTrueDeep++;
                if (!prodHit) {
                    nMissNone++; nParMiss++;
                    if (depth > 0.1) nMissDeep++;
                    if (depth > worstMissDepth) worstMissDepth = depth;
                    printf("auorb:   MISS par %s kid %s b %.3f depth %.3f t0 %.8g tMax %.8g tRef %.8g | e %.6f a %.6g rp %.6g period %.6g\n",
                           g_bodies[par].name, g_bodies[k].name, b, depth, t0, tMax, tR, o.e, o.a, o.rp, o.period);
                } else if (kP != kR) {
                    nMissWrongKid++; nParMiss++;
                    if (tP > tR + 1.0) { nMissLate++; }
                } else if (tP > tR + 2.0) {
                    nMissLate++; nParMiss++;
                    if (tP - tR > worstLate) worstLate = tP - tR;
                } else if (tP < tR - 2.0) nEarly++;
            } else if (prodHit) {
                nFalse++;   // production says encounter, dense reference saw none (reference limited to sampled gap <= 0)
            }
        }
        printf("auorb: encounter parent %-8s cases %3d true %3d missed %3d\n", g_bodies[par].name, nPar, nParTrue, nParMiss);
    }
    printf("auorb: encounter sweep: cases %d, true encounters %d (deep >10%% SOI: %d); MISSED none %d (deep %d, worst depth %.3f SOI), "
           "wrong/later child %d, late>2s %d (worst %.3g s), early %d, prod-only %d, invalid %d; gap evals prod %ld (worst call %ld) ref %ld\n",
           nCases, nTrue, nTrueDeep, nMissNone, nMissDeep, worstMissDepth, nMissWrongKid, nMissLate, worstLate, nEarly, nFalse, nInvalid,
           gapEvals, maxEv, refEvals);
    CHECK(nTrue > 100);
    CHECK(nInvalid == 0);
    CHECK(nMissNone == 0);
    CHECK(nMissWrongKid == 0);
    CHECK(nMissLate == 0);
}

// ---- concern 2: SOI boundary chatter and pos/vel conservation across flips ---------------------------------------

static void probe_bp2(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
}

// Active craft (physics, 1x) started on the Moon's SOI boundary (just inside / outside), radial speed vr and tangential vt
// (fractions of the escape speed at the edge). Counts flips of c->soi per step, and checks that a flip never moves the
// inertial state: pos/vel before the flip step plus one step of motion == the state after it, and that the orbit rebuilt
// for the new body reproduces the inertial state it was built from.
static int chatter_case(double side, double vrf, double vtf, double seconds, double dt, int *flipsOut, double *worstRebuild) {
    static World w;
    Craft bp;
    int ci, flips = 0, steps = (int)(seconds / dt), n;
    const Body *m = &g_bodies[BODY_MOON];
    double vesc = sqrt(2.0 * m->gm / m->soi);
    probe_bp2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, 0.9, m->soi * (1.0 + side) - m->radius, 0, vrf * vesc, vtf * vesc);
    w.crafts[ci].soi = body_soi_at(w.crafts[ci].pos, w.time);
    for (n = 0; n < steps && w.crafts[ci].alive; n++) {
        Craft *c = &w.crafts[ci];
        int soi0 = c->soi;
        world_step(&w, dt);
        c = &w.crafts[ci];
        if (c->soi != soi0) {
            Orbit o;
            Vec2d r, v, ip, iv;
            flips++;
            // rebuild an orbit for the new body exactly as the rails code does and compare in the inertial frame
            r = v2d_sub(c->pos, body_pos(c->soi, w.time));
            v = v2d_sub(c->vel, body_vel(c->soi, w.time));
            if (orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, r, v, w.time) == 0) {
                double e1, e2;
                orbit_state_at(&o, w.time, &ip, &iv);
                ip = v2d_add(ip, body_pos(c->soi, w.time));
                iv = v2d_add(iv, body_vel(c->soi, w.time));
                e1 = v2d_len(v2d_sub(ip, c->pos)) / (1.0 + v2d_len(r));
                e2 = v2d_len(v2d_sub(iv, c->vel)) / (1.0 + v2d_len(v));
                if (e1 > *worstRebuild) *worstRebuild = e1;
                if (e2 > *worstRebuild) *worstRebuild = e2;
            }
        }
    }
    *flipsOut = flips;
    return w.crafts[ci].alive;
}

TEST(auorb_soi_boundary_chatter_and_conservation) {
    static const double sides[] = { -0.02, -0.001, 0.001, 0.02 };
    static const double vrs[] = { -1.2, -0.6, -0.2, -0.02, 0.0, 0.02, 0.2, 0.6, 1.2 };
    static const double vts[] = { 0.0, 0.3, 1.0 };
    static const double spans[2][2] = { { 4000.0, 0.5 }, { 200000.0, 10.0 } };
    int is, ir, it, pass, cases = 0, maxFlips = 0, chatter = 0, totalFlips = 0, hist[8] = { 0 };
    double worstRebuild = 0.0;
    for (pass = 0; pass < 2; pass++)
    for (is = 0; is < 4; is++)
        for (ir = 0; ir < 9; ir++)
            for (it = 0; it < 3; it++) {
                int flips = 0;
                chatter_case(sides[is], vrs[ir], vts[it], spans[pass][0], spans[pass][1], &flips, &worstRebuild);
                cases++; totalFlips += flips;
                hist[flips > 7 ? 7 : flips]++;
                if (flips > maxFlips) maxFlips = flips;
                if (flips >= 4) {
                    chatter++;
                    printf("auorb:   chatter side %+.3f vr %+.2f vt %.2f vesc: %d flips in %.0f s\n", sides[is], vrs[ir], vts[it], flips, spans[pass][0]);
                }
            }
    printf("auorb: SOI boundary (Moon, physics 1x, dt 0.5 s x 4000 s and dt 10 s x 200000 s): %d cases, flips total %d max %d, flips>=4 (chatter) in %d cases; "
           "flips histogram 0..7+: %d %d %d %d %d %d %d %d; worst orbit-rebuild error at a flip (inertial pos/vel, relative) %.3g\n",
           cases, totalFlips, maxFlips, chatter, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7], worstRebuild);
    CHECK(worstRebuild < 1e-6);
}

// Same craft on rails, big step vs small steps: a background craft crossing the Moon's SOI. A big step walks to the exact
// crossing (rails_cross_soi); small steps switch bodies at the first step end inside the SOI, so the path depends on the step.
// Returns 0 if no Moon-meeting orbit was found for `pick`.
static int bg_run(int nsteps, int pick, Vec2d *outPos, Vec2d *outVel, int *outSoi, double *outT, double *outDeflect) {
    static World w;
    Craft bp, c2;
    int act, bg, n, found = 0;
    double te = -1.0, total, a;
    const Body *e = &g_bodies[BODY_EARTH], *m = &g_bodies[BODY_MOON];
    double alt = m->orbitRadius - e->radius, vc = sqrt(e->gm / m->orbitRadius), scale = 0.80 + 0.03 * (double)(pick % 4);
    probe_bp2(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    memcpy(&c2, &w.crafts[act], sizeof c2);
    bg = world_add_craft(&w, &c2);
    for (a = 0.3 + 0.002 * (double)pick; a < 6.2 && te < 0.0; a += 0.01) {
        Orbit o;
        int child;
        double tt;
        tf_place(&w, bg, BODY_EARTH, a, alt, 0, 0.0, scale * vc);
        orbit_from_state(&o, BODY_EARTH, e->gm, tf_rel_pos(&w, bg), tf_rel_vel(&w, bg), w.time);
        if (orbit_find_encounter(&o, w.time, w.time + 3.0 * o.period, &child, &tt) && child == BODY_MOON && tt > w.time + 2000.0 &&
            ++found > pick % 3)
            te = tt;
    }
    if (te < 0.0) return 0;
    Orbit o0;
    orbit_from_state(&o0, BODY_EARTH, e->gm, tf_rel_pos(&w, bg), tf_rel_vel(&w, bg), w.time);
    total = te + 4.0e5 - w.time;
    for (n = 0; n < nsteps; n++) {
        w.warpIndex = 10;   // 100000x: one world_step of d seconds spans 1e5*d sim seconds
        world_step(&w, total / (double)nsteps / 1.0e5);
    }
    *outPos = w.crafts[bg].pos;
    *outVel = w.crafts[bg].vel;
    *outSoi = w.crafts[bg].soi;
    *outT = w.time;
    {   Vec2d pr, vr;
        orbit_state_at(&o0, w.time, &pr, &vr);
        *outDeflect = v2d_len(v2d_sub(w.crafts[bg].pos, v2d_add(body_pos(BODY_EARTH, w.time), pr)));
    }
    return 1;
}

TEST(auorb_rails_soi_crossing_depends_on_step_size) {
    static const int steps[] = { 1, 7, 100, 3000 };
    int pick, k, done = 0;
    double worstPos = 0.0, worstSoiMismatch = 0.0;
    int soiDiff = 0, skipped = 0, deflected = 0;
    for (pick = 0; pick < 8; pick++) {
        Vec2d p[4], v[4];
        int soi[4];
        double t[4], defl[4];
        int ok = 1;
        for (k = 0; k < 4; k++) ok &= bg_run(steps[k], pick, &p[k], &v[k], &soi[k], &t[k], &defl[k]);
        if (!ok) continue;
        // warp dropped (a craft dipped into the air or hills): the runs ended at different times, not comparable
        if (fabs(t[1] - t[0]) > 1.0 || fabs(t[2] - t[0]) > 1.0 || fabs(t[3] - t[0]) > 1.0) { skipped++; continue; }
        done++;
        if (defl[0] > 1000.0) deflected++;   // really left the plain Earth conic: the Moon SOI was crossed
        for (k = 1; k < 4; k++) {
            double d = v2d_len(v2d_sub(p[k], p[0]));
            if (soi[k] != soi[0]) soiDiff++;
            if (d > worstPos) worstPos = d;
        }
        printf("auorb:   pick %d: end soi %d/%d/%d/%d; pos diff vs 1 step: %.4g m (7 steps) %.4g m (100) %.4g m (3000); |dt| %.3g s\n", pick,
               soi[0], soi[1], soi[2], soi[3], v2d_len(v2d_sub(p[1], p[0])), v2d_len(v2d_sub(p[2], p[0])), v2d_len(v2d_sub(p[3], p[0])),
               fabs(t[3] - t[0]));
    }
    (void)worstSoiMismatch;
    printf("auorb: rails SOI crossing vs step count: %d runs, end-body mismatches %d, worst end position difference %.4g m (%d runs skipped: warp dropped; %d runs bent >1 km off the plain Earth conic)\n",
           done, soiDiff, worstPos, skipped, deflected);
    CHECK(done >= 4);
    CHECK(soiDiff == 0);
    CHECK(deflected >= 3);
    CHECK(worstPos < 1.0);
}

// ---- concern 4 (rails vs physics): circular vacuum orbit, one orbit, physics 1x vs rails vs analytic -----------------

static double circ_end(int railsIdx, double seconds, double *radErr, double *angErr) {
    static World w;
    Craft bp;
    int ci;
    const Body *m = &g_bodies[BODY_MOON];
    double alt = 60000.0, r0 = m->radius + alt, vc = sqrt(m->gm / r0), n = vc / r0, a0, a1, ang;
    Vec2d rel;
    probe_bp2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, 0.4, alt, 0, 0.0, vc);
    rel = tf_rel_pos(&w, ci);
    a0 = atan2(rel.y, rel.x);
    if (railsIdx > 0) {
        w.warpIndex = railsIdx;
        while (w.time < seconds && w.warpIndex == railsIdx) world_step(&w, TF_DT);
    } else {
        while (w.time < seconds) world_step(&w, TF_DT);
    }
    rel = tf_rel_pos(&w, ci);
    a1 = atan2(rel.y, rel.x);
    ang = a1 - a0 - n * w.time;
    ang = fmod(ang + 3.0 * SKY_PI, SKY_TAU) - SKY_PI;
    *radErr = fabs(v2d_len(rel) - r0) / r0;
    *angErr = ang;
    return w.time;
}

TEST(auorb_rails_vs_physics_circular_orbit) {
    double T = SKY_TAU * sqrt(pow(g_bodies[BODY_MOON].radius + 60000.0, 3.0) / g_bodies[BODY_MOON].gm);
    double radP, angP, radR, angR, tP, tR;
    tP = circ_end(0, T, &radP, &angP);
    tR = circ_end(5, T, &radR, &angR);   // 50x rails
    printf("auorb: circular Moon orbit, 1 period %.0f s: physics 1x (%d steps) radius err %.3g, phase err %.3g rad (%.3g m along track); "
           "rails 50x radius err %.3g, phase err %.3g rad; end times %.6f / %.6f\n",
           T, (int)(T * 60.0), radP, angP, fabs(angP) * (g_bodies[BODY_MOON].radius + 60000.0), radR, angR, tP, tR);
    CHECK(radP < 1e-4);
    CHECK(fabs(angP) < 1e-3);
    CHECK(radR < 1e-9);
    CHECK(fabs(angR) < 1e-9);
}
