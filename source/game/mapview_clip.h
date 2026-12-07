// mapview_clip.h - keeps the map's orbit lines out of the planet: a point under the ground is moved up
// onto it, a piece that goes under is cut where it meets it. Pure maths (body-relative metres, no
// drawing, no globals), header-only so tests/test_mapclip.c compiles it directly.
#ifndef SKY_MAPVIEW_CLIP_H
#define SKY_MAPVIEW_CLIP_H

#include <math.h>
#include <stddef.h>
#include "../core/vec.h"

#define MVC_MAXP 8   // most pieces one cut can leave

// A point under radius R is moved out along its own ray to exactly R; others are unchanged.
// (Dead centre has no ray: it goes to +x.)
static inline Vec2d mvc_clamp_point(Vec2d p, double R) {
    double l = v2d_len(p);
    if (!(R > 0.0) || l >= R) return p;
    if (l < 1e-12) return v2d(R, 0.0);
    return v2d_scale(p, R / l);
}

// Part of the segment a..b that is NOT under the circle of radius R round the origin, as pairs of
// fractions t0 < t1 of the way from a to b in t[]. Returns the pairs (0 = all of it is under the
// ground, 1..2). A piece that has both ends outside but goes through the planet comes back as two.
static inline int mvc_cut_segment(Vec2d a, Vec2d b, double R, double *t) {
    Vec2d d = v2d_sub(b, a);
    double A = d.x * d.x + d.y * d.y, B = a.x * d.x + a.y * d.y, C = a.x * a.x + a.y * a.y - R * R;
    double s, t1, t2;
    int n = 0;
    if (!(R > 0.0)) { t[0] = 0.0; t[1] = 1.0; return 1; }
    if (A < 1e-24 * (1.0 + R * R)) {   // a point
        if (C < 0.0) return 0;
        t[0] = 0.0; t[1] = 1.0;
        return 1;
    }
    s = B * B - A * C;
    if (s <= 0.0) { t[0] = 0.0; t[1] = 1.0; return 1; }   // the line misses the ground (or only touches it)
    s = sqrt(s);
    t1 = (-B - s) / A;   // under the ground for t1 < t < t2
    t2 = (-B + s) / A;
    if (t2 <= 0.0 || t1 >= 1.0) { t[0] = 0.0; t[1] = 1.0; return 1; }
    if (t1 > 0.0) { t[2 * n] = 0.0; t[2 * n + 1] = t1; n++; }
    if (t2 < 1.0) { t[2 * n] = t2; t[2 * n + 1] = 1.0; n++; }
    return n;
}

// Height of the ground above radius R at polar angle ang (m).
typedef double (*MvcSurf)(void *user, double ang);

#define MVC_STEPS 8

// Same as mvc_cut_segment, but the ground is R + surf(angle) (hills, craters, sea level). band: how far
// the ground can be from R at most (m): beyond it the circles R - band / R + band decide at once, in
// between the piece is looked at in MVC_STEPS steps and cut where it crosses the ground. Returns pairs
// (0..MVC_MAXP) in t[2 * MVC_MAXP].
static inline int mvc_cut_surf(Vec2d a, Vec2d b, double R, double band, MvcSurf surf, void *user, double *t) {
    double deep[4], g[MVC_STEPS + 1], tt[MVC_STEPS + 1];
    int nd = mvc_cut_segment(a, b, R - band, deep), n = 0, k, i, j;
    if (!surf) return mvc_cut_segment(a, b, R, t);
    for (k = 0; k < nd; k++) {
        double lo = deep[2 * k], hi = deep[2 * k + 1], start = -1.0;
        Vec2d d = v2d_sub(b, a);
        for (i = 0; i <= MVC_STEPS; i++) {
            Vec2d p;
            tt[i] = lo + (hi - lo) * (double)i / (double)MVC_STEPS;
            p = v2d(a.x + d.x * tt[i], a.y + d.y * tt[i]);
            g[i] = v2d_len(p) - R - surf(user, atan2(p.y, p.x));
        }
        for (i = 0; i <= MVC_STEPS; i++) {
            if (g[i] >= 0.0 && start < 0.0) start = tt[i];
            if (i < MVC_STEPS && ((g[i] >= 0.0) != (g[i + 1] >= 0.0))) {   // crosses the ground: bisect
                double x0 = tt[i], x1 = tt[i + 1], up = g[i] >= 0.0 ? x0 : x1, down = g[i] >= 0.0 ? x1 : x0, m;
                for (j = 0; j < 24; j++) {
                    Vec2d p;
                    m = 0.5 * (up + down);
                    p = v2d(a.x + d.x * m, a.y + d.y * m);
                    if (v2d_len(p) - R - surf(user, atan2(p.y, p.x)) >= 0.0) up = m; else down = m;
                }
                if (g[i] >= 0.0) {   // goes under here: the piece ends at the crossing
                    if (n < MVC_MAXP && up > start) { t[2 * n] = start; t[2 * n + 1] = up; n++; }
                    start = -1.0;
                } else start = up;   // comes up here: a piece starts
            }
        }
        if (start >= 0.0 && n < MVC_MAXP && hi > start) { t[2 * n] = start; t[2 * n + 1] = hi; n++; }
    }
    return n;
}

#endif
