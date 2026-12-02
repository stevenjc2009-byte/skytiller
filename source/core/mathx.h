// mathx.h - small scalar helpers (interpolation, integer hashing). Header-only.
#ifndef SKY_MATHX_H
#define SKY_MATHX_H

#include <stdint.h>
#include <math.h>

static inline double lerpd(double a, double b, double t) { return a + (b - a) * t; }

// Cubic smoothstep on t already in [0,1] and its derivative.
static inline double smooth01(double t) { return t * t * (3.0 - 2.0 * t); }
static inline double smooth01_d(double t) { return 6.0 * t * (1.0 - t); }

// Classic smoothstep(e0, e1, x) with clamping.
static inline double smoothstepd(double e0, double e1, double x) {
    double t = (x - e0) / (e1 - e0);
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    return smooth01(t);
}

// Good avalanche 32-bit integer hash (lowbias32).
static inline uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
static inline uint32_t hash32_2(uint32_t a, uint32_t b) { return hash32(a ^ hash32(b + 0x9e3779b9U)); }

// Hash -> [0,1) and [-1,1).
static inline double hash_unit(uint32_t h) { return (double)(h >> 8) * (1.0 / 16777216.0); }
static inline double hash_signed(uint32_t h) { return hash_unit(h) * 2.0 - 1.0; }

#endif
