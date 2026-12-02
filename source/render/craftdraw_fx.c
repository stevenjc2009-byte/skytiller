// craftdraw_fx.c - engine flames (sea-level core + outer flame blending into a
// wide vacuum plume), re-entry plasma (bow-shock glow + trailing streaks),
// hot tint by temperature and the astronaut's jetpack puff. Glows draw additive.
#include "craftdraw_int.h"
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
    float pf = pressure_frac(x), vac = 1.0f - smooth_f(0.0f, 0.12f, pf), s = x->scale, al = x->alpha;
    float atm = 1.0f - 0.75f * vac, thrL = clampf(c->throttle, 0.0f, 1.0f);
    // Weight of the alpha-blended outer plume: fades out with the air instead of
    // switching off at one height (it used to pop at atm 0.3).
    float wOut = smooth_f(0.25f, 0.4f, atm);
    // Two passes so the blend mode changes twice per craft, not twice per engine:
    // pass 0 = outer plumes in normal alpha blend (additive orange washes out to
    // white against a bright daytime sky), pass 1 = additive glow, vacuum plume, core.
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && wOut <= 0.004f) continue;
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
            float thr = srb ? 1.0f : thrL, fat = srb ? 1.3f : 1.0f;
            // Flame width = the bell's mouth (nozW), one flame per bell (nozN, nozX apart; a single
            // bell may sit nozX outboard on a side-mounted engine).
            float wn = d->nozW > 0.0f ? d->nozW * 0.9f : (d->botW > 0.1f ? d->botW : d->w) * 0.85f, wpx = wn * s;
            int bells = d->nozN > 1 ? d->nozN : 1;
            if (wpx < 0.6f) continue;
            for (int b = 0; b < bells; b++) {
            float bx = bells > 1 ? ((float)b - 0.5f * (float)(bells - 1)) * d->nozX : (p->flip ? -d->nozX : d->nozX);
            float f = 0.88f + 0.24f * shimmer((uint32_t)c->uid * 7919u + (uint32_t)i * 977u + (uint32_t)b * 5077u, 14.0f);
            float Lo = wn * (4.0f + 5.0f * thr) * f * s * (1.0f - 0.35f * vac);
            Vec2f n = cd_pt(x, p->x + bx, p->y - d->h * 0.5f + 0.1f * wn);   // starts just inside the bell
            if (pass == 0) {
                draw_sprite(SHEET_FX, SPR_FX_FLAME_OUTER, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 1.6f * fat / 48.0f,
                            Lo / 128.0f, srb ? cd_rgba(255, 176, 70, 0.9f * atm * al * wOut)
                                             : cd_rgba(255, 150, 50, (0.55f + 0.3f * thr) * atm * al * wOut), false);
                continue;
            }
            {   // Nozzle glow.
                float g = wpx * 1.7f * fat / 64.0f;
                draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, n.x, n.y, 0.5f, 0.5f, 0.0f, g, g,
                            cd_rgba(255, 200, 140, (srb ? 0.65f : 0.45f) * thr * al), false);
            }
            if (vac > 0.02f) {
                float L = wn * (5.0f + 7.0f * thr) * f * s;
                draw_sprite(SHEET_FX, SPR_FX_FLAME_VAC, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 1.05f * fat / 22.0f,
                            L / 128.0f, cd_rgba(200, 210, 255, (0.35f + 0.5f * thr) * vac * al), false);
            }
            {
                float Lc = wn * (2.5f + 3.5f * thr) * f * s * (1.0f - 0.3f * vac);
                draw_sprite(SHEET_FX, SPR_FX_FLAME_OUTER, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 1.5f * fat / 48.0f,
                            Lo / 128.0f, cd_rgba(255, 168, 80, (0.45f + 0.4f * thr) * atm * al *
                                                               (1.0f - 0.6f * wOut)), false);
                draw_sprite(SHEET_FX, SPR_FX_FLAME_CORE, n.x, n.y, 0.5f, 0.0f, x->srot, wpx * 0.9f * fat / 25.0f,
                            Lc / 96.0f, srb ? cd_rgba(255, 244, 196, al)
                                            : cd_rgba(255, 248, 230, (0.6f + 0.4f * thr) * al), false);
            }
            }
        }
        if (pass == 1) fx_blend_add(0);
    }
}

// Re-entry level per craft, eased on the wall clock so the glow builds and fades
// instead of jumping with each step's heat flux (part exposure changes as the
// craft turns). Kept here, not in Craft, so the save format does not change.
typedef struct { int used, uid; float level; double seen; } PlasmaLvl;
static PlasmaLvl s_plasma[WORLD_MAX_CRAFTS];

static float plasma_level(const Craft *c, float target) {
    double now = timing_seconds(), dt;
    PlasmaLvl *e = NULL, *spare = &s_plasma[0];
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
        PlasmaLvl *s = &s_plasma[i];
        if (s->used && s->uid == c->uid && now - s->seen < 0.5) { e = s; break; }
        if (!s->used || s->seen < spare->seen) spare = s;
    }
    if (!e) {  // first sight (or after a gap): start at the real level
        spare->used = 1; spare->uid = c->uid; spare->level = target; spare->seen = now;
        return target;
    }
    dt = now - e->seen;
    if (dt > 0.0) {
        float tau = target > e->level ? 0.35f : 0.6f;  // build a little faster than it fades
        e->level += (target - e->level) * (1.0f - expf(-(float)dt / tau));
        e->seen = now;
    }
#ifdef AUTOTEST
    if (target > 0.001f || e->level > 0.001f)
        log_printf("plasma %d raw=%.3f lvl=%.3f", c->uid, (double)target, (double)e->level);
#endif
    return e->level;
}

#define PLASMA_STREAKS 5

void cd_draw_plasma(const CdCtx *x) {
    const Craft *c = x->c;
    float best = 0.0f, ax = x->airDir.x, ay = x->airDir.y, lead = -1e9f, back = 1e9f;
    float amin = 1e9f, amax = -1e9f, k, fade;
    int i, any = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float e, along, across, ea;
        if (p->state & PS_DESTROYED) continue;
        any = 1;
        if (p->heatFlux > best) best = p->heatFlux;
        e = 0.5f * (fabsf(ax) * part_w(p) + fabsf(ay) * part_h(p));
        along = p->x * ax + p->y * ay;
        if (along + e > lead) lead = along + e;
        if (along - e < back) back = along - e;
        across = -p->x * ay + p->y * ax;
        ea = 0.5f * (fabsf(ay) * part_w(p) + fabsf(ax) * part_h(p));
        if (across - ea < amin) amin = across - ea;
        if (across + ea > amax) amax = across + ea;
    }
    if (!any) return;
    // Log scale from half the plasma flux (0) to 30x it (1): a real entry peaks near
    // 30x, so the glow visibly builds, peaks and dies away instead of sitting at full.
    k = x->speed < 50.0f || best <= 0.0f ? 0.0f
        : clampf(logf(2.0f * best / HEAT_PLASMA_FLUX) * (1.0f / 4.0944f), 0.0f, 1.0f);
    k = plasma_level(c, k);
    fade = smooth_f(0.0f, 0.12f, k);  // fades in from nothing, never pops on
    if (fade <= 0.004f) return;
    {
        // Glow centred on the craft's middle across the airflow, at its leading edge:
        // both move smoothly as the craft turns (the old per-part pick jumped).
        float s = x->scale, mid = 0.5f * (amin + amax), half = 0.5f * (amax - amin);
        float W = (half * 2.0f > 1.5f ? half * 2.0f : 1.5f) * (1.5f + 0.3f * k), len = lead - back;
        float lx = ax * (lead + 0.25f) - ay * mid, ly = ay * (lead + 0.25f) + ax * mid;
        Vec2f sd = cd_dir(x, ax, ay), at = cd_pt(x, lx, ly), perp = v2f(-sd.y, sd.x);
        float rotFwd = atan2f(-sd.x, sd.y), rotBack = atan2f(sd.x, -sd.y), al = x->alpha * fade;
        static const float U[PLASMA_STREAKS] = { 0.0f, -0.5f, 0.5f, -1.0f, 1.0f };
        fx_blend_add(1);
        // (sprite: shock radius 50 of 64 px across, 44 of 64 down, so every edge has faded out)
        draw_sprite(SHEET_FX, SPR_FX_PLASMA_GLOW, at.x, at.y, 0.5f, 0.64f, rotFwd, W * 1.24f * s / 128.0f,
                    W * 1.27f * (0.35f + 0.2f * k) * s / 64.0f, cd_rgba(255, 196, 120, (0.3f + 0.65f * k) * al), false);
        // Fixed streak set: the centre one first, outer ones fade in as heating grows.
        for (i = 0; i < PLASMA_STREAKS; i++) {
            float u = U[i], w = smooth_f(0.12f * (float)i, 0.12f * (float)i + 0.25f, k);
            if (w <= 0.004f) continue;
            float f = 0.85f + 0.3f * shimmer((uint32_t)c->uid * 31u + (uint32_t)i * 101u, 7.0f);
            float off = u * W * 0.42f * s, L = (len + W) * (0.6f + 0.6f * k) * f * (1.0f - 0.3f * fabsf(u)) * s;
            float sw = (0.4f + 0.4f * k) * s * (1.0f - 0.4f * fabsf(u));
            // Streaks start on the curved shock front, not on a straight line across it.
            float bk = (0.10f + 0.34f * u * u) * W * (0.35f + 0.2f * k) * s;
            draw_sprite(SHEET_FX, SPR_FX_PLASMA_STREAK, at.x + perp.x * off - sd.x * bk,
                        at.y + perp.y * off - sd.y * bk, 0.5f, 0.06f,
                        rotBack, sw / 32.0f * 4.0f, L / 128.0f,
                        cd_rgba(255, 170, 90, (0.25f + 0.55f * k) * w * al), false);
        }
        fx_blend_add(0);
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
