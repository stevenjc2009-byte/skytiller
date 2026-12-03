// lambert.c - 2D universal-variable Lambert solver (bisection on z, always converges).
#include <math.h>
#include "lambert.h"

static void stumpff(double z, double *C, double *S) {
    if (z > 1e-6) {
        double s = sqrt(z);
        *C = (1.0 - cos(s)) / z;
        *S = (s - sin(s)) / (s * s * s);
    } else if (z < -1e-6) {
        double s = sqrt(-z);
        *C = (cosh(s) - 1.0) / -z;
        *S = (sinh(s) - s) / (s * s * s);
    } else {
        *C = 0.5 - z / 24.0;
        *S = 1.0 / 6.0 - z / 120.0;
    }
}

static double yfun(double z, double R, double A) {
    double C, S;
    stumpff(z, &C, &S);
    return R + A * (z * S - 1.0) / sqrt(C);
}

static double ffun(double z, double R, double A, double sg, double tof) {
    double C, S, y = yfun(z, R, A);
    stumpff(z, &C, &S);
    if (y < 0.0) return -1e30;
    return (y / C) * sqrt(y / C) * S + A * sqrt(y) - sg * tof;
}

int lambert2d(double gm, Vec2d r1, Vec2d r2, double tof, int dir, Vec2d *v1, Vec2d *v2) {
    double R1 = v2d_len(r1), R2 = v2d_len(r2), cd, sd, dth, A, lo, hi, z, y, f, g, gd, sg = sqrt(gm);
    int it;
    double step;
    if (!(tof > 0.0) || R1 <= 0.0 || R2 <= 0.0) return 0;
    if (dir < 0) { r1.y = -r1.y; r2.y = -r2.y; }   // mirror: solve counter-clockwise
    if (fabs(v2d_cross(r1, r2)) < 1e-5 * R1 * R2 && v2d_dot(r1, r2) < 0.0) r2 = v2d_rot(r2, 2e-5);   // 180 deg: nudge (0/0 otherwise)
    cd = v2d_dot(r1, r2) / (R1 * R2);
    sd = v2d_cross(r1, r2) / (R1 * R2);
    dth = atan2(sd, cd);
    if (dth <= 0.0) dth += 2.0 * SKY_PI;
    if (dth < 1e-4 || dth > 2.0 * SKY_PI - 1e-4) return 0;
    A = sin(dth) * sqrt(R1 * R2 / (1.0 - cos(dth)));
    hi = 4.0 * SKY_PI * SKY_PI - 1e-3;
    lo = -300.0;
    step = (hi - lo) * 0.02;
    for (it = 0; it < 80 && yfun(lo, R1 + R2, A) < 0.0; it++) lo += step;
    if (it > 0 && yfun(lo, R1 + R2, A) >= 0.0) {   // the step jumped over y = 0: find that edge
        double a = lo - step, b = lo;
        for (it = 0; it < 60; it++) {
            z = 0.5 * (a + b);
            if (yfun(z, R1 + R2, A) < 0.0) a = z; else b = z;
        }
        lo = b;
    }
    if (yfun(lo, R1 + R2, A) < 0.0 || ffun(lo, R1 + R2, A, sg, tof) > 0.0) return 0;
    if (ffun(hi, R1 + R2, A, sg, tof) < 0.0) return 0;
    for (it = 0; it < 90; it++) {
        z = 0.5 * (lo + hi);
        if (ffun(z, R1 + R2, A, sg, tof) < 0.0) lo = z; else hi = z;
    }
    z = 0.5 * (lo + hi);
    y = yfun(z, R1 + R2, A);
    if (!(y > 0.0)) return 0;
    f = 1.0 - y / R1;
    g = A * sqrt(y / gm);
    gd = 1.0 - y / R2;
    if (fabs(g) < 1e-12) return 0;
    *v1 = v2d_scale(v2d_sub(r2, v2d_scale(r1, f)), 1.0 / g);
    *v2 = v2d_scale(v2d_sub(v2d_scale(r2, gd), r1), 1.0 / g);
    if (dir < 0) { v1->y = -v1->y; v2->y = -v2->y; }
    return isfinite(v1->x) && isfinite(v1->y) && isfinite(v2->x) && isfinite(v2->y);
}
