// craftdraw_dep.c - deployed looks of the power / mining / utility parts: solar wings
// unfolding segment by segment, the drill shaft reaching down and spinning, lamp glow
// and light cone (strong at night, faint by day), RCS cold-gas puffs, and the flag on
// its mast (waves in the air-relative wind, hangs limp in vacuum). Sprites come from
// tools/art/p_new.py EXTRAS (solar_panel, drill_bit_0/1, drill_tip).
#include "craftdraw_int.h"
#include "fx_int.h"
#include "planetdraw_int.h"
#include "../core/mathx.h"
#include "../sim/bodies.h"
#include "../sim/resources.h"
#include "../sim/terrain.h"
#include "../platform/timing.h"

static float dep_clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static float dep_smooth(float e0, float e1, float v) {
    float t = dep_clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Grey level k (0..1) applied to a tint.
static uint32_t dep_shade(uint32_t tint, float k) {
    uint32_t g = (uint32_t)(dep_clamp(k, 0.0f, 1.0f) * 255.0f);
    return cd_mul(tint, RGB(g, g, g));
}

// Sun direction in the craft frame (unit) and 0..1 how much sunlight reaches the craft.
// Builder (CD_LOCAL): a fixed sun from the upper right.
static float dep_sun(const CdCtx *x, Vec2f *local) {
    const Craft *c = x->c;
    Vec2d s, l;
    double len;
    if ((x->flags & CD_LOCAL) || c->soi < 0 || c->soi >= BODY_COUNT) {
        *local = v2f(0.6f, 0.8f);
        return 1.0f;
    }
    s = v2d_sub(body_pos(BODY_SUN, x->t), c->pos);
    len = v2d_len(s);
    if (len < 1.0) { *local = v2f(0.0f, 1.0f); return 1.0f; }
    l = v2d_rot(v2d_scale(s, 1.0 / len), -c->rot);
    *local = v2f((float)l.x, (float)l.y);
    return res_sunlight(c->soi, c->pos, x->t) > 0.0 ? 1.0f : 0.0f;
}

// 0 = night .. 1 = day where the craft is (shadowed in orbit counts as night).
static float dep_day(const CdCtx *x) {
    const Craft *c = x->c;
    Vec2f sl;
    Vec2d up, sun, bp;
    double r, alt;
    float lit = dep_sun(x, &sl), surf;
    if ((x->flags & CD_LOCAL) || c->soi <= BODY_SUN || c->soi >= BODY_COUNT) return lit;
    if (lit <= 0.0f) return 0.0f;
    bp = body_pos(c->soi, x->t);
    up = v2d_sub(c->pos, bp);
    r = v2d_len(up);
    if (r < 1.0) return lit;
    up = v2d_scale(up, 1.0 / r);
    sun = v2d_norm(v2d_sub(body_pos(BODY_SUN, x->t), c->pos));
    alt = r - g_bodies[c->soi].radius;
    // Near the ground the terminator decides; high up, only the shadow does.
    surf = pd_day_factor(v2d_dot(up, sun));
    {
        float hi = dep_smooth(0.0f, 1.0f, (float)(alt / (g_bodies[c->soi].radius * 0.3)));
        return surf + (1.0f - surf) * hi;
    }
}

// Local "down" for hanging cloth: toward the SOI body (craft -y in the builder).
static Vec2f dep_down(const CdCtx *x) {
    const Craft *c = x->c;
    Vec2d up, l;
    double r;
    if ((x->flags & CD_LOCAL) || c->soi < 0 || c->soi >= BODY_COUNT) return v2f(0.0f, -1.0f);
    up = v2d_sub(c->pos, body_pos(c->soi, x->t));
    r = v2d_len(up);
    if (r < 1.0) return v2f(0.0f, -1.0f);
    l = v2d_rot(v2d_scale(up, -1.0 / r), -c->rot);
    return v2f((float)l.x, (float)l.y);
}

// Two-triangle quad with per-corner colours (a-b near edge, d-c far edge).
static void dep_quad(Vec2f a, Vec2f b, Vec2f c, Vec2f d, uint32_t ca, uint32_t cb, uint32_t cc, uint32_t cdc) {
    if (!draw_reserve(2)) return;
    C2D_DrawTriangle(a.x, a.y, ca, b.x, b.y, cb, c.x, c.y, cc, 0.5f);
    C2D_DrawTriangle(a.x, a.y, ca, c.x, c.y, cc, d.x, d.y, cdc, 0.5f);
}

// ---- solar wing / array ----------------------------------------------------
// Accordion of 1 m panels out from the part's outer edge to deployLen * anim. While
// folding, every other panel faces away (darker); open panels brighten with the Sun on
// their outward face (the same rule as res_panel_factor) and catch a moving glint.
void cd_draw_solar(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, L = d->deployLen * dep_smooth(0.0f, 1.0f, p->anim), pw, ph, x0, cosA, lit, k;
    int n, i, spr = cd_sprite("solar_panel");
    Vec2f sl;
    if (L < 0.04f) return;
    n = (int)(d->deployLen + 0.5f);
    if (n < 1) n = 1;
    pw = L / (float)n;                                    // projected width of one panel
    cosA = dep_clamp(pw / (d->deployLen / (float)n), 0.0f, 1.0f);
    ph = d->h * 0.85f;
    x0 = p->x + dir * d->w * 0.5f;
    lit = dep_sun(x, &sl) * dep_clamp(sl.x * dir, 0.0f, 1.0f);
    k = 0.62f + 0.38f * lit;
    for (i = 0; i < n; i++) {
        // Folded: odd panels tilt away from the light (darker); flat when open.
        float face = (i & 1) ? 0.45f + 0.55f * cosA : 1.0f;
        float lx = x0 + dir * pw * (float)i;
        cd_box(x, spr, lx, p->y, pw, ph, 0.0f, 0.5f, p->flip, dep_shade(tint, k * face), 0.0f);
    }
    // Hinge lines between panels and the boom along the middle (arrays).
    {
        float thk = 0.06f * x->scale;
        if (thk < 1.0f) thk = 1.0f;
        for (i = 1; i < n && pw * x->scale > 2.0f; i++) {
            Vec2f a = cd_pt(x, x0 + dir * pw * (float)i, p->y + ph * 0.5f);
            Vec2f b = cd_pt(x, x0 + dir * pw * (float)i, p->y - ph * 0.5f);
            draw_line(a.x, a.y, b.x, b.y, thk, cd_mul(RGB(70, 74, 82), tint));
        }
        if (d->deployLen > 4.0f) {
            Vec2f a = cd_pt(x, x0, p->y), b = cd_pt(x, x0 + dir * L, p->y);
            draw_line(a.x, a.y, b.x, b.y, thk * 1.6f, cd_mul(RGB(150, 154, 160), tint));
        }
    }
    // Glint sliding along the open wing when the Sun is on it.
    // Fades in as the wing locks open and the Sun comes round, and in / out at each end
    // of its slide, so it never pops on or jumps back to the hinge.
    if (!(x->flags & CD_LOCAL)) {
        float u = (float)fmod(timing_seconds() * 0.12 + (double)p->x * 0.37, 1.0);
        float ga = 0.35f * lit * dep_smooth(0.9f, 1.0f, p->anim) * dep_smooth(0.2f, 0.4f, lit) * sinf(3.14159265f * u);
        Vec2f g = cd_pt(x, x0 + dir * L * u, p->y + ph * 0.2f);
        float r = ph * 0.9f * x->scale / 64.0f;
        if (r * 64.0f > 2.0f && ga > 0.004f) {
            fx_blend_add(1);
            draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, g.x, g.y, 0.5f, 0.5f, 0.0f, r, r * 0.6f,
                        cd_rgba(200, 225, 255, ga), false);
            fx_blend_add(0);
        }
    }
}

// ---- drill -----------------------------------------------------------------
// How far (m) the ground is below the drill housing along the shaft; 1e9 = no ground in reach.
static float drill_ground(const CdCtx *x, float bx, float bottom, float reach) {
    const Craft *c = x->c;
    double lo = 0.0, hi = (double)reach, g;
    Vec2d r;
    int k;
    if ((x->flags & CD_LOCAL) || c->soi <= BODY_SUN || c->soi >= BODY_COUNT) return 1e9f;
    for (k = 0; k < 7; k++) {   // the ground is a surface crossed once along the shaft: bisect
        double m = k == 0 ? hi : 0.5 * (lo + hi);
        r = v2d_sub(craft_local_to_world(c, v2f(bx, bottom - (float)m)), body_pos(c->soi, x->t));
        g = v2d_len(r) - g_bodies[c->soi].radius - terrain_height(c->soi, atan2(r.y, r.x));
        if (k == 0) {
            if (g > 0.0) return 1e9f;   // the tip does not reach the ground
            continue;
        }
        if (g > 0.0) lo = m; else hi = m;
    }
    return (float)(0.5 * (lo + hi));
}

// Shaft of auger tiles from the housing down to the tip, reaching deployLen * anim below the part.
// Running (open and on): the two flute phases alternate so it reads as spinning, the shaft trembles
// and works slowly deeper and back; everything below the ground line is hidden, dust stands there.
void cd_draw_drill(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, L = d->deployLen * dep_smooth(0.0f, 1.0f, p->anim);
    float bw = (d->w - 0.072f) * 0.84f * 0.85f, th = bw * 2.0f, tip = bw;
    float bx = p->x + dir * 0.027f, bottom = p->y - d->h * 0.5f, ty, vis, gnd;
    int run = (p->state & PS_DEPLOYED) && p->anim >= 1.0f && !(x->flags & CD_LOCAL);
    // Spin, shake and dust run on wall time (sim time under time warp strobes them) and hold
    // still while the sim is frozen (pause): sampled only when the world time moved.
    static double s_lastT = -1.0, s_wall = 0.0;
    int ph, s0 = cd_sprite("drill_bit_0"), s1 = cd_sprite("drill_bit_1"), st = cd_sprite("drill_tip"), i;
    if (x->t != s_lastT) { s_lastT = x->t; s_wall = timing_seconds(); }
    ph = run ? (int)(s_wall * 14.0) & 1 : 0;
    if (L < 0.03f) return;
    if (run) {
        float w = (float)fmod(s_wall, 60.0);
        bx += 0.014f * sinf(w * 41.0f) + 0.008f * sinf(w * 67.0f);            // tremble
        L += -0.10f * d->deployLen * (0.5f + 0.5f * cosf(w * 1.25f))          // slow bite, 5 s in and out
             + 0.012f * sinf(w * 53.0f);
    }
    gnd = drill_ground(x, bx, bottom, L);
    vis = gnd < L ? gnd : L;                               // shaft length above the ground
    ty = bottom - L + tip;                                 // top of the tip
    for (i = 0; i < 12; i++) {
        float y0 = ty + th * (float)i, cut;                // y0 = bottom edge of this tile
        if (y0 > bottom + 0.1f) break;
        cut = (bottom - vis - y0) / th;                    // share of the tile under the ground
        if (cut >= 1.0f) continue;
        if (cut < 0.0f) cut = 0.0f;
        cd_box_rows(x, ((i + ph) & 1) ? s1 : s0, 0.0f, 1.0f - cut, bx, y0 + th * cut, bw, th * (1.0f - cut),
                    0.5f, 1.0f, p->flip, tint, 0.0f);
    }
    {
        float cut = (L - vis) / tip;
        if (cut < 1.0f)
            cd_box_rows(x, st, 0.0f, 1.0f - cut, bx, bottom - L + tip * cut, bw, tip * (1.0f - cut), 0.5f, 1.0f,
                        ph ? !p->flip : p->flip, tint, 0.0f);
    }
    if (run && gnd < L) {                                  // dust and thrown chips at the hole
        Vec2f g = cd_pt(x, bx, bottom - gnd), dn = cd_dir(x, 0.0f, -1.0f), rt = cd_dir(x, 1.0f, 0.0f);
        float f = 0.8f + 0.4f * (float)hash_unit(hash32((uint32_t)(s_wall * 20.0) ^ (uint32_t)p->def));
        float r = bw * 1.6f * f * x->scale / 64.0f;
        if (r * 64.0f > 2.0f)
            draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, g.x, g.y, 0.5f, 0.5f, x->srot, r * 2.2f, r * 0.8f,
                        cd_rgba(150, 128, 104, 0.6f), false);
        for (i = 0; i < 6; i++) {
            double ct = s_wall * 1.6 + (double)i * 0.1667;
            uint32_t h = hash32((uint32_t)ct * 131u + (uint32_t)i * 17u + (uint32_t)p->def);
            float u = (float)(ct - floor(ct)), v = ((i & 1) ? 1.0f : -1.0f) * (0.4f + 0.8f * (float)hash_unit(h));
            float lx = v * bw * 2.2f * u, ly = bw * 3.0f * (u - u * u) * (0.6f + 0.8f * (float)hash_unit(h + 7u));
            float cr = bw * 0.10f * x->scale;
            if (cr < 0.7f) cr = 0.7f;
            draw_circle(g.x + (rt.x * lx - dn.x * ly) * x->scale, g.y + (rt.y * lx - dn.y * ly) * x->scale, cr,
                        cd_rgba(118, 100, 82, 0.9f * (1.0f - u)));
        }
    }
}

// ---- antennas --------------------------------------------------------------
// Closed: the caller draws the folded body. Opening (anim 0..1): the mast telescopes up / the arm
// swings out, then the dish spreads. Closing plays it backwards.
int cd_draw_antenna(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, e = dep_smooth(0.0f, 1.0f, p->anim), top = p->y + d->h * 0.5f;
    float bot = p->y - d->h * 0.5f, e1 = dep_smooth(0.0f, 0.6f, p->anim), e2 = dep_smooth(0.45f, 1.0f, p->anim);
    int body = cd_part_sprite(p->def);
    if (p->anim <= 0.001f) return 0;
    if (p->def == P_ANT_WHIP) {   // mast slides up out of the tube, drawn behind it
        cd_box(x, cd_sprite("ant_whip_mast"), p->x + dir * 0.015f, top - 0.12f, 0.12f, d->deployLen * e + 0.05f,
               0.5f, 1.0f, p->flip, tint, 0.0f);
        return 0;
    }
    if (p->def == P_ANT_DISH) {   // arm swings from upright to out and up, the dish stays level
        float a = 1.5708f - 0.85f * e1, L = 0.24f + (d->deployLen - 0.24f) * e1, hy = bot + 0.2f;
        float tx = p->x + dir * cosf(a) * L, ty = hy + sinf(a) * L;
        cd_box(x, cd_sprite("ant_dish_open"), tx, ty - 0.03f, 1.2f * (0.22f + 0.78f * e2), 0.55f * (0.7f + 0.3f * e2),
               0.5f, 1.0f, p->flip, tint, 0.0f);
        cd_box(x, cd_sprite("ant_dish_arm"), p->x, hy, L + 0.05f, 0.14f, 0.0f, 0.5f, p->flip, tint, -dir * a);
        cd_box_rows(x, body, 0.5f, 1.0f, p->x, bot, d->w, d->h * 0.5f, 0.5f, 1.0f, p->flip, tint, 0.0f);
        return 1;
    }
    {   // tower: lattice mast rises from the foot, the big dish spreads on top
        float mh = 0.45f + (d->deployLen - 0.45f) * e1, my = bot + 0.26f;
        cd_box(x, cd_sprite("ant_tower_mast"), p->x, my, 0.3f, mh, 0.5f, 1.0f, p->flip, tint, 0.0f);
        cd_box(x, cd_sprite("ant_tower_open"), p->x, my + mh - 0.05f, 2.2f * (0.16f + 0.84f * e2),
               0.9f * (0.75f + 0.25f * e2), 0.5f, 1.0f, p->flip, tint, 0.0f);
        cd_box_rows(x, body, 0.75f, 1.0f, p->x, bot, d->w, d->h * 0.25f, 0.5f, 1.0f, p->flip, tint, 0.0f);
    }
    return 1;
}

// ---- lamp ------------------------------------------------------------------
// Warm glow on the lens and a cone of light lightRange long out of the lens side, faded
// at the edges and toward the end. Strong at night, faint by day; eases with anim.
void cd_draw_lamp(const CdCtx *x, const Part *p) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, on = p->anim, R = d->lightRange, ha, a0;
    Vec2f lens, ax, pr;
    if (!(p->state & PS_DEPLOYED) && on <= 0.01f) return;
    if (x->flags & CD_LOCAL) return;
    a0 = on * (0.16f + 0.84f * (1.0f - dep_day(x)));
    if (a0 <= 0.01f) return;
    ha = R > 40.0f ? 0.27f : 0.19f;                       // half angle; the floodlight is a little wider
    lens = cd_pt(x, p->x + dir * d->w * 0.5f, p->y);
    ax = cd_dir(x, dir, 0.0f);
    pr = v2f(-ax.y, ax.x);
    fx_blend_add(1);
    {
        static const float RS[4] = { 0.0f, 0.18f, 0.5f, 1.0f }, AS[4] = { 0.55f, 0.36f, 0.14f, 0.0f };
        float S = R * x->scale, sp = tanf(ha);
        for (int b = 0; b < 3; b++) {
            float r0 = RS[b] * S, r1 = RS[b + 1] * S, w0 = r0 * sp + 0.15f * d->h * x->scale, w1 = r1 * sp;
            Vec2f c0 = v2f(lens.x + ax.x * r0, lens.y + ax.y * r0), c1 = v2f(lens.x + ax.x * r1, lens.y + ax.y * r1);
            uint32_t m0 = cd_rgba(255, 236, 190, AS[b] * a0), m1 = cd_rgba(255, 236, 190, AS[b + 1] * a0);
            uint32_t e0 = cd_rgba(255, 236, 190, 0.0f);
            for (int sd = -1; sd <= 1; sd += 2) {
                Vec2f o0 = v2f(c0.x + pr.x * w0 * (float)sd, c0.y + pr.y * w0 * (float)sd);
                Vec2f o1 = v2f(c1.x + pr.x * w1 * (float)sd, c1.y + pr.y * w1 * (float)sd);
                dep_quad(c0, o0, o1, c1, m0, e0, e0, m1);
            }
        }
    }
    {
        float g = (0.5f + R * 0.012f) * x->scale / 64.0f;
        if (g * 64.0f > 1.5f)
            draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, lens.x, lens.y, 0.5f, 0.5f, 0.0f, g, g,
                        cd_rgba(255, 230, 170, 0.8f * on * (0.45f + 0.55f * (a0 / on))), false);
    }
    fx_blend_add(0);
}

// ---- RCS -------------------------------------------------------------------
// Same nozzle rule as res_rcs.c (sim): quad exhausts up, down and outward, single
// outward only; a nozzle fires by how well its push matches translate + turn.
static int dep_nozzles(const Part *p, Vec2f *f, Vec2f *at) {
    const PartDef *d = &g_parts[p->def];
    float out = p->flip ? -1.0f : 1.0f;
    if (p->def == P_RCS_SINGLE) {
        f[0] = v2f(-out, 0.0f); at[0] = v2f(p->x + out * d->w * 0.5f, p->y);
        return 1;
    }
    f[0] = v2f(0.0f, -1.0f); at[0] = v2f(p->x + out * d->w * 0.15f, p->y + d->h * 0.5f);
    f[1] = v2f(0.0f, 1.0f);  at[1] = v2f(p->x + out * d->w * 0.15f, p->y - d->h * 0.5f);
    f[2] = v2f(-out, 0.0f);  at[2] = v2f(p->x + out * d->w * 0.5f, p->y);
    return 3;
}

void cd_draw_rcs(const CdCtx *x) {
    const Craft *c = x->c;
    float rx = c->rcsX, ry = c->rcsY, rot = c->rotInput, tmax = 0.0f, mono = 0.0f;
    Vec2f f[3], at[3];
    int i, k, n, any = 0;
    if ((x->flags & CD_LOCAL) || !c->rcsOn || c->kind == CRAFT_ASTRONAUT) return;
    if (!isfinite(rx) || !isfinite(ry) || !isfinite(rot)) return;
    if (rx == 0.0f && ry == 0.0f && rot == 0.0f) return;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (p->state & PS_DESTROYED) continue;
        if (part_content(p->def) == PC_MONO) mono += p->fuel;
        if (g_parts[p->def].kind != PK_RCS) continue;
        any = 1;
        n = dep_nozzles(p, f, at);
        for (k = 0; k < n; k++) {
            float t = fabsf((p->x - c->com.x) * f[k].y - (p->y - c->com.y) * f[k].x);
            if (t > tmax) tmax = t;
        }
    }
    if (!any || mono <= 0.0f || !res_can_steer(c)) return;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if ((p->state & PS_DESTROYED) || g_parts[p->def].kind != PK_RCS) continue;
        n = dep_nozzles(p, f, at);
        for (k = 0; k < n; k++) {
            float t = (p->x - c->com.x) * f[k].y - (p->y - c->com.y) * f[k].x;
            float a = f[k].x * rx + f[k].y * ry + (tmax > 1e-4f ? rot * t / tmax : 0.0f);
            Vec2f e, o;
            if (a <= 0.05f) continue;
            if (a > 1.0f) a = 1.0f;
            e = cd_dir(x, -f[k].x, -f[k].y);               // exhaust: opposite the push
            o = cd_pt(x, at[k].x, at[k].y);
            {   // a thin straight jet of cold gas: bright at the nozzle, gone in about a metre
                uint32_t h = hash32((uint32_t)(timing_seconds() * 30.0) * 7u + (uint32_t)(i * 13 + k * 5));
                float fl = 0.85f + 0.3f * (float)hash_unit(h), big = p->def == P_RCS_SINGLE ? 1.2f : 1.0f;
                float len = (0.55f + 0.45f * a) * fl * big * x->scale, wd = 0.15f * big * x->scale;
                float rot = atan2f(-e.x, e.y), g = wd * 1.5f / 64.0f;
                if (wd < 1.2f) wd = 1.2f;
                draw_sprite(SHEET_FX, SPR_FX_GAS_JET, o.x, o.y, 0.5f, 0.0f, rot, wd * 2.0f / 16.0f, len / 64.0f,
                            cd_rgba(236, 242, 250, (0.45f + 0.5f * a) * x->alpha), false);
                if (g * 64.0f > 1.0f)
                    draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, o.x, o.y, 0.5f, 0.5f, 0.0f, g, g,
                                cd_rgba(240, 246, 252, 0.5f * a * x->alpha), false);
            }
        }
    }
}

// ---- flag ------------------------------------------------------------------
// Original "orbit" flag: navy field, a white ring round an orange dot, orange fly edge.
// Hoist edge on the pole top; the cloth streams with the air-relative wind (plus a light
// breeze while in air), droops toward the ground as the wind drops and hangs limp in
// vacuum. The builder shows it gently waving.
#define FLAG_COLS 6
#define FLAG_LEN 1.2f
#define FLAG_HGT 0.8f

void cd_draw_flag(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, S, wt, ws;
    Vec2f g = dep_down(x), sd, fv, nv, top[FLAG_COLS + 1], bot[FLAG_COLS + 1];
    float br[FLAG_COLS + 1];
    Vec2f h0 = v2f(p->x, p->y + d->h * 0.5f - 0.08f), h1 = v2f(h0.x, h0.y - FLAG_HGT);
    if (x->flags & CD_LOCAL) {
        sd = v2f(dir * 0.97f, -0.24f);
        S = 0.75f;
    } else {
        float pf = cd_pressure_frac(x), air = dep_smooth(0.0f, 0.06f, pf);
        float ws = dep_clamp(x->speed / 14.0f, 0.0f, 1.0f) * air, amb = 0.4f * air;
        Vec2f v = v2f(-x->airDir.x * ws + dir * amb, -x->airDir.y * ws);
        float m = sqrtf(v.x * v.x + v.y * v.y);
        S = dep_clamp(m, 0.0f, 1.0f);
        sd = m > 1e-4f ? v2f(v.x / m, v.y / m) : v2f(dir, 0.0f);
    }
    // Fly vector: limp = a narrow drape down beside the pole; full wind = straight out.
    fv = v2f((dir * 0.16f + g.x * 0.72f) * (1.0f - S) + sd.x * FLAG_LEN * S,
             g.y * 0.72f * (1.0f - S) + sd.y * FLAG_LEN * S);
    {
        float m = sqrtf(fv.x * fv.x + fv.y * fv.y);
        nv = m > 1e-4f ? v2f(-fv.y / m, fv.x / m) : v2f(1.0f, 0.0f);
    }
    // Two fixed-speed ripples cross-faded by the wind: a lazy one and a fast one. (One
    // ripple whose speed follows the wind jumped phase every time the wind changed.)
    {
        double ts = timing_seconds();
        wt = (float)fmod(ts * 3.0, 6.283185307);
        ws = (float)fmod(ts * 10.0, 6.283185307);
    }
    for (int j = 0; j <= FLAG_COLS; j++) {
        float u = (float)j / (float)FLAG_COLS, ph = u * 5.5f - wt, ph2 = u * 5.5f - ws;
        float amp = (0.025f + 0.09f * S) * u * (x->flags & CD_LOCAL ? 0.6f : 1.0f);
        float w = amp * ((1.0f - S) * sinf(ph) + S * sinf(ph2)), sag = 0.18f * u * u * S * (1.0f - S);
        float ox = fv.x * u + nv.x * w + g.x * sag, oy = fv.y * u + nv.y * w + g.y * sag;
        top[j] = cd_pt(x, h0.x + ox, h0.y + oy);
        bot[j] = cd_pt(x, h1.x + ox, h1.y + oy);
        br[j] = 0.84f + 0.16f * ((1.0f - S) * cosf(ph) + S * cosf(ph2));
    }
    {
        uint32_t navy = cd_mul(RGB(34, 52, 104), tint), org = cd_mul(RGB(244, 140, 40), tint);
        for (int j = 0; j < FLAG_COLS; j++) {
            float u0 = (float)j / (float)FLAG_COLS;
            uint32_t base = u0 >= 0.83f ? org : navy;
            uint32_t c0 = dep_shade(base, br[j]), c1 = dep_shade(base, br[j + 1]);
            dep_quad(top[j], top[j + 1], bot[j + 1], bot[j], c0, c1, c1, c0);
        }
        // Emblem at 38 % of the fly, mid height: white ring, navy gap, orange dot.
        {
            float u = 0.38f * (float)FLAG_COLS, fr;
            int j = (int)u;
            Vec2f a, b, m;
            float hgt, r;
            fr = u - (float)j;
            a = v2f(top[j].x + (top[j + 1].x - top[j].x) * fr, top[j].y + (top[j + 1].y - top[j].y) * fr);
            b = v2f(bot[j].x + (bot[j + 1].x - bot[j].x) * fr, bot[j].y + (bot[j + 1].y - bot[j].y) * fr);
            m = v2f((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
            hgt = sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
            r = hgt * 0.3f * (0.4f + 0.6f * S);
            if (r >= 1.2f) {
                draw_circle(m.x, m.y, r, dep_shade(cd_mul(RGB(246, 246, 248), tint), br[j]));
                draw_circle(m.x, m.y, r * 0.74f, dep_shade(navy, br[j]));
                draw_circle(m.x, m.y, r * 0.42f, dep_shade(org, br[j]));
            }
        }
    }
}
