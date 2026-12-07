// mapview_geom.h - pure geometry of the orbital map (no drawing, no globals): smooth orbit
// lines and tap-to-orbit. Header-only so the host tests (tests/test_mapgeom.c) compile it
// directly. The finger-driven parts are in mapview_touch.h.
//
// A conic is walked in universal anomaly chi (works for every orbit). MvPath keeps coarse
// samples, good enough when the curve is small on screen; mv_walk() splits the pieces that
// are on screen further until the straight pieces cannot be told from the curve, working in
// doubles relative to the view: no chords and no jitter at any zoom.
#ifndef SKY_MAPVIEW_GEOM_H
#define SKY_MAPVIEW_GEOM_H

#include <math.h>
#include "../core/vec.h"
#include "../sim/orbit.h"
#include "mapview_clip.h"

double orbit__alpha(const Orbit *o);                        // sim/orbit.c
double orbit__tau(const Orbit *o, double t);
double orbit__tau_from_chi(const Orbit *o, double chi);
double orbit__chi_from_tau(const Orbit *o, double tau);
double orbit__series_sa(double x);
void orbit__perifocal(const Orbit *o, double chi, double *x, double *y, double *vx, double *vy);
Vec2d orbit__to_frame(const Orbit *o, double x, double y);

typedef struct {
    Orbit o;
    double c0, c1;        // chi range
    int n;                // samples, evenly spaced in chi (0 = nothing to draw)
    const Vec2d *p;       // relative to o.body
} MvPath;

// View of one body frame: the body centre's pixel, pixels per metre, screen size.
typedef struct { double ox, oy, sc, w, h; } MvWin;

typedef void (*MvEmit)(void *user, double x1, double y1, double x2, double y2, double chi1, double chi2);

static inline Vec2d mvg_at(const Orbit *o, double chi) {
    double x, y;
    orbit__perifocal(o, chi, &x, &y, NULL, NULL);
    return orbit__to_frame(o, x, y);
}

static inline int mvg_bound(const Orbit *o) { return isfinite(o->period) && orbit__alpha(o) > 0.0; }

// chi at radius rad on the way out; < 0 = never there.
static inline double mvg_chi_radius(const Orbit *o, double rad) {
    double d = rad - o->rp;
    if (!(d >= 0.0) || !(o->e > 1e-12) || (mvg_bound(o) && rad > o->ra)) return -1.0;
    return sqrt(2.0 * d / o->e) * orbit__series_sa(orbit__alpha(o) * d / (2.0 * o->e));
}

static inline int mvg_fill(MvPath *p, const Orbit *o, double c0, double c1, Vec2d *buf, int n) {
    int i;
    p->o = *o;
    p->c0 = c0;
    p->c1 = c1;
    p->p = buf;
    p->n = n;
    for (i = 0; i < n; i++) buf[i] = mvg_at(o, c0 + (c1 - c0) * (double)i / (double)(n - 1));
    return n;
}

// The whole orbit: a closed ellipse inside maxR, else the part inside maxR.
static inline int mvg_path_full(MvPath *p, const Orbit *o, double maxR, Vec2d *buf, int n) {
    double c = mvg_bound(o) && o->ra <= maxR ? SKY_PI / sqrt(orbit__alpha(o)) : mvg_chi_radius(o, maxR);
    p->n = 0;
    return c > 0.0 ? mvg_fill(p, o, -c, c, buf, n) : 0;
}

// The path from time t0 to t1 (INFINITY = one revolution, or out to maxR).
static inline int mvg_path_time(MvPath *p, const Orbit *o, double t0, double t1, double maxR, Vec2d *buf, int n) {
    double c0 = orbit__chi_from_tau(o, orbit__tau(o, t0)), c1, rev = 0.0;
    p->n = 0;
    if (mvg_bound(o)) rev = SKY_TAU / sqrt(orbit__alpha(o));
    if (isfinite(t1) && !(rev > 0.0 && t1 - t0 >= o->period)) {
        c1 = orbit__chi_from_tau(o, orbit__tau(o, t1));
        if (rev > 0.0 && c1 <= c0) c1 += rev;
    } else if (rev > 0.0 && o->ra <= maxR) c1 = c0 + rev;
    else c1 = mvg_chi_radius(o, maxR);
    return c1 > c0 ? mvg_fill(p, o, c0, c1, buf, n) : 0;
}

// ---------- smooth lines ----------

#define MVG_DEV 0.35          // px a straight piece may miss the curve by
#define MVG_DEPTH 26

typedef struct {
    const Orbit *o;
    MvWin v;
    double minR;              // ground radius: the part under it is cut off (0 = draw everything)
    MvEmit emit;
    void *user;
} MvWalk;

static inline int mvg_box_off(const MvWin *v, double x1, double y1, double x2, double y2, double m) {
    return (x1 < -m && x2 < -m) || (x1 > v->w + m && x2 > v->w + m) ||
           (y1 < -m && y2 < -m) || (y1 > v->h + m && y2 > v->h + m);
}

// Emit the straight piece a..b (body-relative, chi ca..cb) with the part under the ground (radius
// minR, 0 = none) cut off: it ends exactly on the surface, never inside the planet.
static inline void mvg_emit_cut(const MvWin *v, double minR, MvEmit emit, void *user, Vec2d a, Vec2d b,
                                double ca, double cb) {
    double t[4] = { 0.0, 1.0, 0.0, 0.0 };
    int n = minR > 0.0 ? mvc_cut_segment(a, b, minR, t) : 1, i;
    for (i = 0; i < n; i++) {
        double t0 = t[2 * i], t1 = t[2 * i + 1];
        Vec2d p = t0 <= 0.0 ? a : mvc_clamp_point(v2d(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0), minR);
        Vec2d q = t1 >= 1.0 ? b : mvc_clamp_point(v2d(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1), minR);
        emit(user, v->ox + p.x * v->sc, v->oy - p.y * v->sc, v->ox + q.x * v->sc, v->oy - q.y * v->sc,
             ca + (cb - ca) * t0, ca + (cb - ca) * t1);
    }
}

static inline void mvg_split(const MvWalk *k, double ca, Vec2d a, double cb, Vec2d b, int depth) {
    double x1 = k->v.ox + a.x * k->v.sc, y1 = k->v.oy - a.y * k->v.sc;
    double x2 = k->v.ox + b.x * k->v.sc, y2 = k->v.oy - b.y * k->v.sc;
    double cm = 0.5 * (ca + cb), mx, my, dx = x2 - x1, dy = y2 - y1, l = hypot(dx, dy), dev;
    Vec2d m = mvg_at(k->o, cm);
    mx = k->v.ox + m.x * k->v.sc - x1;
    my = k->v.oy - m.y * k->v.sc - y1;
    dev = l > 1e-9 ? fabs(dx * my - dy * mx) / l : hypot(mx, my);
    if (dev < MVG_DEV || depth <= 0) {
        if (mvg_box_off(&k->v, x1, y1, x2, y2, 2.0)) return;
        mvg_emit_cut(&k->v, k->minR, k->emit, k->user, a, b, ca, cb);
        return;
    }
    if (mvg_box_off(&k->v, x1, y1, x2, y2, 2.0 * dev + 2.0)) return;
    mvg_split(k, ca, a, cm, m, depth - 1);
    mvg_split(k, cm, m, cb, b, depth - 1);
}

// Draw path p as the orbit cur (the same orbit up to the cache tolerance: slack = its
// relative size, 0 when exact). minR = ground radius (0 = draw everything).
static inline void mv_walk(const MvPath *p, const Orbit *cur, double slack, const MvWin *v, double minR,
                           MvEmit emit, void *user) {
    MvWalk k;
    double h, sagN = 0.0, want;
    int i, st = 1;
    if (p->n < 2) return;
    // a small orbit needs few pieces: every st-th sample (the bend of each piece is still checked)
    want = 16.0 + 4.0 * sqrt((isfinite(cur->ra) ? cur->ra : v2d_len(p->p[p->n - 1])) * v->sc);
    while ((p->n - 1) % (2 * st) == 0 && (double)(p->n - 1) >= want * 2.0 * (double)st) st *= 2;
    k.o = cur;
    k.v = *v;
    k.minR = minR;
    k.emit = emit;
    k.user = user;
    h = (p->c1 - p->c0) / (double)(p->n - 1);
    for (i = 0; i < p->n - 1; i += st) {
        Vec2d a = p->p[i], b = p->p[i + st];
        double ca = p->c0 + h * (double)i, cb = p->c0 + h * (double)(i + st);
        double x1 = v->ox + a.x * v->sc, y1 = v->oy - a.y * v->sc;
        double x2 = v->ox + b.x * v->sc, y2 = v->oy - b.y * v->sc, sag = sagN, off;
        if (i + 2 * st < p->n) {   // bend of the curve here, from the sample after
            Vec2d c = p->p[i + 2 * st];
            sagN = hypot(a.x - 2.0 * b.x + c.x, a.y - 2.0 * b.y + c.y) * v->sc * 0.125;
            if (sagN > sag) sag = sagN;
        }
        off = slack * (fabs(a.x) + fabs(a.y) + fabs(b.x) + fabs(b.y)) * v->sc;
        if (mvg_box_off(v, x1, y1, x2, y2, 1.5 * sag + off + 2.0)) continue;
        if (sag < MVG_DEV && off < MVG_DEV) {
            mvg_emit_cut(v, minR, emit, user, a, b, ca, cb);
            continue;
        }
        mvg_split(&k, ca, mvg_at(cur, ca), cb, mvg_at(cur, cb), MVG_DEPTH);
    }
}

// Clip a line to the screen (+ m px). 0 = nothing left.
static inline int mvg_clip(const MvWin *v, double m, double *x1, double *y1, double *x2, double *y2) {
    double t0 = 0.0, t1 = 1.0, dx = *x2 - *x1, dy = *y2 - *y1, p[4], q[4], x = *x1, y = *y1;
    int i;
    p[0] = -dx; q[0] = x + m;
    p[1] = dx;  q[1] = v->w + m - x;
    p[2] = -dy; q[2] = y + m;
    p[3] = dy;  q[3] = v->h + m - y;
    for (i = 0; i < 4; i++) {
        double r;
        if (p[i] == 0.0) {
            if (q[i] < 0.0) return 0;
            continue;
        }
        r = q[i] / p[i];
        if (p[i] < 0.0) {
            if (r > t1) return 0;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return 0;
            if (r < t1) t1 = r;
        }
    }
    *x1 = x + dx * t0;
    *y1 = y + dy * t0;
    *x2 = x + dx * t1;
    *y2 = y + dy * t1;
    return 1;
}

// Part of a circle (centre px, radius px) that can be on screen: angle range and piece
// count (pieces miss the circle by < 0.3 px). 0 = none of it.
static inline int mvg_ring(const MvWin *v, double cx, double cy, double r, double *a0, double *a1) {
    double ex = 0.5 * v->w - cx, ey = 0.5 * v->h - cy, d = hypot(ex, ey), s = 0.5 * hypot(v->w, v->h) + 4.0;
    double half = SKY_PI, mid = 0.0, n;
    if (!(r > 0.0) || d > r + s || d + s < r) return 0;
    if (d > 1e-6 && r > s) {
        double c = (d * d + r * r - s * s) / (2.0 * d * r);
        half = r > 1e5 ? 1.2 * s / r : acos(clampd(c, -1.0, 1.0)) + 0.01;
        mid = atan2(ey, ex);
    }
    *a0 = mid - half;
    *a1 = mid + half;
    n = ceil(2.0 * half / sqrt(2.4 / r));
    if (half == SKY_PI && n < 16.0) n = 16.0;
    return n < 1.0 ? 1 : n > 400.0 ? 400 : (int)n;
}

// ---------- tap on an orbit ----------

static inline double mvg_dist(const Orbit *o, double chi, double gx, double gy) {
    Vec2d q = mvg_at(o, chi);
    return hypot(q.x - gx, q.y - gy);
}

// Nearest point of path p (drawn as orbit cur) to pixel (fx, fy): its chi and pixel
// distance (INFINITY = no path, or that point is under the ground).
static inline double mvg_nearest(const MvPath *p, const Orbit *cur, const MvWin *v, double fx, double fy,
                                 double minR, double *chi) {
    const double g = 0.6180339887498949;
    double h, best = INFINITY, a, b, c, d, fc, fd, gx = (fx - v->ox) / v->sc, gy = (v->oy - fy) / v->sc;
    int i, bi = 0, it;
    if (p->n < 2) return INFINITY;
    h = (p->c1 - p->c0) / (double)(p->n - 1);
    for (i = 0; i < p->n - 1; i++) {   // nearest chord
        Vec2d q = p->p[i], r = p->p[i + 1];
        double dx = r.x - q.x, dy = r.y - q.y, l2 = dx * dx + dy * dy, t, x, y, d2;
        t = l2 > 0.0 ? clampd(((gx - q.x) * dx + (gy - q.y) * dy) / l2, 0.0, 1.0) : 0.0;
        x = q.x + t * dx - gx;
        y = q.y + t * dy - gy;
        d2 = x * x + y * y;
        if (d2 < best) {
            best = d2;
            bi = i;
        }
    }
    a = fmax(p->c0, p->c0 + h * (double)(bi - 1));
    b = fmin(p->c1, p->c0 + h * (double)(bi + 2));
    c = b - g * (b - a);
    d = a + g * (b - a);
    fc = mvg_dist(cur, c, gx, gy);
    fd = mvg_dist(cur, d, gx, gy);
    for (it = 0; it < 70; it++) {       // golden section on the exact curve
        if (fc < fd) {
            b = d; d = c; fd = fc;
            c = b - g * (b - a);
            fc = mvg_dist(cur, c, gx, gy);
        } else {
            a = c; c = d; fc = fd;
            d = a + g * (b - a);
            fd = mvg_dist(cur, d, gx, gy);
        }
    }
    *chi = 0.5 * (a + b);
    if (v2d_len(mvg_at(cur, *chi)) < minR) return INFINITY;
    return mvg_dist(cur, *chi, gx, gy) * v->sc;
}

// Next time (after now) the craft is at chi on o; < now = it has already gone by for good.
static inline double mvg_time_at(const Orbit *o, double chi, double now) {
    double dt = orbit__tau_from_chi(o, chi) - orbit__tau(o, now);
    if (mvg_bound(o)) dt -= o->period * floor(dt / o->period);
    return now + dt;
}

// The time of the revolution nearest tNear (dragging a node along its orbit).
static inline double mvg_time_near(const Orbit *o, double chi, double tNear) {
    double dt = orbit__tau_from_chi(o, chi) - orbit__tau(o, tNear);
    if (mvg_bound(o)) dt -= o->period * floor(dt / o->period + 0.5);
    return tNear + dt;
}

// Can the craft get to its orbit's point at time t? tEnc = next SOI entry (INFINITY none),
// soi / R = the body's.
enum { MVG_OK, MVG_PASSED, MVG_IMPACT, MVG_ENCOUNTER, MVG_LEAVES };
static inline int mvg_reach(const Orbit *o, double now, double t, double soi, double R, double tEnc) {
    double x;
    if (t < now) return MVG_PASSED;
    if (t > tEnc) return MVG_ENCOUNTER;
    if (o->rp < R) {
        x = orbit_time_to_radius(o, now, R, 0);
        if (x >= 0.0 && t > x) return MVG_IMPACT;
    }
    if (soi < 1e299 && (!mvg_bound(o) || o->ra > soi)) {
        x = orbit_time_to_radius(o, now, soi, 1);
        if (x >= 0.0 && t > x) return MVG_LEAVES;
    }
    return MVG_OK;
}

#endif
