// vec.h - 2D vector helpers (double for world space, float for render/local).
#ifndef SKY_VEC_H
#define SKY_VEC_H

#include <math.h>

typedef struct { double x, y; } Vec2d;
typedef struct { float x, y; } Vec2f;

#define SKY_PI 3.14159265358979323846
#define SKY_TAU 6.28318530717958647692

static inline Vec2d v2d(double x, double y) { Vec2d r = { x, y }; return r; }
static inline Vec2d v2d_add(Vec2d a, Vec2d b) { return v2d(a.x + b.x, a.y + b.y); }
static inline Vec2d v2d_sub(Vec2d a, Vec2d b) { return v2d(a.x - b.x, a.y - b.y); }
static inline Vec2d v2d_scale(Vec2d a, double s) { return v2d(a.x * s, a.y * s); }
static inline double v2d_dot(Vec2d a, Vec2d b) { return a.x * b.x + a.y * b.y; }
static inline double v2d_cross(Vec2d a, Vec2d b) { return a.x * b.y - a.y * b.x; }
static inline double v2d_len2(Vec2d a) { return a.x * a.x + a.y * a.y; }
static inline double v2d_len(Vec2d a) { return sqrt(a.x * a.x + a.y * a.y); }
static inline Vec2d v2d_norm(Vec2d a) {
    double l = v2d_len(a);
    return l > 0.0 ? v2d(a.x / l, a.y / l) : v2d(0.0, 0.0);
}
// CCW rotation by angle (radians).
static inline Vec2d v2d_rot(Vec2d a, double ang) {
    double c = cos(ang), s = sin(ang);
    return v2d(a.x * c - a.y * s, a.x * s + a.y * c);
}
static inline Vec2d v2d_perp(Vec2d a) { return v2d(-a.y, a.x); } // CCW 90 deg

static inline Vec2f v2f(float x, float y) { Vec2f r = { x, y }; return r; }

static inline double wrap_angle(double a) { // to (-pi, pi]
    // Huge or non-finite input used to spin forever (a -= TAU stops changing a
    // above ~3.6e16, inf never shrinks): reduce it first. Below 1e5 the loops
    // below run exactly as before, so ordinary results are bit-identical.
    if (!(fabs(a) < 1e5)) {
        if (!isfinite(a)) return 0.0;
        a = fmod(a, SKY_TAU);
    }
    while (a > SKY_PI) a -= SKY_TAU;
    while (a <= -SKY_PI) a += SKY_TAU;
    return a;
}
static inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

#endif
