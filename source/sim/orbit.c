// orbit.c - 2D Kepler orbits in double precision, universal-variable form.
//
// Every conic is propagated from its periapsis with the universal anomaly chi
// and Stumpff functions C(z), S(z), z = alpha * chi^2, alpha = 1/a = (1-e^2)/p:
//   sqrt(mu) * tau = e * chi^3 * S(z) + rp * chi       (tau = time since periapsis)
//   r  = rp + e * chi^2 * C(z)
//   x  = rp - chi^2 * C(z)               (perifocal, along periapsis direction P)
//   y  = sqrt(p) * chi * (1 - z S(z))    (along Q = dir * perp(P), direction of motion)
// This has no singularity at e = 1 (parabola: alpha = 0) and also covers radial
// trajectories (h = 0: p = 0, rp = 0, e = 1, P points away from the craft).
// The Kepler equation is monotonic in chi (dF/dchi = r > 0), so it is solved by
// Newton's method safeguarded with a bisection bracket: it always converges.
//
// Time bookkeeping: normally epoch = t and meanAnom0 = n * tau0 (classic mean
// anomaly). In the near-parabolic band |1 - e| < 1e-6 (incl. radial), the mean
// motion is ill-conditioned, so instead meanAnom0 = 0 and epoch = periapsis time.
#include <math.h>
#include <string.h>
#include "orbit.h"

#define PARAB_BAND 1e-6   // |1-e| below this: periapsis-time bookkeeping
#define RADIAL_P 1e-12    // p < RADIAL_P * r: treat as exactly radial
#define H_MAX 200.0       // cap on hyperbolic anomaly (cosh(200) ~ 4e86): no overflow

// Internal helpers shared with orbit_query.c (no header: declared there too).
double orbit__alpha(const Orbit *o);
double orbit__tau(const Orbit *o, double t);
double orbit__tau_from_chi(const Orbit *o, double chi);
double orbit__chi_from_tau(const Orbit *o, double tau);
double orbit__series_sa(double x);
void orbit__perifocal(const Orbit *o, double chi, double *x, double *y, double *vx, double *vy);
Vec2d orbit__to_frame(const Orbit *o, double x, double y);

static void stumpff(double z, double *C, double *S) {
    if (z > 1e-2) {
        double s = sqrt(z), h = sin(0.5 * s);
        *C = 2.0 * h * h / z;
        *S = (s - sin(s)) / (z * s);
    } else if (z < -1e-2) {
        double s = sqrt(-z), h = sinh(0.5 * s);
        *C = 2.0 * h * h / (-z);
        *S = (sinh(s) - s) / (-z * s);
    } else {
        *C = 0.5 + z * (-1.0 / 24.0 + z * (1.0 / 720.0 + z * (-1.0 / 40320.0 + z * (1.0 / 3628800.0))));
        *S = 1.0 / 6.0 + z * (-1.0 / 120.0 + z * (1.0 / 5040.0 + z * (-1.0 / 362880.0 + z * (1.0 / 39916800.0))));
    }
}

double orbit__alpha(const Orbit *o) {
    return isinf(o->a) ? 0.0 : 1.0 / o->a;
}

static int in_band(const Orbit *o, double n) {
    return fabs(1.0 - o->e) < PARAB_BAND || !(n > 0.0);
}

// Time since periapsis at t; for bound orbits reduced to [-T/2, T/2).
double orbit__tau(const Orbit *o, double t) {
    double al = orbit__alpha(o), n = sqrt(o->gm * fabs(al * al * al)), tau;
    if (in_band(o, n)) tau = t - o->epoch;
    else tau = o->meanAnom0 / n + (t - o->epoch);
    if (al > 0.0 && n > 0.0) {
        double T = SKY_TAU / n;
        tau -= T * floor(tau / T + 0.5);
    }
    return tau;
}

double orbit__tau_from_chi(const Orbit *o, double chi) {
    double C, S, al = orbit__alpha(o);
    stumpff(al * chi * chi, &C, &S);
    return (o->e * chi * chi * chi * S + o->rp * chi) / sqrt(o->gm);
}

// Solve sqrt(mu) tau = e chi^3 S(alpha chi^2) + rp chi for chi.
double orbit__chi_from_tau(const Orbit *o, double tau) {
    double al = orbit__alpha(o), e = o->e, rp = o->rp;
    double target = sqrt(o->gm) * tau, sgn = 1.0, lo = 0.0, hi = INFINITY, x;
    int it;
    if (!(target != 0.0) || !isfinite(target)) return 0.0;
    if (target < 0.0) { sgn = -1.0; target = -target; }
    if (rp > 0.0) hi = target / rp;
    if (e > 0.0) { double c = cbrt(10.0 * target / e); if (c < hi) hi = c; }
    if (al > 0.0) { double c = SKY_PI / sqrt(al); if (c < hi) hi = c; }
    if (al < 0.0) { double c = H_MAX / sqrt(-al); if (c < hi) hi = c; }
    if (!isfinite(hi)) hi = 1e300;
    // starter
    {
        double n = sqrt(o->gm * fabs(al * al * al)), M = n * target / sqrt(o->gm);
        if (al > 0.0 && !in_band(o, n)) {
            double E0 = M + 0.85 * e;
            x = (E0 > SKY_PI ? SKY_PI : E0) / sqrt(al);
        } else if (al < 0.0 && !in_band(o, n)) {
            x = log(2.0 * M / e + 1.8) / sqrt(-al);
        } else {
            // parabolic cubic e x^3 / 6 + rp x = target (Cardano, one real root)
            double ee = e > 0.0 ? e : 1.0, pp = 6.0 * rp / ee, qq = -6.0 * target / ee;
            double D = sqrt(qq * qq * 0.25 + pp * pp * pp / 27.0), u = cbrt(-qq * 0.5 + D);
            x = u != 0.0 ? u - pp / (3.0 * u) : 0.0;
        }
        if (!(x > lo && x < hi)) x = 0.5 * (lo + hi);
    }
    for (it = 0; it < 100; it++) {
        double C, S, z = al * x * x, F, dF, xn;
        stumpff(z, &C, &S);
        F = e * x * x * x * S + rp * x - target;
        dF = rp + e * x * x * C;
        if (F == 0.0) break;
        if (F > 0.0) hi = x; else lo = x;
        xn = dF > 0.0 ? x - F / dF : 0.5 * (lo + hi);
        if (!(xn > lo && xn < hi)) xn = 0.5 * (lo + hi);
        if (fabs(xn - x) <= 4e-16 * fabs(x) || hi - lo <= 4e-16 * hi) { x = xn; break; }
        x = xn;
    }
    return sgn * x;
}

void orbit__perifocal(const Orbit *o, double chi, double *x, double *y, double *vx, double *vy) {
    double C, S, al = orbit__alpha(o), z = al * chi * chi, r, sm = sqrt(o->gm);
    stumpff(z, &C, &S);
    r = o->rp + o->e * chi * chi * C;
    if (!(r > 1e-300)) r = 1e-300;
    *x = o->rp - chi * chi * C;
    *y = sqrt(o->p) * chi * (1.0 - z * S);
    if (vx) *vx = -sm * chi * (1.0 - z * S) / r;
    if (vy) *vy = sm * sqrt(o->p) * (1.0 - z * C) / r;
}

Vec2d orbit__to_frame(const Orbit *o, double x, double y) {
    double c = cos(o->argp), s = sin(o->argp), d = (double)o->dir;
    // P = (c, s), Q = dir * (-s, c)
    return v2d(x * c - d * y * s, x * s + d * y * c);
}

// asin(sqrt(x))/sqrt(x) for x>0, asinh(sqrt(-x))/sqrt(-x) for x<0 (x <= 1).
double orbit__series_sa(double x) {
    if (x > 1.0) x = 1.0;
    if (fabs(x) < 1e-3) return 1.0 + x * (1.0 / 6.0 + x * (3.0 / 40.0 + x * (5.0 / 112.0 + x * (35.0 / 1152.0))));
    if (x > 0.0) { double s = sqrt(x); return asin(s) / s; }
    { double s = sqrt(-x); return asinh(s) / s; }
}

// atan(sqrt(x))/sqrt(x) for x>0, atanh(sqrt(-x))/sqrt(-x) for x<0.
static double series_t(double x) {
    if (fabs(x) < 1e-3) return 1.0 + x * (-1.0 / 3.0 + x * (1.0 / 5.0 + x * (-1.0 / 7.0 + x * (1.0 / 9.0))));
    if (x > 0.0) { double s = sqrt(x); return atan(s) / s; }
    {
        double s = sqrt(-x);
        if (s > 1.0 - 1e-16) s = 1.0 - 1e-16; // beyond the asymptote (only by roundoff)
        return atanh(s) / s;
    }
}

int orbit_from_state(Orbit *o, int body, double gm, Vec2d r, Vec2d v, double t) {
    double rm = v2d_len(r), v2 = v2d_len2(v), rv = v2d_dot(r, v), h = v2d_cross(r, v);
    double al, chi, tau0, n;
    memset(o, 0, sizeof(*o));
    o->body = body;
    o->gm = gm;
    o->epoch = t;
    o->dir = h >= 0.0 ? 1 : -1;
    if (!(rm > 0.0) || !(gm > 0.0) || !isfinite(rm) || !isfinite(v2)) {
        // degenerate: a harmless radial parabola from the centre (never NaN)
        o->gm = gm > 0.0 ? gm : 1.0;
        o->e = 1.0; o->a = INFINITY; o->ra = INFINITY; o->period = INFINITY;
        return -1;
    }
    o->p = h * h / gm;
    if (o->p < RADIAL_P * rm) {
        // radial: falls/rises along the line through the centre
        o->p = 0.0;
        o->e = 1.0;
        o->rp = 0.0;
        al = 2.0 / rm - v2 / gm;
        o->argp = atan2(-r.y, -r.x);
        o->dir = 1;
        chi = sqrt(2.0 * rm) * orbit__series_sa(0.5 * al * rm);
        if (rv < 0.0) chi = -chi;
    } else {
        double k = (v2 - gm / rm) / gm, nu;
        Vec2d ev = v2d((k * r.x) - rv * v.x / gm, (k * r.y) - rv * v.y / gm);
        o->e = v2d_len(ev);
        o->argp = o->e > 0.0 ? atan2(ev.y, ev.x) : 0.0;
        nu = wrap_angle((double)o->dir * (atan2(r.y, r.x) - o->argp));
        o->rp = o->p / (1.0 + o->e);
        // vis-viva, not (1-e)(1+e)/p: for a nearly vertical path p << r and e rounds to 1, which
        // left al with a relative error of 1e-16 / (1-e) (a 1e-2 wrong position at h/hc ~ 1e-6)
        al = 2.0 / rm - v2 / gm;
        if (al * o->rp > 1e-3) {
            double E = 2.0 * atan2(sqrt(1.0 - o->e) * sin(0.5 * nu), sqrt(1.0 + o->e) * cos(0.5 * nu));
            chi = E / sqrt(al);
        } else {
            double q = sqrt(o->rp / (1.0 + o->e)) * tan(0.5 * nu);
            chi = 2.0 * q * series_t(al * q * q);
        }
    }
    o->a = al != 0.0 ? 1.0 / al : (double)INFINITY;
    n = sqrt(gm * fabs(al * al * al));
    tau0 = orbit__tau_from_chi(o, chi);
    if (al > 0.0 && n > 0.0) {
        o->period = SKY_TAU / n;
        o->ra = 2.0 / al - o->rp;
    } else {
        o->period = INFINITY;
        o->ra = INFINITY;
    }
    if (in_band(o, n)) {
        o->meanAnom0 = 0.0;
        o->epoch = t - tau0;
    } else {
        o->meanAnom0 = n * tau0;
    }
    return 0;
}

void orbit_state_at(const Orbit *o, double t, Vec2d *r, Vec2d *v) {
    double x, y, vx, vy, chi = orbit__chi_from_tau(o, orbit__tau(o, t));
    orbit__perifocal(o, chi, &x, &y, &vx, &vy);
    if (r) *r = orbit__to_frame(o, x, y);
    if (v) *v = orbit__to_frame(o, vx, vy);
}

Vec2d orbit_pos_at_true(const Orbit *o, double nu) {
    double den = 1.0 + o->e * cos(nu), rr;
    if (den < 1e-12) den = 1e-12; // beyond a hyperbola's asymptote: far away, finite
    rr = o->p / den;
    return orbit__to_frame(o, rr * cos(nu), rr * sin(nu));
}

double orbit_true_at(const Orbit *o, double t) {
    double x, y, chi = orbit__chi_from_tau(o, orbit__tau(o, t));
    orbit__perifocal(o, chi, &x, &y, 0, 0);
    return atan2(y, x);
}
