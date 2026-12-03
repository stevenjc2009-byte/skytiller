// groundtex_geom.c - pure maths of the ground texture (no citro2d; host-tested).
#include <math.h>
#include "groundtex.h"
#include "planettex.h"
#include "../core/mathx.h"

void gt_level(float scale, double *texel, float *fine) {
    *texel = ldexp(1.0, (int)ceil(log2(2.0 / (double)scale)));
    *fine = (float)smoothstepd(2.0, 2.6, *texel * (double)scale);   // 2 .. 4 px
}

int gt_columns(double radius, double texel) {
    double n = floor(SKY_TAU * radius / (texel * (double)GT_N) + 0.5);
    if (n < 1.0) n = 1.0;
    if (n > 3.0e7) n = 3.0e7;
    return (int)n * (GT_N / GT_COL);
}

int gt_kind(int body) {
    switch (body) {
    case BODY_EARTH: return 0;
    case BODY_VENUS: case BODY_MARS: case BODY_JUPITER: case BODY_SATURN: case BODY_TITAN: return 2;
    case BODY_EUROPA: case BODY_GANYMEDE: return 3;
    case BODY_IO: case BODY_SUN: return 4;
    default: return 1;   // Mercury, Moon, Phobos, Deimos, Callisto
    }
}

float gt_alpha(float rpx) { return (float)smoothstepd((double)PT_TEX_FADE0, (double)PT_TEX_FADE1, (double)rpx); }

float gt_strip_w(double dA, double r, double scale) { return (float)(dA * r * scale) + GT_OVER; }

double gt_low(const float *g, int n, double f0, double f1) {
    double lo = 1e30;
    for (int e = 0; e < 2; e++) {
        double f = clampd(e ? f1 : f0, 0.0, (double)(n - 1));
        int i = (int)f;
        if (i > n - 2) i = n - 2;
        double h = (double)g[i] + ((double)g[i + 1] - (double)g[i]) * (f - (double)i);
        if (h < lo) lo = h;
    }
    for (int i = (int)ceil(f0); i <= (int)floor(f1); i++)
        if (i >= 0 && i < n && (double)g[i] < lo) lo = (double)g[i];
    return lo;
}
