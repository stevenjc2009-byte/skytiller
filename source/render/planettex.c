// planettex.c - planet disc dressing: body textures (own atlas loader, nearest sampling)
// and the soft rim shadow. See planettex.h.
#include "planettex.h"

#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdbool.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../sim/bodies.h"

#define PT_PATH "romfs:/gfx/planets.t3x"

static C2D_SpriteSheet s_sheet;
static int s_tried;
static C2D_SpriteSheet sheet(void) {
    if (!s_tried) {
        s_tried = 1;
        s_sheet = C2D_SpriteSheetLoad(PT_PATH);
        if (!s_sheet || C2D_SpriteSheetCount(s_sheet) == 0) {
            log_printf("planettex: %s missing or bad - plain discs", PT_PATH);
        } else {
            // Nearest sampling: each texel shows as a crisp block (the pixel-art look).
            for (size_t i = 0; i < C2D_SpriteSheetCount(s_sheet); i++)
                C3D_TexSetFilter(C2D_SpriteSheetGetImage(s_sheet, i).tex, GPU_NEAREST, GPU_NEAREST);
            log_printf("planettex: %s ok (%u images)", PT_PATH, (unsigned)C2D_SpriteSheetCount(s_sheet));
        }
    }
    return s_sheet;
}

// Atlas index of the body's texture, -1 = none (flat colour only). gfx/planets.t3s order:
// earth (pixel art, picked 2026-12-01, tools/art/planet_earth.py), then the other
// twelve bodies (tools/art/planet_bodies.py ORDER).
static int tex_index(int body) {
    static const signed char k_idx[BODY_COUNT] = {
        [BODY_EARTH] = 0, [BODY_SUN] = 1, [BODY_MERCURY] = 2, [BODY_VENUS] = 3, [BODY_MOON] = 4,
        [BODY_MARS] = 5, [BODY_PHOBOS] = 6, [BODY_DEIMOS] = 7, [BODY_JUPITER] = 8, [BODY_IO] = 9,
        [BODY_EUROPA] = 10, [BODY_GANYMEDE] = 11, [BODY_CALLISTO] = 12,
    };
    return (body >= 0 && body < BODY_COUNT) ? k_idx[body] : -1;
}

static void draw_tex(int idx, float cx, float cy, float r, float rot, float alpha) {
    C2D_SpriteSheet s = sheet();
    if (!s || idx < 0 || (size_t)idx >= C2D_SpriteSheetCount(s) || !draw_reserve(1)) return;
    C2D_Image img = C2D_SpriteSheetGetImage(s, (size_t)idx);
    float d = 2.0f * r;   // the texture's disc fills its square
    C2D_DrawParams p = {
        .pos = { cx, cy, d, d },
        .center = { r, r },
        .depth = 0.5f,
        .angle = rot,
    };
    C2D_ImageTint t;
    uint32_t a = (uint32_t)(alpha * 255.0f + 0.5f);
    C2D_PlainImageTint(&t, RGBA(255, 255, 255, a > 255u ? 255u : a), 1.0f);
    C2D_DrawImage(img, &p, &t);
}

static void tri(float ax, float ay, uint32_t ca, float bx, float by, uint32_t cb, float qx, float qy, uint32_t cq) {
    if (!draw_reserve(1)) return;
    C2D_DrawTriangle(ax, ay, ca, bx, by, cb, qx, qy, cq, 0.5f);
}

// Soft rim shadow: a band from r * (1 - PT_RIM_W) to the edge, clear at its inner edge and
// pt_rim_dark() at the rim, with a middle ring so the falloff is curved, not linear.
// The outer ring is circumscribed (r / cos(pi / n)) so no lit sliver shows between the
// chords and the round disc edge.
#define RIM_MAXSEG 128
static void draw_rim(float cx, float cy, float r, float sx, float sy, float alpha) {
    int n = (int)(r * 0.6f), i;
    if (n < 16) n = 16;
    if (n > RIM_MAXSEG) n = RIM_MAXSEG;
    float step = 6.2831853f / (float)n;
    float r2 = r / cosf(step * 0.5f), w = r * PT_RIM_W;
    if (w < 1.5f) w = 1.5f;
    if (w > r) w = r;
    float r0 = r - w, r1 = r - w * 0.42f;
    float pc = 1.0f, ps = 0.0f, pd = pt_rim_dark(1.0f, 0.0f, sx, sy) * alpha;
    float cs = cosf(step), sn = sinf(step);
    for (i = 1; i <= n; i++) {
        float c = pc * cs - ps * sn, s = pc * sn + ps * cs;
        if (i == n) { c = 1.0f; s = 0.0f; }
        // screen y is down: the outward normal on screen is (c, s) with s down, as (sx, sy)
        float dk = pt_rim_dark(c, s, sx, sy) * alpha;
        if (pd > 0.002f || dk > 0.002f) {
            float bx0 = fminf(pc, c) * r2, bx1 = fmaxf(pc, c) * r2;
            float by0 = fminf(ps, s) * r2, by1 = fmaxf(ps, s) * r2;
            // skip segments wholly off the 400 x 240 top screen (huge map discs)
            if (!(cx + bx1 < -2.0f || cx + bx0 > 402.0f || cy + by1 < -2.0f || cy + by0 > 242.0f)) {
                uint32_t k0 = RGBA(0, 0, 0, 0);
                uint32_t pm = RGBA(0, 0, 0, (uint32_t)(pd * 0.40f * 255.0f)), m = RGBA(0, 0, 0, (uint32_t)(dk * 0.40f * 255.0f));
                uint32_t po = RGBA(0, 0, 0, (uint32_t)(pd * 255.0f)), o = RGBA(0, 0, 0, (uint32_t)(dk * 255.0f));
                float ax0 = cx + pc * r0, ay0 = cy + ps * r0, bx0i = cx + c * r0, by0i = cy + s * r0;
                float ax1 = cx + pc * r1, ay1 = cy + ps * r1, bx1m = cx + c * r1, by1m = cy + s * r1;
                float ax2 = cx + pc * r2, ay2 = cy + ps * r2, bx2 = cx + c * r2, by2 = cy + s * r2;
                tri(ax0, ay0, k0, bx0i, by0i, k0, bx1m, by1m, m);
                tri(ax0, ay0, k0, bx1m, by1m, m, ax1, ay1, pm);
                tri(ax1, ay1, pm, bx1m, by1m, m, bx2, by2, o);
                tri(ax1, ay1, pm, bx2, by2, o, ax2, ay2, po);
            }
        }
        pc = c; ps = s; pd = dk;
    }
}

void planettex_draw(int body, float cx, float cy, float r, float sx, float sy, float rot, float alpha) {
    if (body < 0 || body >= BODY_COUNT || alpha <= 0.0f || r < 1.0f) return;
    int idx = tex_index(body);
    float ta = pt_tex_alpha(r) * alpha;
    if (idx >= 0 && ta > 0.004f) draw_tex(idx, cx, cy, r, rot, ta);
    if (body != BODY_SUN && r >= 2.5f) draw_rim(cx, cy, r, sx, sy, alpha);
}

void planettex_over(int body, float cx, float cy, float r, float rot, float alpha) {
    int idx = body >= 0 && body < BODY_COUNT ? tex_index(body) : -1;
    float ta = pt_tex_alpha(r) * alpha;
    if (idx >= 0 && ta > 0.004f) draw_tex(idx, cx, cy, r, rot, ta);
}
