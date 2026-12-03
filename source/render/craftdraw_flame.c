// craftdraw_flame.c - draws rocket exhaust (flame_geom.h): soft colour-blended slices, no sprite,
// so the edge is smooth at every zoom. Pass 0 = orange body in normal blend (reads against a
// bright sky), pass 1 = additive glow, core and shock diamonds.
#include <citro2d.h>
#include "craftdraw_int.h"
#include "flame_geom.h"
#include "../platform/timing.h"

typedef struct { Vec2f p[5]; uint32_t c[5]; } Row;

void cd_tri(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc) {
    if (!draw_reserve(1)) return;
    C2D_DrawTriangle(a.x, a.y, ca, b.x, b.y, cb, c.x, c.y, cc, 0.5f);
}

// A colour ramp along the plume.
typedef struct { float r0, g0, b0, r1, g1, b1, a; } Ramp;

static void body(const CdCtx *x, float lx, float ly, float sg, const FlameSlice *s, int n, const Ramp *k, float mid) {
    Row row[2];
    for (int i = 0; i <= n; i++) {
        Row *q = &row[i & 1], *o = &row[(i & 1) ^ 1];
        float t = (float)i / (float)n, a = k->a * s[i].a;
        uint32_t R = (uint32_t)(k->r0 + (k->r1 - k->r0) * t), G = (uint32_t)(k->g0 + (k->g1 - k->g0) * t),
                 B = (uint32_t)(k->b0 + (k->b1 - k->b0) * t);
        float yy = ly - sg * s[i].y;
        // Across: 0 at the edges, most of it half way in, all of it in the middle.
        q->p[0] = cd_pt(x, lx - s[i].l, yy);        q->c[0] = cd_rgba(R, G, B, 0.0f);
        q->p[1] = cd_pt(x, lx - s[i].l * 0.55f, yy); q->c[1] = cd_rgba(R, G, B, a * mid);
        q->p[2] = cd_pt(x, lx, yy);                 q->c[2] = cd_rgba(R, G, B, a);
        q->p[3] = cd_pt(x, lx + s[i].r * 0.55f, yy); q->c[3] = cd_rgba(R, G, B, a * mid);
        q->p[4] = cd_pt(x, lx + s[i].r, yy);        q->c[4] = cd_rgba(R, G, B, 0.0f);
        if (i == 0) continue;
        for (int j = 0; j < 4; j++) {
            // Split each cell along the diagonal that keeps left and right mirrored.
            if (j < 2) {
                cd_tri(o->p[j], o->c[j], o->p[j + 1], o->c[j + 1], q->p[j], q->c[j]);
                cd_tri(o->p[j + 1], o->c[j + 1], q->p[j + 1], q->c[j + 1], q->p[j], q->c[j]);
            } else {
                cd_tri(o->p[j], o->c[j], o->p[j + 1], o->c[j + 1], q->p[j + 1], q->c[j + 1]);
                cd_tri(o->p[j], o->c[j], q->p[j + 1], q->c[j + 1], q->p[j], q->c[j]);
            }
        }
    }
}

void cd_flame(const CdCtx *x, int pass, int share, float lx, float ly, float sg, float wn, float thr, float press, int srb,
              uint32_t seed) {
    FlameIn f = { wn, thr, flame_expand(press), srb, seed, (float)fmod(timing_seconds(), 512.0) };
    FlameSlice s[FL_SLICES + 1];
    float px = wn * x->scale, al = x->alpha, sea = 1.0f - f.ex;
    int dia, n = flame_slices(px, share, &dia);
    flame_outer(&f, s, n);
    if (pass == 0) {
        Ramp k = { 255, 178, 72, 214, 74, 30, (srb ? 0.95f : 0.45f + 0.4f * thr) * sea * sea * al };
        if (srb) { k.g0 = 196; k.b0 = 96; k.r1 = 236; k.g1 = 120; k.b1 = 60; }
        if (k.a > 0.01f) body(x, lx, ly, sg, s, n, &k, 0.8f);
        return;
    }
    {   // Additive body: orange in air, pale blue-white in vacuum.
        Ramp k = { 255, 170, 90, 200, 70, 24, 0 };
        k.r0 -= 60.0f * f.ex; k.g0 += 25.0f * f.ex; k.b0 += 165.0f * f.ex;
        k.r1 -= 110.0f * f.ex; k.g1 += 60.0f * f.ex; k.b1 += 216.0f * f.ex;
        k.a = (0.30f + 0.25f * thr) * (1.0f - 0.15f * f.ex) * al;
        if (srb) { k.r0 = 255; k.g0 = 190; k.b0 = 120; k.r1 = 220; k.g1 = 110; k.b1 = 60; }
        body(x, lx, ly, sg, s, n, &k, 0.7f - 0.15f * f.ex);
    }
    {   // Hot core.
        Ramp k = { 255, 250, 232, 255, 176, 84, (0.55f + 0.45f * thr) * al };
        k.b1 += 120.0f * f.ex; k.g1 += 30.0f * f.ex;
        flame_core(&f, s, n);
        body(x, lx, ly, sg, s, n, &k, 0.75f);
    }
    if (dia) {
        FlameDiamond d[FL_DIAMONDS];
        int m = flame_diamonds(&f, d);
        for (int i = 0; i < m; i++) {
            uint32_t c0 = cd_rgba(255, 244, 214, 0.75f * d[i].a * al), c1 = cd_rgba(255, 190, 110, 0.0f);
            Vec2f c = cd_pt(x, lx, ly - sg * d[i].y);
            Vec2f e[4] = { cd_pt(x, lx, ly - sg * (d[i].y - d[i].h)), cd_pt(x, lx + d[i].w, ly - sg * d[i].y),
                           cd_pt(x, lx, ly - sg * (d[i].y + d[i].h)), cd_pt(x, lx - d[i].w, ly - sg * d[i].y) };
            for (int j = 0; j < 4; j++) cd_tri(c, c0, e[j], c1, e[(j + 1) & 3], c1);
        }
    }
}
