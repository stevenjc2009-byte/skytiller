// groundtex_geom.c - pure maths of the ground texture (no citro2d; host-tested).
#include <math.h>
#include "groundtex.h"
#include "planettex.h"
#include "../core/mathx.h"

#define GT_LOG2_TILE 7   // log2(GT_TILE)

int gt_layers(float scale, GtLayer out[2]) {
    double q = (double)GT_LOG2_TILE + (double)GT_CENTER - log2((double)scale), fl = floor(q), fr = q - fl;
    GtLayer a = { (int)fl, (float)(1.0 - fr) }, b = { (int)fl + 1, (float)fr };
    int n = 0;
    if (a.w >= 0.01f) out[n++] = a;
    if (b.w >= 0.01f) out[n++] = b;
    return n;
}

double gt_texel_px(int m, double scale) { return scale * ldexp(1.0, m - GT_LOG2_TILE); }

int gt_tiles(double radius, int m) {
    double n = floor(SKY_TAU * radius / ldexp(1.0, m) + 0.5);
    if (n < 1.0) n = 1.0;
    if (n > 1.0e9) n = 1.0e9;
    return (int)n;
}

// Every body has a row. Kinds: 0 soil, 1 regolith (grey dust and grit), 2 strata (layered rock),
// 3 ice, 4 blotch (patchy, no fine grain).
const GtKindRow g_gt_kinds[] = {
    { BODY_SUN, 4, "blotch" },       { BODY_MERCURY, 1, "regolith" }, { BODY_VENUS, 2, "strata" },
    { BODY_EARTH, 0, "soil" },       { BODY_MOON, 1, "regolith" },    { BODY_MARS, 2, "strata" },
    { BODY_PHOBOS, 1, "regolith" },  { BODY_DEIMOS, 1, "regolith" },  { BODY_JUPITER, 2, "strata" },
    { BODY_IO, 4, "blotch" },        { BODY_EUROPA, 3, "ice" },       { BODY_GANYMEDE, 3, "ice" },
    { BODY_CALLISTO, 1, "regolith" }, { BODY_SATURN, 2, "strata" },   { BODY_TITAN, 2, "strata" },
    { BODY_CERES, 1, "regolith" },   { BODY_VESTA, 1, "regolith" },   { BODY_EROS, 1, "regolith" },
};
const int g_gt_kind_rows = (int)(sizeof g_gt_kinds / sizeof g_gt_kinds[0]);

int gt_kind(int body) {
    for (int i = 0; i < g_gt_kind_rows; i++)
        if (g_gt_kinds[i].body == body) return g_gt_kinds[i].kind;
    return -1;   // no row: nothing is drawn (the test of every body catches it)
}

float gt_alpha(float rpx) { return (float)smoothstepd((double)PT_TEX_FADE0, (double)PT_TEX_FADE1, (double)rpx); }

int gt_plan(const PdView *v, double R, Vec2d rel, int m, double ang0, double step, const float *gr, int n,
            const float *lit, GtRect *out, int max) {
    double scale = (double)v->cam->scale, Pr = ldexp(1.0, m), per = (double)gt_tiles(R, m) / SKY_TAU;
    double half = 0.5 * step, ch = cos(half), sh2 = 2.0 * sin(half), dmax = (double)GT_SEAM_PX / step;
    int cnt = 0;
    for (int i = 0; i + 1 < n && cnt < max; i++) {
        double a0 = ang0 + (double)i * step, am = a0 + half, ca = cos(am), sa = sin(am);
        double h0 = R + (double)gr[i], h1 = R + (double)gr[i + 1], lo = h0 < h1 ? h0 : h1, hi = h0 < h1 ? h1 : h0;
        double rAxis = lo * ch, wc = sh2 * hi * scale, ul = -(a0 + step) * per, ur = -a0 * per, k, hh;
        float ux = (float)(ca * v->cs - sa * v->sn), uy = -(float)(ca * v->sn + sa * v->cs);   // "up" on screen
        float rot = atan2f(ux, -uy), rx = -uy, ry = ux, w, h, fv;
        Vec2f t = pd_proj(v, v2d(rel.x + rAxis * ca, rel.y + rAxis * sa));
        GtRect *o = &out[cnt];
        if (wc < 1e-3 || rAxis <= 0.0) continue;
        // Down the screen: far enough to leave it, or the seam limit.
        hh = 0.0;
        for (int c = 0; c < 4; c++) {
            double dx = (double)((c & 1 ? v->sw : 0.0f) - t.x), dy = (double)((c & 2 ? v->sh : 0.0f) - t.y);
            double d = -dx * (double)ux - dy * (double)uy;
            if (d > hh) hh = d;
        }
        hh += 2.0;
        if (hh <= 0.0) continue;
        o->fade = hh > dmax;
        if (o->fade) hh = dmax;
        w = (float)(wc + 2.0 * (double)GT_OVER);
        h = (float)hh;
        // On screen at all? (corners of the turned rectangle)
        {
            float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
            for (int c = 0; c < 4; c++) {
                float sx = (c & 1 ? 0.5f : -0.5f) * w, sy = c & 2 ? h : 0.0f;
                float px = t.x + rx * sx - ux * sy, py = t.y + ry * sx - uy * sy;   // right * sx + down * sy
                if (px < minx) minx = px;
                if (px > maxx) maxx = px;
                if (py < miny) miny = py;
                if (py > maxy) maxy = py;
            }
            if (maxx < 0.0f || minx > v->sw || maxy < 0.0f || miny > v->sh) continue;
        }
        k = (ur - ul) / wc;   // tiles per px along the top
        o->ua = ul - (double)GT_OVER * k;
        o->ub = ur + (double)GT_OVER * k;
        {
            double fu = floor(o->ua), vt = -rAxis / Pr, fvv = floor(vt);
            o->u0 = (float)(o->ua - fu);
            o->u1 = (float)(o->ub - fu);
            fv = (float)(vt - fvv);
            o->v0 = fv;
            o->v1 = fv + (float)(hh / (scale * Pr));
        }
        o->x = t.x;
        o->y = t.y;
        o->w = w;
        o->h = h;
        o->rot = rot;
        o->al = 0.30f + 0.70f * lit[i + 1];
        o->ar = 0.30f + 0.70f * lit[i];
        o->span = i;
        cnt++;
    }
    return cnt;
}
