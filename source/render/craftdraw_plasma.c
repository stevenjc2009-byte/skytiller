// craftdraw_plasma.c - re-entry glow: one soft colour-blended sheet (plasma_geom.h) round the
// leading edge and down the wake, additive. No sprites, so there is no edge to see.
#include "craftdraw_int.h"
#include "plasma_geom.h"
#include "fx_int.h"
#include "../core/mathx.h"
#include "../sim/heat.h"
#include "../sim/world.h"
#include "../platform/timing.h"
#ifdef AUTOTEST
#include "../platform/log.h"
#endif

static float smooth_f(float e0, float e1, float v) {
    float t = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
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

void cd_draw_plasma(const CdCtx *x) {
    const Craft *c = x->c;
    float best = 0.0f, ax = x->airDir.x, ay = x->airDir.y, lead = -1e9f, back = 1e9f;
    float amin = 1e9f, amax = -1e9f, k, fade, mid;
    int i, any = 0, sk;
    PlasmaIn in;
    Vec2f pos[2][PLG_COLS + 1];
    uint32_t col[2][PLG_COLS + 1];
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
    // Centred on the craft's middle across the airflow: moves smoothly as the craft turns.
    mid = 0.5f * (amin + amax);
    in.half = 0.5f * (amax - amin);
    in.len = lead - back;
    in.k = k;
    in.seed = (uint32_t)c->uid * 31u + 7u;
    in.time = (float)fmod(timing_seconds(), 512.0);
    sk = in.half * x->scale < 8.0f ? 2 : 1;   // small on screen: every second row and column
    fx_blend_add(1);
    for (int r = 0, n = 0; r <= PLG_ROWS; r += sk, n++) {
        Vec2f *q = pos[n & 1], *o = pos[(n & 1) ^ 1];
        uint32_t *qc = col[n & 1], *oc = col[(n & 1) ^ 1];
        for (i = 0; i <= PLG_COLS; i += sk) {
            PlasmaPt p = plasma_pt(&in, i, r);
            float f = lead + p.fwd, sd = mid + p.side, h = p.hot;
            q[i] = cd_pt(x, ax * f - ay * sd, ay * f + ax * sd);
            qc[i] = cd_rgba(255, (uint32_t)(86.0f + 150.0f * h), (uint32_t)(62.0f + 122.0f * h * h),
                            0.95f * p.a * fade * x->alpha);
        }
        if (n == 0) continue;
        for (i = 0; i < PLG_COLS; i += sk) {
            // Mirrored diagonals so left and right look the same.
            if (2 * i < PLG_COLS) {
                cd_tri(o[i], oc[i], o[i + sk], oc[i + sk], q[i], qc[i]);
                cd_tri(o[i + sk], oc[i + sk], q[i + sk], qc[i + sk], q[i], qc[i]);
            } else {
                cd_tri(o[i], oc[i], o[i + sk], oc[i + sk], q[i + sk], qc[i + sk]);
                cd_tri(o[i], oc[i], q[i + sk], qc[i + sk], q[i], qc[i]);
            }
        }
    }
    fx_blend_add(0);
}
