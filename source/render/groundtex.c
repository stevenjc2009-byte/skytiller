// groundtex.c - draws the ground texture as upright strips of one tile. See groundtex.h.
#include "groundtex.h"

#include <3ds.h>
#include <citro2d.h>

#include "../core/mathx.h"
#include "../gfx/draw.h"
#include "../platform/log.h"

#define GT_PATH "romfs:/gfx/ground.t3x"

static C2D_SpriteSheet s_sheet;
static int s_tried;

static C2D_SpriteSheet sheet(void) {
    if (!s_tried) {
        s_tried = 1;
        s_sheet = C2D_SpriteSheetLoad(GT_PATH);
        if (!s_sheet || C2D_SpriteSheetCount(s_sheet) == 0) {
            log_printf("groundtex: %s missing or bad - plain ground", GT_PATH);
            s_sheet = NULL;
        } else {
            for (size_t i = 0; i < C2D_SpriteSheetCount(s_sheet); i++)
                C3D_TexSetFilter(C2D_SpriteSheetGetImage(s_sheet, i).tex, GPU_NEAREST, GPU_NEAREST);
            log_printf("groundtex: %s ok (%u images)", GT_PATH, (unsigned)C2D_SpriteSheetCount(s_sheet));
        }
    }
    return s_sheet;
}

// Texels (u0..u0+GT_COL, v0..v1) of the tile on a w x h px rectangle hanging down from its top
// middle (x, y), turned by `rot`, at depth z.
static void strip(C2D_Image img, int u0, int v0, int v1, float x, float y, float w, float h, float rot, float a,
                  float z) {
    Tex3DS_SubTexture cut = *img.subtex;
    float l = cut.left, r = cut.right, t = cut.top, b = cut.bottom, N = (float)GT_N;
    if (!draw_reserve(1)) return;
    cut.width = GT_COL;
    cut.height = (u16)(v1 - v0);
    cut.left = l + (r - l) * (float)u0 / N;
    cut.right = l + (r - l) * (float)(u0 + GT_COL) / N;
    cut.top = t + (b - t) * (float)v0 / N;
    cut.bottom = t + (b - t) * (float)v1 / N;
    img.subtex = &cut;
    C2D_DrawParams p = { .pos = { x, y, w, h }, .center = { w * 0.5f, 0.0f }, .depth = z, .angle = rot };
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, RGBA(255, 255, 255, (u32)(a * 255.0f)), 1.0f);
    C2D_DrawImage(img, &p, &tint);
}

static void level(const PdView *v, C2D_Image img, double R, Vec2d rel, double texel, float alpha, double ang0,
                  double step, const float *gr, int n, const float *lit) {
    int cols = gt_columns(R, texel), per = GT_N / GT_COL;
    double dA = SKY_TAU / (double)cols, scale = (double)v->cam->scale, px = texel * scale;
    long long k0 = (long long)floor(ang0 / dA), k1 = (long long)ceil((ang0 + step * (double)(n - 1)) / dA);
    float z = draw_under_depth();
    // A column wins only over what is above depth z: where two overlap the first one drawn stays.
    C2D_Flush();
    C3D_DepthTest(true, GPU_LESS, GPU_WRITE_ALL);
    if (k1 - k0 > 400) k1 = k0 + 400;   // never: 8 px columns give 60 on a screen
    for (long long k = k0; k < k1; k++) {
        double a0 = (double)k * dA, am = a0 + 0.5 * dA, ca = cos(am), sa = sin(am);
        double row = floor((R + gt_low(gr, n, (a0 - ang0) / step, (a0 + dA - ang0) / step)) / texel), r = row * texel;
        int li = (int)clampd((am - ang0) / step, 0.0, (double)(n - 1)), u = (int)(((k % per) + per) % per) * GT_COL;
        int left = GT_N * 2, vrow = (int)fmod(row, (double)GT_N);   // row numbers fall going down
        float al = alpha * (0.30f + 0.70f * lit[li]);
        float ux = (float)(ca * v->cs - sa * v->sn), uy = -(float)(ca * v->sn + sa * v->cs);   // "up" on screen
        float rot = atan2f(ux, -uy);
        Vec2f d = pd_proj(v, v2d(rel.x + r * ca, rel.y + r * sa));
        vrow = vrow ? GT_N - vrow : 0;
        while (left > 0 && r > texel * 4.0) {
            int cnt = GT_N - vrow, most = (int)(r * 0.12 / texel);   // short pieces where the sides close in
            if (most < 4) most = 4;
            if (cnt > left) cnt = left;
            if (cnt > most) cnt = most;
            float h = (float)((double)cnt * px), w = gt_strip_w(dA, r, scale);
            float x1 = d.x - ux * h, y1 = d.y - uy * h;
            float minx = fminf(d.x, x1) - w, maxx = fmaxf(d.x, x1) + w;
            float miny = fminf(d.y, y1) - w, maxy = fmaxf(d.y, y1) + w;
            if (maxx > 0.0f && minx < v->sw && maxy > 0.0f && miny < v->sh)
                strip(img, u, vrow, vrow + cnt, d.x, d.y, w, h + GT_OVER, rot, al, z);
            else if (miny > v->sh && uy < -0.3f) break;   // below the screen already
            d = v2f(x1, y1);
            r -= (double)cnt * texel;
            left -= cnt;
            vrow = (vrow + cnt) % GT_N;
        }
    }
    C2D_Flush();
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);   // citro2d's own setting
}

int groundtex_image(int i, C2D_Image *img) {
    C2D_SpriteSheet s = sheet();
    if (!s || (size_t)i >= C2D_SpriteSheetCount(s)) return 0;
    *img = C2D_SpriteSheetGetImage(s, (size_t)i);
    return 1;
}

void groundtex_draw(const PdView *v, int body, Vec2d rel, double ang0, double step, const float *gr, int n,
                    const float *lit) {
    double R = g_bodies[body].radius, texel;
    float fine, a = gt_alpha((float)R * v->cam->scale);
    C2D_SpriteSheet s = sheet();
    size_t kind = (size_t)gt_kind(body);
    if (!s || a < 0.01f || n < 2 || kind >= C2D_SpriteSheetCount(s)) return;
    C2D_Image img = C2D_SpriteSheetGetImage(s, kind);
    gt_level(v->cam->scale, &texel, &fine);
    if (fine > 0.01f) level(v, img, R, rel, texel, a * fine, ang0, step, gr, n, lit);
    if (fine < 0.99f) level(v, img, R, rel, texel * 2.0, a * (1.0f - fine), ang0, step, gr, n, lit);
}
