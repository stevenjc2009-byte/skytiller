// craftdraw_fx.c - engine flames (flame_geom.c shapes), re-entry plasma, hot tint by temperature
// and the astronaut jetpack puff. Glows draw additive.
#include "craftdraw_int.h"
#include "flame_geom.h"
#include "fx_int.h"
#include "../core/mathx.h"
#include "../sim/bodies.h"
#include "../sim/atmo.h"
#include "../sim/heat.h"
#include "../sim/world.h"
#include "../platform/timing.h"
#ifdef AUTOTEST
#include "../platform/log.h"
#endif

// Smooth shimmer 0..1: value noise on the wall clock, eased between random keys.
// Wall clock, not sim time, so it never strobes under time warp or pause.
static float shimmer(uint32_t seed, float hz) {
    double t = timing_seconds() * (double)hz;
    uint32_t k = (uint32_t)t;
    float f = (float)(t - (double)k), a, b;
    a = (float)(hash32(k * 2654435761u ^ seed) & 1023u) * (1.0f / 1023.0f);
    b = (float)(hash32((k + 1u) * 2654435761u ^ seed) & 1023u) * (1.0f / 1023.0f);
    f = f * f * (3.0f - 2.0f * f);
    return a + (b - a) * f;
}

static float smooth_f(float e0, float e1, float v) {
    float t = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

uint32_t cd_heat_tint(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    float k;
    if (d->maxTemp <= 0.0f || p->temp <= 0.0f) return COL_WHITE;
    k = smooth_f(0.4f, 1.0f, p->temp / d->maxTemp);
    return RGB(255, (uint32_t)(255.0f - 105.0f * k), (uint32_t)(255.0f - 190.0f * k));
}

static int burning(const Craft *c, const Part *p) {
    const PartDef *d = &g_parts[p->def];
    if ((p->state & (PS_DESTROYED | PS_FLAMEOUT)) || !(p->state & PS_ACTIVE)) return 0;
    if (d->kind == PK_SRB) return p->fuel > 0.0f;   // solid booster: full thrust until empty
    if (d->jetMach > 0.0f) return p->anim > 0.05f && c->thrustNow > 0.0f;   // jet: while spooled
    return d->kind == PK_ENGINE && c->throttle > 0.01f && (c->thrustNow > 0.0f || (c->soi < 0));
}

static float pressure_frac(const CdCtx *x) {
    const Craft *c = x->c;
    if ((x->flags & CD_LOCAL) || c->soi < 0 || c->soi >= BODY_COUNT) return 1.0f;
    double h = v2d_len(v2d_sub(c->pos, body_pos(c->soi, x->t))) - g_bodies[c->soi].radius;
    return (float)atmo_pressure_frac(c->soi, h);
}

float cd_pressure_frac(const CdCtx *x) { return pressure_frac(x); }

// Ion engine plume (FEAT-4): faint blue-white glow at the grid and a long narrow bluish beam that
// shimmers a little. Same sprites as the chemical flames, tinted, narrower and much dimmer.
static float f_ion(const Craft *c, int i) {
    return 0.9f + 0.1f * shimmer((uint32_t)c->uid * 7919u + (uint32_t)i * 977u, 9.0f);
}

static void ion_plume(const CdCtx *x, const Part *p, const PartDef *d, float thr, float f) {
    float s = x->scale, al = x->alpha, wn = d->botW * 0.8f, wpx = wn * s;
    float L = (1.2f + 4.0f * (wn < 1.0f ? wn : 1.0f)) * (0.5f + 0.5f * thr) * f * s, g = wpx * 1.3f / 64.0f;
    Vec2f n = cd_pt(x, p->x, p->y - d->h * 0.5f);
    if (wpx < 0.6f) return;
    draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, n.x, n.y, 0.5f, 0.5f, 0.0f, g, g,
                cd_rgba(150, 190, 255, 0.5f * thr * al), false);
    draw_sprite(SHEET_FX, SPR_FX_FLAME_VAC, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 0.5f / 22.0f,
                L / 128.0f, cd_rgba(90, 140, 255, (0.3f + 0.3f * thr) * al), false);
    draw_sprite(SHEET_FX, SPR_FX_FLAME_CORE, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 0.35f / 25.0f,
                L * 0.35f / 96.0f, cd_rgba(200, 225, 255, (0.35f + 0.35f * thr) * al), false);
}

void cd_draw_flames(const CdCtx *x) {
    const Craft *c = x->c;
    float pf = pressure_frac(x), s = x->scale, al = x->alpha, thrL = clampf(c->throttle, 0.0f, 1.0f);
    // Two passes so the blend mode changes twice per craft, not twice per engine:
    // pass 0 = outer plumes in normal alpha blend (additive orange washes out to
    // white against a bright daytime sky), pass 1 = additive glow, vacuum plume, core.
    int bellsAll = 0, share;   // what is left for flames, shared by every bell: many engines, coarser flames
    for (int i = 0; i < c->nparts; i++)
        if (burning(c, &c->parts[i])) bellsAll += g_parts[c->parts[i].def].nozN > 1 ? g_parts[c->parts[i].def].nozN : 1;
    share = bellsAll > 0 ? (DRAW_BUDGET - DRAW_KEEP - draw_count()) / bellsAll : 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && flame_expand(pf) > 0.95f) continue;
        if (pass == 1) fx_blend_add(1);
        for (int i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            const PartDef *d = &g_parts[p->def];
            if (!burning(c, p)) continue;
            if (d->ion) {   // ion engine: a thin dim blue beam instead of a flame (additive pass only)
                if (pass == 1) ion_plume(x, p, d, thrL, f_ion(c, i));
                continue;
            }
            if (d->jetMach > 0.0f) {   // jet: no rocket plume, a short hot shimmer that grows with spool
                float sp = clampf(p->anim, 0.0f, 1.0f), jw = d->botW * 0.8f * s;
                Vec2f jn = cd_pt(x, p->x, p->y - d->h * 0.5f);
                if (pass == 0 || jw < 0.6f) continue;
                draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, jn.x, jn.y, 0.5f, 0.5f, 0.0f, jw * 1.4f / 64.0f,
                            jw * 1.4f / 64.0f, cd_rgba(255, 170, 110, 0.35f * sp * al), false);
                draw_sprite(SHEET_FX, SPR_FX_FLAME_CORE, jn.x, jn.y, 0.5f, 0.0f, x->srot, jw * 0.8f / 25.0f,
                            d->botW * (1.2f + 1.8f * sp) * s / 96.0f, cd_rgba(255, 196, 150, 0.45f * sp * al),
                            false);
                continue;
            }
            // Solid boosters: fixed full thrust, a thicker, brighter, yellower flame.
            int srb = d->kind == PK_SRB;
            // Flame width = the bell's mouth (nozW), one flame per bell (nozN, nozX apart; a single
            // bell may sit nozX outboard on a side-mounted engine).
            float wn = d->nozW > 0.0f ? d->nozW * 0.9f : (d->botW > 0.1f ? d->botW : d->w) * 0.85f;
            float sg = p->inv ? -1.0f : 1.0f;   // docked upside down: the bell points the other way
            int bells = d->nozN > 1 ? d->nozN : 1;
            if (wn * s < 0.6f) continue;
            for (int b = 0; b < bells; b++) {
                float bx = bells > 1 ? ((float)b - 0.5f * (float)(bells - 1)) * d->nozX : (p->flip ? -d->nozX : d->nozX);
                float ny = p->y - sg * (d->h * 0.5f - 0.1f * wn);   // starts just inside the bell
                if (pass == 1) {   // nozzle glow
                    Vec2f n = cd_pt(x, p->x + bx, ny);
                    float g = wn * s * (srb ? 2.0f : 1.6f) / 64.0f;
                    draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, n.x, n.y, 0.5f, 0.5f, 0.0f, g, g,
                                cd_rgba(255, 200, 140, (srb ? 0.6f : 0.4f * thrL) * al), false);
                }
                cd_flame(x, pass, share, p->x + bx, ny, sg, wn, srb ? 1.0f : thrL, pf, srb,
                         (uint32_t)c->uid * 7919u + (uint32_t)i * 977u + (uint32_t)b * 5077u);
            }
        }
        if (pass == 1) fx_blend_add(0);
    }
}

void cd_draw_jetpack(const CdCtx *x) {
    const Craft *c = x->c;
    if (c->thrustNow <= 0.0f || c->nparts <= 0) return;
    {
        const Part *p = &c->parts[0];
        const PartDef *d = &g_parts[p->def];
        float f = 0.7f + 0.6f * shimmer((uint32_t)c->uid * 13u + 5u, 12.0f), s = x->scale;
        // Two small cold-gas puffs from the pack on the astronaut's back.
        Vec2f a = cd_pt(x, p->x - d->w * 0.35f, p->y - d->h * 0.15f);
        Vec2f b = cd_pt(x, p->x - d->w * 0.35f, p->y + d->h * 0.15f);
        float g = 0.5f * f * s / 64.0f;
        if (g * 64.0f < 1.0f) return;
        fx_blend_add(1);
        draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, a.x, a.y, 0.5f, 0.5f, 0.0f, g, g, cd_rgba(230, 240, 255, 0.7f * x->alpha), false);
        draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, b.x, b.y, 0.5f, 0.5f, 0.0f, g, g, cd_rgba(230, 240, 255, 0.7f * x->alpha), false);
        fx_blend_add(0);
    }
}
