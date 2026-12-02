// planetdraw_terrain.c - a body's ground: smooth terrain silhouette along the
// visible arc (soil / rock / deep bands, faint strata, no outlines) or a lit
// disc with an atmosphere halo when the whole body fits on screen.
#include "planetdraw_int.h"
#include "planettex.h"
#include "../gfx/draw.h"
#include "../sim/terrain.h"
#include "../core/mathx.h"

void pd_tri(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc) {
    if (!draw_reserve(1)) return;
    C2D_DrawTriangle(a.x, a.y, ca, b.x, b.y, cb, c.x, c.y, cc, 0.5f);
}

void pd_quad(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc, Vec2f d, uint32_t cd) {
    pd_tri(a, ca, b, cb, c, cc);
    pd_tri(a, ca, c, cc, d, cd);
}

// Zoom blend: 0 = far (planet seen as a whole), 1 = near (cross-section bands).
static float near_t(float scale) {
    return (float)smoothstepd(0.0015, 0.06, (double)scale);
}

typedef struct {
    double ca, sa, r;  // surface direction and radius (m)
    float lit;         // day/night factor
    Vec2f p[3];        // surface, soil bottom, rock bottom
    uint32_t c[2];     // band top colours (soil, rock)
    uint32_t cb[2];    // band bottom colours
    Vec2f st0, st1;    // strata line
} Sample;

// Coarse vertex (every 4th sample + both ends): atmosphere glow and the deep
// band, both drawn first with their tops hidden under the fine ground.
typedef struct {
    int i;             // sample index
    double top;        // min surface radius of the neighbouring samples (m)
    Vec2f pt, pb, pg;  // top, deep bottom, glow top
    uint32_t dt, db;   // deep band colours
} Coarse;

static Sample s_smp[PD_MAX_FINE + 1];
static Coarse s_crs[PD_MAX_FINE / 4 + 4];

static Vec2f at_r(const PdView *v, Vec2d rel, double ca, double sa, double r) {
    return pd_proj(v, v2d(rel.x + r * ca, rel.y + r * sa));
}

// Fine samples on the world-anchored grid: surface + soil bottom points, colours, strata.
static int fine_samples(const PdView *v, int body, Vec2d rel, Vec2d sunDir, float z, int strata,
                        double d1, double d2, int *k0out, int *ncout) {
    const Body *b = &g_bodies[body];
    double lo, hi, step, cs, sn, cd, sd, th = 1.4 / (double)v->cam->scale;
    int full = !pd_screen_arc(v, rel, &lo, &hi), k0, n, nc = 0, i;
    PdCol surf = pd_col(b->surface);
    // Far away the cut-away bands fade into the planet's own surface colour.
    PdCol rock = pd_mix(pd_mul(surf, 0.86f), pd_col(b->rock), z);
    PdCol deep = pd_mix(pd_mul(surf, 0.70f), pd_col(b->deep), z);
    // Under the sea the top soil is sand (blended in over the first few metres of depth).
    const PdCol sand = { 196.0f, 180.0f, 132.0f };
    double seaR = terrain_sea_level(body) > TERRAIN_NO_SEA ? b->radius + terrain_sea_level(body) : -1.0;
    if (th < 0.25) th = 0.25;
    n = pd_fine_grid(lo, hi, full, b->radius, v->cam->scale, &step, &k0);
    // Sample k at angle k * step; direction rotated incrementally (no sin/cos per sample).
    cs = cos((double)k0 * step); sn = sin((double)k0 * step);
    cd = cos(step); sd = sin(step);
    for (i = 0; i <= n; i++) {
        Sample *s = &s_smp[i];
        double ang = (double)(k0 + i) * step, t;
        s->ca = cs; s->sa = sn;
        t = cs * cd - sn * sd; sn = sn * cd + cs * sd; cs = t;
        s->r = b->radius + terrain_height(body, ang);
        float sh = terrain_shade(body, ang, 0.0), shr = terrain_shade(body, ang, d1 + 10.0);
        float lit = pd_lit(s->ca * sunDir.x + s->sa * sunDir.y, z);
        s->lit = lit;
        s->p[0] = at_r(v, rel, s->ca, s->sa, s->r);
        s->p[1] = at_r(v, rel, s->ca, s->sa, s->r - d1);
        PdCol sc = surf;
        if (s->r < seaR) sc = pd_mix(surf, sand, seaR - s->r >= 4.0 ? 1.0f : (float)((seaR - s->r) * 0.25));
        PdCol top = pd_mul(sc, lit * (0.96f + 0.12f * sh));
        PdCol soilB = pd_mix(pd_mul(sc, lit * 0.80f), rock, 0.35f * z);
        PdCol rockT = pd_mul(rock, lit * (0.92f + 0.12f * shr));
        PdCol rockB = pd_mix(pd_mul(rock, lit * 0.9f), pd_mul(deep, lit), 0.6f);
        s->c[0] = pd_u32(top, 1.0f);   s->cb[0] = pd_u32(soilB, 1.0f);
        s->c[1] = pd_u32(rockT, 1.0f); s->cb[1] = pd_u32(rockB, 1.0f);
        if (strata && (k0 + i) % 2 == 0) {
            double rs = s->r - d1 - (d2 - d1) * (0.45 + 0.1 * (double)shr);
            s->st0 = at_r(v, rel, s->ca, s->sa, rs);
            s->st1 = at_r(v, rel, s->ca, s->sa, rs - th);
        }
        if (i == 0 || i == n || (k0 + i) % 4 == 0) s_crs[nc++].i = i;
    }
    *k0out = k0;
    *ncout = nc;
    return n;
}

// Coarse tops sit on the lowest surface of the two neighbouring spans, so the
// straight top edge stays under the ground.
static void coarse_vertices(const PdView *v, int body, Vec2d rel, int nc, float z, double d2, double d3,
                            double atmoH) {
    const Body *b = &g_bodies[body];
    PdCol deep = pd_mix(pd_mul(pd_col(b->surface), 0.70f), pd_col(b->deep), z);
    int g, i;
    for (g = 0; g < nc; g++) {
        Coarse *c = &s_crs[g];
        const Sample *s = &s_smp[c->i];
        int a = s_crs[g > 0 ? g - 1 : 0].i, e = s_crs[g + 1 < nc ? g + 1 : nc - 1].i;
        double top = s_smp[a].r, bot, span;
        for (i = a + 1; i <= e; i++)
            if (s_smp[i].r < top) top = s_smp[i].r;
        c->top = top;
        // From the local ground (not the base radius: highlands collapsed the band to nothing).
        bot = d3 >= b->radius ? 0.0 : top - d3;
        if (bot < 0.0) bot = 0.0;
        c->pt = at_r(v, rel, s->ca, s->sa, top);
        c->pb = at_r(v, rel, s->ca, s->sa, bot);
        if (atmoH > 0.0) c->pg = at_r(v, rel, s->ca, s->sa, top + atmoH);
        // Deep gradient: deepT at the rock bottom -> deepB at the bottom, extended up to `top`.
        PdCol deepT = pd_mul(deep, s->lit * 0.95f), deepB = pd_mul(deep, s->lit * 0.38f);
        span = top - d2 - bot;
        c->dt = pd_u32(span > 0.0 ? pd_mix(deepB, deepT, (float)(1.0 + d2 / span)) : deepT, 1.0f);
        c->db = pd_u32(deepB, 1.0f);
    }
}

// Rock bottom: never above the deep band's straight top edge (no sky gaps on steep slopes).
static void rock_bottoms(const PdView *v, Vec2d rel, int nc, double d2) {
    double px1 = 1.0 / (double)v->cam->scale;
    for (int g = 0; g + 1 < nc; g++) {
        const Coarse *A = &s_crs[g], *B = &s_crs[g + 1];
        double ax = A->top * s_smp[A->i].ca, ay = A->top * s_smp[A->i].sa;
        double dx = B->top * s_smp[B->i].ca - ax, dy = B->top * s_smp[B->i].sa - ay;
        double num = ax * dy - ay * dx;
        for (int i = A->i; i <= B->i; i++) {
            Sample *s = &s_smp[i];
            double rb = s->r - d2, den = s->ca * dy - s->sa * dx;
            if (fabs(den) > 1e-12 * fabs(num)) {
                double rc = num / den - px1;
                if (rc < rb) rb = rc;
            }
            if (rb < 0.0) rb = 0.0;
            s->p[2] = at_r(v, rel, s->ca, s->sa, rb);
        }
    }
}

void pd_draw_body_arc(const PdView *v, int body, Vec2d rel, Vec2d sunDir, float skyT) {
    const Body *b = &g_bodies[body];
    const Camera *cam = v->cam;
    double d1, d2, d3, reach = 0.5 * sqrt((double)(v->sw * v->sw + v->sh * v->sh)) / (double)cam->scale;
    double atmoH = b->atmoHeight > 0.0 ? b->atmoHeight * 0.7 : 0.0;
    int k0, n, nc, i, g;
    float z = near_t(cam->scale);
    // Strata fade in with the zoom blend (no pop at z = 0.5).
    float stA = 0.55f * z * (float)smoothstepd(0.5, 0.75, (double)z);
    int strata = stA > 0.01f;
    pd_band_depths(cam->scale, &d1, &d2);
    d3 = d2 + 2.5 * reach;
    if (d3 > b->radius) d3 = b->radius;
    if (d2 > d3) d2 = d3;
    n = fine_samples(v, body, rel, sunDir, z, strata, d1, d2, &k0, &nc);
    coarse_vertices(v, body, rel, nc, z, d2, d3, atmoH);
    rock_bottoms(v, rel, nc, d2);
    // Atmosphere glow above the ground (horizon haze / limb seen from orbit).
    if (atmoH > 0.0) {
        PdCol glowC = pd_col(b->skyLow);
        uint32_t g0 = pd_u32(glowC, 0.12f + 0.55f * skyT), g1 = pd_u32(glowC, 0.0f);
        for (g = 0; g + 1 < nc; g++)
            pd_quad(s_crs[g].pt, g0, s_crs[g].pg, g1, s_crs[g + 1].pg, g1, s_crs[g + 1].pt, g0);
    }
    for (g = 0; g + 1 < nc; g++) {
        const Coarse *A = &s_crs[g], *B = &s_crs[g + 1];
        pd_quad(A->pt, A->dt, B->pt, B->dt, B->pb, B->db, A->pb, A->db);
    }
    for (i = 0; i < n; i++) {
        const Sample *a = &s_smp[i], *c = &s_smp[i + 1];
        for (int k = 0; k < 2; k++)
            pd_quad(a->p[k], a->c[k], c->p[k], c->c[k], c->p[k + 1], c->cb[k], a->p[k + 1], a->cb[k]);
    }
    if (strata) {
        PdCol rock = pd_mix(pd_mul(pd_col(b->surface), 0.86f), pd_col(b->rock), z);
        uint32_t c0 = pd_u32(pd_mul(rock, 0.78f), stA);
        for (i = (k0 % 2 == 0) ? 0 : 1; i + 2 <= n; i += 2)
            pd_quad(s_smp[i].st0, c0, s_smp[i + 2].st0, c0, s_smp[i + 2].st1, c0, s_smp[i].st1, c0);
    }
    if (terrain_sea_level(body) > TERRAIN_NO_SEA) {   // Earth: the sea over every low span
        double Rs = b->radius + terrain_sea_level(body);
        for (i = 0; i < n; i++) {
            const Sample *a = &s_smp[i], *c = &s_smp[i + 1];
            if (a->r >= Rs && c->r >= Rs) continue;
            pd_sea_span(v, a->r, c->r, Rs, a->p[0], c->p[0], at_r(v, rel, a->ca, a->sa, Rs),
                        at_r(v, rel, c->ca, c->sa, Rs), 0.5f * (a->lit + c->lit));
        }
    }
}

void pd_draw_body_disc(const PdView *v, int body, Vec2d rel, Vec2d sunDir, float alpha) {
    const Body *b = &g_bodies[body];
    const Camera *cam = v->cam;
    Vec2f c = pd_proj(v, rel);
    float rpx = (float)b->radius * cam->scale;
    int n = (int)(rpx * 0.5f), i;
    PdCol col = pd_col(b->mapColor), glowC = pd_col(b->skyLow);
    float atmoPx = (float)(b->atmoHeight * 0.8) * cam->scale;
    if (rpx < 0.6f) {
        draw_rect(c.x - 0.6f, c.y - 0.6f, 1.2f, 1.2f, pd_u32(col, alpha));
        return;
    }
    if (n < 10) n = 10;
    if (n > 56) n = 56;
    if (b->atmoHeight > 0.0 && atmoPx < 2.5f) atmoPx = 2.5f;
    float step = 6.2831853f / (float)n;
    // Screen-space Sun direction (world -> screen: rotate by -rot, flip y).
    float sx = (float)(sunDir.x * v->cs - sunDir.y * v->sn), sy = -(float)(sunDir.x * v->sn + sunDir.y * v->cs);
    Vec2f prev = v2f(c.x + rpx, c.y), prevG = v2f(c.x + rpx + atmoPx, c.y);
    float prevL = pd_lit((double)sx, 0.0f);
    // Face fully lit, one flat colour (no terminator through the middle): the soft rim
    // shadow and the texture come from planettex_draw() below.
    uint32_t cc = pd_u32(col, alpha);
    for (i = 1; i <= n; i++) {
        float a = step * (float)i, ca = cosf(a), sa = sinf(a);
        Vec2f p = v2f(c.x + rpx * ca, c.y + rpx * sa);
        Vec2f pg = v2f(c.x + (rpx + atmoPx) * ca, c.y + (rpx + atmoPx) * sa);
        float l = pd_lit((double)(ca * sx + sa * sy), 0.0f);
        pd_tri(c, cc, prev, cc, p, cc);
        if (b->atmoHeight > 0.0) {
            uint32_t g0 = pd_u32(glowC, 0.65f * prevL * alpha), g1 = pd_u32(glowC, 0.65f * l * alpha);
            pd_quad(prev, g0, prevG, pd_u32(glowC, 0.0f), pg, pd_u32(glowC, 0.0f), p, g1);
        }
        prev = p; prevG = pg; prevL = l;
    }
    // Texture rotation = screen angle of the world +x axis (world-anchored, turns with the camera).
    planettex_draw(body, c.x, c.y, rpx, sx, sy, atan2f(-(float)v->sn, (float)v->cs), alpha);
}
