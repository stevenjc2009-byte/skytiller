// plasma_geom.c - see plasma_geom.h.
#include <math.h>
#include "plasma_geom.h"
#include "../core/mathx.h"
#include "../core/vec.h"

static float sm(float e0, float e1, float v) {
    float t = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float gasnoise(uint32_t seed, float x) {
    float k = floorf(x), f = x - k, a, b;
    uint32_t i = (uint32_t)(int32_t)k;
    a = (float)(hash32(i * 2654435761u ^ seed) & 1023u) * (1.0f / 1023.0f);
    b = (float)(hash32((i + 1u) * 2654435761u ^ seed) & 1023u) * (1.0f / 1023.0f);
    f = f * f * (3.0f - 2.0f * f);
    return a + (b - a) * f;
}

#define FRONT 6     // rows ahead of the peak

PlasmaPt plasma_pt(const PlasmaIn *in, int col, int row) {
    float u = 2.0f * (float)col / (float)PLG_COLS - 1.0f, u2 = u * u;
    float H = fmaxf(in->half, 0.5f) * (1.25f + 0.25f * in->k), d, w, bow, r, tail, ahead;
    PlasmaPt p;
    ahead = H * (0.35f + 0.35f * in->k);   // soft glow ahead of the craft
    tail = in->len + H * (1.5f + 3.5f * in->k);
    tail *= 0.9f + 0.2f * gasnoise(in->seed, in->time * 5.0f);
    if (row <= FRONT) {
        r = (float)row / (float)FRONT;               // 0 far ahead, 1 at the peak
        d = -ahead * (1.0f - r);
        p.a = r * r * (3.0f - 2.0f * r);
        p.hot = 0.55f + 0.45f * r;
        w = 0.8f + 0.2f * r;
    } else {
        r = (float)(row - FRONT) / (float)(PLG_ROWS - FRONT);   // 0 at the peak, 1 end of the wake
        d = tail * powf(r, 1.6f);
        p.a = (1.0f - sm(0.0f, 0.45f, r)) * 0.55f + 0.45f * (1.0f - sm(0.0f, 1.0f, r));
        p.hot = (1.0f - r) * (1.0f - r);
        w = 1.0f + 0.22f * sm(0.0f, 0.35f, r) - 0.75f * sm(0.25f, 1.0f, r);
    }
    // The shock bends back round the craft; the wake straightens out.
    bow = 0.75f * H * u2 * (row <= FRONT ? 1.0f : 1.0f - sm(0.0f, 0.9f, r));
    p.fwd = 0.12f * H - d - bow;
    p.side = u * H * w;
    p.a *= (1.0f - u2) * (1.0f - u2);      // brightest in the middle, gone at the sides
    if (row > FRONT)                       // lumps of glowing gas running back down the wake
        p.a *= 1.0f - sm(0.0f, 0.3f, r) * 0.6f *
                          gasnoise(in->seed + (uint32_t)col * 7919u, d * 0.9f / H - in->time * 14.0f);
    p.a *= 0.35f + 0.65f * in->k;
    return p;
}
