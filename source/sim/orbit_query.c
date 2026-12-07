// orbit_query.c - questions about an orbit: radius crossings, next periapsis /
// apoapsis, sample points for drawing, SOI encounter search.
// See orbit.c for the universal-variable formulation used throughout.
#include <math.h>
#include "orbit.h"
#include "bodies.h"

// Internal helpers defined in orbit.c.
double orbit__alpha(const Orbit *o);
double orbit__tau(const Orbit *o, double t);
double orbit__tau_from_chi(const Orbit *o, double chi);
double orbit__chi_from_tau(const Orbit *o, double tau);
double orbit__series_sa(double x);
void orbit__perifocal(const Orbit *o, double chi, double *x, double *y, double *vx, double *vy);
Vec2d orbit__to_frame(const Orbit *o, double x, double y);

static int is_bound(const Orbit *o) { return orbit__alpha(o) > 0.0 && isfinite(o->period); }

// chi >= 0 at which r == rad on the outgoing leg, or -1 if never reached.
static double chi_at_radius(const Orbit *o, double rad) {
    double al = orbit__alpha(o), d = rad - o->rp;
    if (!(rad >= 0.0) || d < -1e-9 * (o->rp + 1.0)) return -1.0;
    if (d < 0.0) d = 0.0;
    if (is_bound(o) && rad > o->ra * (1.0 + 1e-12)) return -1.0;
    if (!(o->e > 1e-12)) return d == 0.0 ? 0.0 : -1.0; // circular: r never changes
    return sqrt(2.0 * d / o->e) * orbit__series_sa(al * d / (2.0 * o->e));
}

double orbit_time_to_radius(const Orbit *o, double t0, double rad, int rising) {
    double chi = chi_at_radius(o, rad), tauc, tau0, dt;
    if (chi < 0.0) return -1.0;
    tauc = orbit__tau_from_chi(o, chi);
    if (!rising) tauc = -tauc;
    tau0 = orbit__tau(o, t0);
    dt = tauc - tau0;
    if (dt < 0.0) {
        if (!is_bound(o)) return -1.0;
        dt += o->period;
        if (dt < 0.0) dt = 0.0;
    }
    return t0 + dt;
}

double orbit_next_periapsis(const Orbit *o, double t0) {
    double tau0 = orbit__tau(o, t0);
    if (tau0 < 0.0) return t0 - tau0;
    if (is_bound(o)) return t0 + (o->period - tau0);
    return -1.0;
}

double orbit_next_apoapsis(const Orbit *o, double t0) {
    if (!is_bound(o)) return -1.0;
    return t0 + (0.5 * o->period - orbit__tau(o, t0));
}

double orbit_time_to_apoapsis(const Orbit *o, double t0) {
    double t = orbit_next_apoapsis(o, t0);
    return t < 0.0 ? -1.0 : t - t0;
}

double orbit_time_to_periapsis(const Orbit *o, double t0) {
    double t = orbit_next_periapsis(o, t0);
    return t < 0.0 ? -1.0 : t - t0;
}

int orbit_sample(const Orbit *o, Vec2d *out, int n, double maxR) {
    double cmax;
    int i;
    if (n < 2 || !(maxR > o->rp)) return 0;
    if (is_bound(o) && o->ra <= maxR) cmax = SKY_PI / sqrt(orbit__alpha(o)); // whole ellipse
    else cmax = chi_at_radius(o, maxR);
    if (!(cmax > 0.0)) return 0;
    for (i = 0; i < n; i++) {
        double x, y, chi = -cmax + 2.0 * cmax * (double)i / (double)(n - 1);
        orbit__perifocal(o, chi, &x, &y, 0, 0);
        out[i] = orbit__to_frame(o, x, y);
    }
    return n;
}

// ---- encounter search -------------------------------------------------------

int orbit__debug_gap_evals; // test hook: counts encounter-search samples

static double craft_child_gap_v(const Orbit *o, int k, double t, double *vrel) {
    Vec2d r, v, c = v2d_sub(body_pos(k, t), body_pos(o->body, t));
    orbit__debug_gap_evals++;
    orbit_state_at(o, t, &r, vrel ? &v : 0);
    if (vrel) *vrel = v2d_len(v2d_sub(v, v2d_sub(body_vel(k, t), body_vel(o->body, t))));
    return v2d_len(v2d_sub(r, c)) - g_bodies[k].soi;
}
static double craft_child_gap(const Orbit *o, int k, double t) { return craft_child_gap_v(o, k, t, 0); }

// First t in (lo, hi] with gap <= 0, given gap(lo) > 0 and gap(hi) <= 0.
static double bisect_entry(const Orbit *o, int k, double lo, double hi) {
    int it;
    for (it = 0; it < 60 && hi - lo > 1e-4; it++) {
        double m = 0.5 * (lo + hi);
        if (craft_child_gap(o, k, m) <= 0.0) hi = m; else lo = m;
    }
    return hi;
}

// Golden-section search for the minimum gap in [a, b]; returns its time.
static double min_gap_time(const Orbit *o, int k, double a, double b, double *gmin) {
    const double g = 0.6180339887498949;
    double c = b - g * (b - a), d = a + g * (b - a);
    double fc = craft_child_gap(o, k, c), fd = craft_child_gap(o, k, d);
    int it;
    for (it = 0; it < 30 && b - a > 1e-3; it++) {
        if (fc < fd) { b = d; d = c; fd = fc; c = b - g * (b - a); fc = craft_child_gap(o, k, c); }
        else { a = c; c = d; fc = fd; d = a + g * (b - a); fd = craft_child_gap(o, k, d); }
    }
    *gmin = fc < fd ? fc : fd;
    return fc < fd ? c : d;
}

#define ENC_MAX_SAMPLES 400

static int enc_search(const Orbit *o, double t0, double tMax, int *child, double *tEnter, int nSamples, int depth) {
    int kids[BODY_COUNT], nk = 0, i, s;
    double tEnd = tMax, vmax, rmin, al = orbit__alpha(o), minStep, t, tPrev = t0, tPrev2 = t0;
    double gp[BODY_COUNT], gp2[BODY_COUNT], vk[BODY_COUNT], vrp[BODY_COUNT];
    if (o->body < 0 || o->body >= BODY_COUNT || !(tMax > t0)) return 0;
    for (i = 1; i < BODY_COUNT; i++)
        if (g_bodies[i].parent == o->body) {
            vk[nk] = SKY_TAU * g_bodies[i].orbitRadius / body_period(i);
            kids[nk++] = i;
        }
    if (nk == 0) return 0;
    // stop at SOI exit and at impact with the central body
    if (g_bodies[o->body].soi < 1e299) {
        double tx = orbit_time_to_radius(o, t0, g_bodies[o->body].soi, 1);
        if (tx >= 0.0 && tx < tEnd) tEnd = tx;
    }
    {
        double ti = orbit_time_to_radius(o, t0, g_bodies[o->body].radius, 0);
        if (ti >= 0.0 && ti < tEnd) tEnd = ti;
    }
    // max craft speed: vis-viva at the lowest radius it can reach before tEnd
    rmin = o->rp > g_bodies[o->body].radius ? o->rp : g_bodies[o->body].radius;
    vmax = sqrt(o->gm * fabs(2.0 / rmin - al));
    minStep = (tEnd - t0) / nSamples;
    t = t0;
    for (s = 0; s <= nSamples; s++) {
        double best = INFINITY, step = INFINITY;
        int bestK = -1, j;
        for (j = 0; j < nk; j++) {
            int k = kids[j];
            double vr, g = craft_child_gap_v(o, k, t, &vr), te = -1.0;
            if (g <= 0.0) {
                te = s == 0 ? t : bisect_entry(o, k, tPrev, t);
            } else if (s >= 2 && gp[j] < gp2[j] && gp[j] < g &&
                       gp[j] < 2.0 * vrp[j] * (t - tPrev > tPrev - tPrev2 ? t - tPrev : tPrev - tPrev2)) {
                // a close approach was straddled by the samples and could dip
                // into the SOI (relative speed at the middle sample, 2x margin)
                double gm2, tm = min_gap_time(o, k, tPrev2, t, &gm2);
                if (gm2 <= 0.0) te = bisect_entry(o, k, tPrev2, tm);
            }
            if (te >= 0.0 && te < best) { best = te; bestK = k; }
            gp2[j] = s >= 1 ? gp[j] : g;
            gp[j] = g;
            vrp[j] = vr;
            if (g > 0.0) {
                double st = 0.9 * g / (vmax + vk[j]);
                if (st < step) step = st;
            }
        }
        if (bestK >= 0) {
            if (child) *child = bestK;
            if (tEnter) *tEnter = best;
            return 1;
        }
        if (t >= tEnd) break;
        if (step < minStep) step = minStep;
        if (s == 0 && depth < 4) {
            // the three-sample dip test above needs two earlier samples, so a pass that starts inside the very first
            // (floored) interval was never seen. If a child is within reach during that interval, search the interval
            // itself with a finer step (same rules, 100 samples; it recurses if its own first interval is floored)
            double t1 = t + step < tEnd ? t + step : tEnd;
            int reach = 0;
            for (j = 0; j < nk; j++)
                if (gp[j] > 0.0 && gp[j] < (vmax + vk[j]) * (t1 - t)) reach = 1;
            if (reach && t1 - t > 0.5 && enc_search(o, t, t1, child, tEnter, 100, depth + 1)) return 1;
        }
        tPrev2 = tPrev;
        tPrev = t;
        t = t + step < tEnd ? t + step : tEnd;
    }
    return 0;
}

int orbit_find_encounter(const Orbit *o, double t0, double tMax, int *child, double *tEnter) {
    return enc_search(o, t0, tMax, child, tEnter, ENC_MAX_SAMPLES, 0);
}

double orbit_encounter_horizon(const Orbit *o, double t0) {
    double tMax = t0 + 1.0e6, far = 0.0, tx;
    int k;
    if (isfinite(o->period)) return t0 + 3.0 * o->period;
    if (g_bodies[o->body].soi >= 1e299) {
        // the Sun's "SOI exit" is ~1e296 s away: the search step would jump past every
        // planet. Look until the craft is beyond the outermost planet's SOI instead.
        for (k = 1; k < BODY_COUNT; k++)
            if (g_bodies[k].parent == o->body && g_bodies[k].orbitRadius + g_bodies[k].soi > far)
                far = g_bodies[k].orbitRadius + g_bodies[k].soi;
        tx = far > 0.0 ? orbit_time_to_radius(o, t0, far, 1) : -1.0;
        return tx > t0 ? tx : tMax;
    }
    tx = orbit_time_to_radius(o, t0, g_bodies[o->body].soi, 1);
    return tx > t0 ? tx : tMax;
}
