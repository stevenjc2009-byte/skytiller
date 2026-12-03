// fx_draw.c - draws the particle pool (smoke behind the crafts; flashes,
// fireballs and sparks in front) and owns the additive-blend switch.
#include <citro2d.h>
#include "fx_int.h"
#include "../gfx/draw.h"
#include "../gfx/sprites.h"
#include "../sim/bodies.h"

static int s_add;

void fx_blend_add(int on) {
    on = on != 0;
    if (on == s_add) return;
    C2D_Flush();
    if (on)
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
    else
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                       GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    s_add = on;
}

typedef struct {
    const Camera *cam;
    float cs, sn;            // view rotation
    double bx[BODY_COUNT], by[BODY_COUNT];  // body centre minus camera (world axes, m)
} FxView;

static void view_init(FxView *v, const Camera *cam, double t) {
    double cs = cos(-(double)cam->rot), sn = sin(-(double)cam->rot);
    v->cam = cam;
    v->cs = (float)cs; v->sn = (float)sn;
    for (int b = 0; b < BODY_COUNT; b++) {
        Vec2d r = v2d_sub(body_pos(b, t), cam->pos);
        // No distance cut-off: the big offsets cancel in double in proj(), and
        // far-off particles fall off screen there (seen from high orbit too).
        v->bx[b] = r.x;   // kept in double: ~6e6 m in float is 0.5 m steps (jittery smoke)
        v->by[b] = r.y;
    }
}

// Screen position of a particle; 0 for a bad body index.
static int proj(const FxView *v, const Particle *p, float *sx, float *sy) {
    if (p->body >= BODY_COUNT) return 0;
    // Cancel the big body-centre offset in double, then rotate the small rest in float.
    float px = (float)(v->bx[p->body] + p->x), py = (float)(v->by[p->body] + p->y);
    float rx = px * v->cs - py * v->sn;
    float ry = px * v->sn + py * v->cs;
    *sx = v->cam->cx + rx * v->cam->scale;
    *sy = v->cam->cy - ry * v->cam->scale;
    return 1;
}

static int on_screen(float x, float y, float r) {
    return x + r > -8.0f && x - r < 408.0f && y + r > -8.0f && y - r < 248.0f;
}

static uint32_t with_alpha(uint32_t col, float a) {
    if (a <= 0.0f) return col & 0x00FFFFFFu;
    if (a > 1.0f) a = 1.0f;
    return (col & 0x00FFFFFFu) | ((uint32_t)(a * 255.0f) << 24);
}

void fx_draw_back(const Camera *cam, double t) {
    FxView v;
    if (g_fxLive <= 0) return;
    view_init(&v, cam, t);
    for (int i = 0; i < FX_MAX; i++) {
        const Particle *p = &g_fx[i];
        float sx, sy, u, d, a;
        if (p->type > FXT_DUST) continue;   // SMOKE, PUFF, BILLOW, DUST (free = 255 skipped too)
        if (!proj(&v, p, &sx, &sy)) continue;
        u = p->age / p->life;
        d = (p->size0 + (p->size1 - p->size0) * (1.0f - (1.0f - u) * (1.0f - u))) * cam->scale;
        if (d < 0.8f || !on_screen(sx, sy, d * 0.5f)) continue;
        a = p->age < 0.06f ? p->age / 0.06f : 1.0f;   // quick fade-in: trails start at the flame
        a *= (1.0f - u) * (1.0f - u * 0.5f);
        a *= p->alpha;
        if (d < 3.0f) a *= d / 3.0f;
        if (a < 0.02f) continue;
        // Under ~12 px the spin is invisible; rot 0 keeps the sprite on the pixel grid.
        draw_sprite(SHEET_FX, SPR_FX_SMOKE, sx, sy, 0.5f, 0.5f, d < 12.0f ? 0.0f : p->rot, d / 64.0f, d / 64.0f,
                    with_alpha(p->col, a), false);
    }
}

void fx_draw_front(const Camera *cam, double t) {
    FxView v;
    int pass, i;
    if (g_fxLive <= 0) return;
    view_init(&v, cam, t);
    // Pass 0: fireballs (normal blend). Pass 1: flashes + sparks (additive).
    for (pass = 0; pass < 2; pass++) {
        int any = 0;
        for (i = 0; i < FX_MAX; i++) {
            const Particle *p = &g_fx[i];
            float sx, sy, u, d;
            if (p->type == 255 || p->type < FXT_FLASH) continue;
            if ((pass == 0) != (p->type == FXT_FIREBALL)) continue;
            if (!proj(&v, p, &sx, &sy)) continue;
            u = p->age / p->life;
            d = (p->size0 + (p->size1 - p->size0) * u) * cam->scale;
            if (!on_screen(sx, sy, d + 40.0f)) continue;
            if (pass == 1 && !any) { fx_blend_add(1); any = 1; }
            if (p->type == FXT_FIREBALL) {
                int f = (int)(u * 6.0f);
                if (f > 5) f = 5;
                if (d < 1.0f) continue;
                draw_sprite(SHEET_FX, SPR_FX_EXPLOSION_0 + f, sx, sy, 0.5f, 0.5f, p->rot, d / 64.0f, d / 64.0f,
                            with_alpha(COL_WHITE, u > 0.8f ? (1.0f - u) * 5.0f : 1.0f), false);
            } else if (p->type == FXT_FLASH) {
                float a = p->alpha * (1.0f - u) * (1.0f - u);
                if (d < 1.0f) continue;
                draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, sx, sy, 0.5f, 0.5f, 0.0f, d / 64.0f, d / 64.0f,
                            with_alpha(p->col, a), false);
            } else {
                // Spark: a short glowing streak, bright at its head, thinning to nothing behind
                // and cooling from yellow-white to red as it dies.
                float cr = cosf(p->rot), sr = sinf(p->rot), ux = cr * v.cs - sr * v.sn, uy = -(cr * v.sn + sr * v.cs);
                float len = 1.2f * cam->scale;
                float w = 0.5f * (d > 1.2f ? d : 1.2f), cool = 1.0f - u, al = p->alpha * cool * cool;
                uint32_t hc = p->col & 255u, hg = p->col >> 8 & 255u, hb = p->col >> 16 & 255u, hot, cold;
                if (w > 2.5f) w = 2.5f;
                if (len < 3.0f * w) len = 3.0f * w;
                if (len > 16.0f) len = 16.0f;
                hg = (uint32_t)((float)hg * (0.35f + 0.65f * cool));
                hb = (uint32_t)((float)hb * cool * cool);
                hot = with_alpha(C2D_Color32((u8)hc, (u8)hg, (u8)hb, 255), al);
                cold = with_alpha(C2D_Color32((u8)hc, (u8)(hg / 2u), 0, 255), 0.0f);
                if (!draw_reserve(2)) continue;
                C2D_DrawTriangle(sx - uy * w, sy + ux * w, hot, sx + uy * w, sy - ux * w, hot,
                                 sx - ux * len, sy - uy * len, cold, 0.5f);
                C2D_DrawTriangle(sx - uy * w, sy + ux * w, hot, sx + uy * w, sy - ux * w, hot,
                                 sx + ux * w * 1.5f, sy + uy * w * 1.5f, cold, 0.5f);
            }
        }
        if (any) fx_blend_add(0);
    }
}
