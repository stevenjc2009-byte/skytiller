// mapview_fmt.h - pure helpers for the orbital map (no drawing, no globals).
// Header-only so the host tests (tests/test_mapview.c) compile them directly.
#ifndef SKY_MAPVIEW_FMT_H
#define SKY_MAPVIEW_FMT_H

#include <math.h>
#include <stdio.h>
#include "../sim/bodies.h"

// Distance in the flight HUD's units (ffmt_dist): m, km, then Gm from 1e9 - no "Mm".
// Non-finite -> "---".
static inline void mv_fmt_dist(char *b, int n, double m) {
    double a = fabs(m);
    const char *sg = m < -0.5 ? "-" : "";   // -0.3 m rounds to "0 m", not "-0 m"
    if (!(a == a) || a > 1e300) { snprintf(b, (size_t)n, "---"); return; }
    if (a < 999.5) snprintf(b, (size_t)n, "%s%.0f m", sg, a);
    else if (a < 99950.0) snprintf(b, (size_t)n, "%s%.1f km", sg, a / 1e3);
    else if (a < 999.5e6) snprintf(b, (size_t)n, "%s%.0f km", sg, a / 1e3);
    else if (a < 99.95e9) snprintf(b, (size_t)n, "%s%.2f Gm", sg, a / 1e9);
    else snprintf(b, (size_t)n, "%s%.0f Gm", sg, a / 1e9);
}

// Duration: 45s, 5m 07s, 3h 20m, 2d 3h. Negative or non-finite -> "---".
static inline void mv_fmt_time(char *b, int n, double s) {
    long long t;
    if (!(s == s) || s < 0.0 || s > 1e15) { snprintf(b, (size_t)n, "---"); return; }
    t = (long long)(s + 0.5);
    if (t < 60) snprintf(b, (size_t)n, "%llds", t);
    else if (t < 3600) snprintf(b, (size_t)n, "%lldm %02llds", t / 60, t % 60);
    else if (t < 86400) snprintf(b, (size_t)n, "%lldh %02lldm", t / 3600, (t / 60) % 60);
    else snprintf(b, (size_t)n, "%lldd %lldh", t / 86400, (t / 3600) % 24);
}

// Number shown for burn k of a plan with `done` burns flown and `count` left: 0 (just "NODE")
// when the plan only ever had one. The map and the autopilot (MnvBurn.no) both use it.
static inline int mv_node_no(int count, int done, int k) { return count + done > 1 ? done + k + 1 : 0; }

static inline void mv_fmt_node(char *b, int n, int no) {
    if (no > 0) snprintf(b, (size_t)n, "NODE %d", no);
    else snprintf(b, (size_t)n, "NODE");
}

// Largest 1/2/5 x 10^k that is <= v (scale-bar lengths). 0 for v <= 0.
static inline double mv_nice_step(double v) {
    double p, m;
    if (!(v > 0.0) || v > 1e300) return 0.0;
    p = pow(10.0, floor(log10(v)));
    m = v / p;
    return (m >= 5.0 ? 5.0 : m >= 2.0 ? 2.0 : 1.0) * p;
}

// Radius (m) that should just fit in ~110 px when a body is focused:
// the body with its whole moon system, or 6 radii when it has no moons.
static inline double mv_fit_radius(int body) {
    double r = 6.0 * g_bodies[body].radius, k = 0.0;
    int i;
    for (i = 1; i < BODY_COUNT; i++)
        if (g_bodies[i].parent == body) {
            double e = g_bodies[i].orbitRadius + g_bodies[i].soi;
            if (e > k) k = e;
        }
    if (body == BODY_SUN) return 8.6e10;   // Saturn's whole orbit
    return 1.2 * k > r ? 1.2 * k : r;
}

// Body focus cycle starting at `home`: home, its moons, its parent, then every
// Sun-level planet not yet listed. Returns the count (<= BODY_COUNT).
static inline int mv_cycle_list(int home, int out[BODY_COUNT]) {
    int n = 0, i, seen[BODY_COUNT] = { 0 };
    if (home < 0 || home >= BODY_COUNT) home = BODY_SUN;
#define MV_ADD(id) do { if (!seen[id]) { seen[id] = 1; out[n++] = (id); } } while (0)
    MV_ADD(home);
    for (i = 1; i < BODY_COUNT; i++) if (g_bodies[i].parent == home) MV_ADD(i);
    if (g_bodies[home].parent >= 0) MV_ADD(g_bodies[home].parent);
    for (i = 0; i < BODY_COUNT; i++) if (i == BODY_SUN || g_bodies[i].parent == BODY_SUN) MV_ADD(i);
#undef MV_ADD
    return n;
}

#endif
