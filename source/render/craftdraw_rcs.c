// craftdraw_rcs.c - RCS cold-gas puffs (split from craftdraw_dep.c).
#include "craftdraw_int.h"
#include "fx_int.h"
#include "../core/mathx.h"
#include "../sim/bodies.h"
#include "../sim/resources.h"
#include "../platform/timing.h"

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

