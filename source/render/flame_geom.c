// flame_geom.c - see flame_geom.h.
#include <math.h>
#include "flame_geom.h"
#include "../core/mathx.h"
#include "../core/vec.h"

static float st(float e0, float e1, float v) {
    float t = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Smooth 1D noise -1..1.
static float noise(uint32_t seed, float x) {
    float k = floorf(x), f = x - k, a, b;
    uint32_t i = (uint32_t)(int32_t)k;
    a = (float)(hash32(i * 2654435761u ^ seed) & 1023u) * (2.0f / 1023.0f) - 1.0f;
    b = (float)(hash32((i + 1u) * 2654435761u ^ seed) & 1023u) * (2.0f / 1023.0f) - 1.0f;
    f = f * f * (3.0f - 2.0f * f);
    return a + (b - a) * f;
}

float flame_expand(float pressure) {
    if (pressure >= 1.0f) return 0.0f;
    if (pressure < 1e-4f) return 1.0f;
    return clampf(-log10f(pressure) / 3.2f, 0.0f, 1.0f);
}

float flame_length(const FlameIn *f) {
    float sea = f->srb ? 10.5f : 3.0f + 6.0f * f->thr, vac = f->srb ? 13.0f : 5.0f + 8.0f * f->thr;
    // The whole flame breathes a little (wall clock, so it never strobes under time warp).
    return f->wn * (sea + (vac - sea) * f->ex) * (0.97f + 0.05f * noise(f->seed, f->time * 9.0f));
}

// Edge wobble of one side: lumps that form at the bell and run down the plume.
static float lump(const FlameIn *f, float y, int side) {
    float k = y / f->wn;
    return noise(f->seed + (side ? 7919u : 104729u), k * 1.3f - f->time * 11.0f) * 0.65f +
           noise(f->seed + (side ? 15485863u : 32452843u), k * 3.1f - f->time * 19.0f) * 0.35f;
}

void flame_outer(const FlameIn *f, FlameSlice *s, int n) {
    float L = flame_length(f), h0 = 0.5f * f->wn, fat = f->srb ? 1.35f : 1.0f;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / (float)n, sea, vac, w, amp, a;
        s[i].y = t * L;
        // Thick air: swells a touch, then a long taper. Thin air: opens like a bell, round end.
        sea = (1.0f + 0.35f * (fat - 0.4f) * st(0.0f, 0.35f, t)) * powf(1.0f - t, 0.62f);
        vac = (1.0f + 5.2f * powf(t, 0.62f)) * sqrtf(1.0f - t * t);
        w = h0 * (sea + (vac - sea) * f->ex);
        amp = (0.10f + 0.42f * t) * st(0.0f, 0.12f, t) * (1.0f - 0.85f * f->ex);
        s[i].l = w * (1.0f + amp * lump(f, s[i].y, 0));
        s[i].r = w * (1.0f + amp * lump(f, s[i].y, 1));
        a = 1.0f - st(0.35f, 1.0f, t);
        a += ((1.0f - t) * (1.0f - t) * (1.0f - 0.45f * t) - a) * f->ex;
        s[i].a = a;
    }
}

void flame_core(const FlameIn *f, FlameSlice *s, int n) {
    float L = flame_length(f) * (f->srb ? 0.72f : 0.52f) * (1.0f - 0.35f * f->ex), h0 = 0.5f * f->wn;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / (float)n, w;
        s[i].y = t * L;
        w = h0 * 0.86f * powf(1.0f - t, 0.7f) * (1.0f + 0.5f * f->ex * t);
        s[i].l = w * (1.0f + 0.16f * t * (1.0f - f->ex) * lump(f, s[i].y, 0));
        s[i].r = w * (1.0f + 0.16f * t * (1.0f - f->ex) * lump(f, s[i].y, 1));
        s[i].a = (1.0f - st(0.25f, 1.0f, t)) * (1.0f - 0.45f * f->ex);
    }
}

int flame_slices(float px, int share, int *dia) {
    int n = px > 10.0f ? FL_SLICES : px > 3.0f ? 9 : 6, m = share / 24;
    if (n > m) n = m < 2 ? 2 : m;
    *dia = px > 4.0f && share >= 24 * n + 4 * FL_DIAMONDS;
    return n;
}

int flame_diamonds(const FlameIn *f, FlameDiamond *d) {
    float vis = (1.0f - st(0.25f, 0.6f, f->ex)) * st(0.35f, 0.7f, f->thr), gap, Lc;
    if (f->srb || vis < 0.02f) return 0;
    gap = f->wn * (0.85f + 1.1f * f->ex) * (0.75f + 0.25f * f->thr);
    Lc = flame_length(f) * 0.8f;
    for (int k = 0; k < FL_DIAMONDS; k++) {
        float y = gap * ((float)k + 0.75f), fade = 1.0f - y / Lc;
        if (fade <= 0.05f) return k;
        d[k].y = y;
        d[k].w = f->wn * 0.36f * (0.45f + 0.55f * fade);
        d[k].h = gap * 0.46f;
        d[k].a = vis * fade * (0.85f + 0.15f * noise(f->seed + (uint32_t)k * 977u, f->time * 13.0f));
    }
    return FL_DIAMONDS;
}
