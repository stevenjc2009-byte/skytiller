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

// Clips the texture and rim to the round disc: sets a lower depth inside a circle, and what is
// then drawn at that depth fails the depth test outside it (0.5 there, or an earlier disc's).
// Returns the depth to draw at (0.5: no room, not clipped).
#define CLIP_MAXSEG 128
static float clip_disc(float cx, float cy, float r) {
    int n = (int)(r * 0.8f), i;
    if (n < 24) n = 24;
    if (n > CLIP_MAXSEG) n = CLIP_MAXSEG;
    if (!draw_reserve(n)) return 0.5f;
    float z = draw_under_depth(), px = cx + r, py = cy;
    C2D_Flush();
    C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_DEPTH);
    for (i = 1; i <= n; i++) {
        float a = 6.2831853f * (float)i / (float)n, x = cx + r * cosf(a), y = cy + r * sinf(a);
        C2D_DrawTriangle(cx, cy, COL_BLACK, px, py, COL_BLACK, x, y, COL_BLACK, z);
        px = x;
        py = y;
    }
    C2D_Flush();
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);   // citro2d's own setting
    return z;
}

// The picture's edge is steps: a little larger one goes behind it (clipped), so the notches between
// its steps and the round edge hold the picture's own colours. The picture is drawn first and sets
// PT_FRONT where it is solid (alpha test), so a see-through picture never shows the one behind it.
#define PT_FRONT 0.001f   // half of one draw_under_depth step
static void draw_tex(int idx, float cx, float cy, float r, float rot, float alpha, float z) {
    C2D_SpriteSheet s = sheet();
    if (!s || idx < 0 || (size_t)idx >= C2D_SpriteSheetCount(s) || !draw_reserve(1)) return;
    C2D_Image img = C2D_SpriteSheetGetImage(s, (size_t)idx);
    float d = 2.0f * r;   // the texture's disc fills its square
    C2D_DrawParams p = {
        .pos = { cx, cy, d, d },
        .center = { r, r },
        .depth = z,
        .angle = rot,
    };
    bool clip = z < 0.5f && draw_reserve(1);
    C2D_DrawParams big = { .pos = { cx, cy, d * PT_FILL, d * PT_FILL }, .center = { r * PT_FILL, r * PT_FILL }, .depth = z, .angle = rot };
    C2D_ImageTint t;
    uint32_t a = (uint32_t)(alpha * 255.0f + 0.5f);
    C2D_PlainImageTint(&t, RGBA(255, 255, 255, a > 255u ? 255u : a), 1.0f);
    if (clip) {
        C2D_Flush();
        C3D_AlphaTest(true, GPU_GREATER, 0);
        p.depth = z + PT_FRONT;
    }
    C2D_DrawImage(img, &p, &t);
    if (!clip) return;
    C2D_DrawImage(img, &big, &t);
    C2D_Flush();
    C3D_AlphaTest(false, GPU_ALWAYS, 0);   // citro2d's own setting
}

static void tri(float ax, float ay, uint32_t ca, float bx, float by, uint32_t cb, float qx, float qy, uint32_t cq,
                float z) {
    if (!draw_reserve(1)) return;
    C2D_DrawTriangle(ax, ay, ca, bx, by, cb, qx, qy, cq, z);
}

// Soft rim shadow: a band from r * (1 - PT_RIM_W) to the edge, clear at its inner edge and
// pt_rim_dark() at the rim, with a middle ring so the falloff is curved, not linear.
// The outer ring is circumscribed (r / cos(pi / n)) so no lit sliver shows between the
// chords and the round disc edge.
#define RIM_MAXSEG 128
static void draw_rim(float cx, float cy, float r, float sx, float sy, float alpha, float z) {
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
                tri(ax0, ay0, k0, bx0i, by0i, k0, bx1m, by1m, m, z);
                tri(ax0, ay0, k0, bx1m, by1m, m, ax1, ay1, pm, z);
                tri(ax1, ay1, pm, bx1m, by1m, m, bx2, by2, o, z);
                tri(ax1, ay1, pm, bx2, by2, o, ax2, ay2, po, z);
            }
        }
        pc = c; ps = s; pd = dk;
    }
}

void planettex_draw(int body, float cx, float cy, float r, float sx, float sy, float rot, float alpha) {
    if (body < 0 || body >= BODY_COUNT || alpha <= 0.0f || r < 1.0f) return;
    int idx = pt_tex_index(body);
    float ta = pt_tex_alpha(r) * alpha, z = 0.5f;
    if (idx >= 0 && ta > 0.004f) {
        z = clip_disc(cx, cy, r);
        draw_tex(idx, cx, cy, r, rot, ta, z);
        if (z < 0.5f) z += PT_FRONT;   // the rim goes over the picture
    }
    if (body != BODY_SUN && r >= 2.5f) draw_rim(cx, cy, r, sx, sy, alpha, z);
}

void planettex_over(int body, float cx, float cy, float r, float rot, float alpha) {
    int idx = pt_tex_index(body);
    float ta = pt_tex_alpha(r) * alpha;
    if (idx >= 0 && ta > 0.004f) draw_tex(idx, cx, cy, r, rot, ta, clip_disc(cx, cy, r));
}
