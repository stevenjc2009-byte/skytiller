// groundtex.c - draws the ground texture: per layer, one upright rectangle per terrain span.
// See groundtex.h. The maths (which rectangles, which texture coordinates) is gt_plan().
#include "groundtex.h"

#include <3ds.h>
#include <citro2d.h>

#include "../core/mathx.h"
#include "../gfx/draw.h"
#include "../platform/log.h"

#define GT_PATH "romfs:/gfx/ground.t3x"          // the rocks' atlas
#define GT_TILE_PATH "romfs:/gfx/gt_%s.t3x"      // one tiling picture per kind

static C2D_SpriteSheet s_sheet;
static int s_tried;
static C2D_SpriteSheet s_tile[GT_KINDS];
static int s_tile_tried;

static C2D_SpriteSheet sheet(void) {
    if (!s_tried) {
        s_tried = 1;
        s_sheet = C2D_SpriteSheetLoad(GT_PATH);
        if (!s_sheet || C2D_SpriteSheetCount(s_sheet) == 0) {
            log_printf("groundtex: %s missing or bad - no rocks", GT_PATH);
            s_sheet = NULL;
        } else {
            for (size_t i = 0; i < C2D_SpriteSheetCount(s_sheet); i++)
                C3D_TexSetFilter(C2D_SpriteSheetGetImage(s_sheet, i).tex, GPU_NEAREST, GPU_NEAREST);
            log_printf("groundtex: %s ok (%u images)", GT_PATH, (unsigned)C2D_SpriteSheetCount(s_sheet));
        }
    }
    return s_sheet;
}

// The tiling picture of a kind: smooth sampling, repeating (it is a texture of its own, not part
// of an atlas, so the GPU may wrap it).
static int tile(int kind, C2D_Image *img) {
    if (!s_tile_tried) {
        s_tile_tried = 1;
        for (int k = 0; k < GT_KINDS; k++) {
            char path[64];
            const char *name = "";
            for (int i = 0; i < g_gt_kind_rows; i++)
                if (g_gt_kinds[i].kind == k) { name = g_gt_kinds[i].file; break; }
            snprintf(path, sizeof path, GT_TILE_PATH, name);
            s_tile[k] = C2D_SpriteSheetLoad(path);
            if (!s_tile[k] || C2D_SpriteSheetCount(s_tile[k]) == 0) {
                log_printf("groundtex: %s missing or bad - no ground texture of kind %d", path, k);
                s_tile[k] = NULL;
                continue;
            }
            C2D_Image im = C2D_SpriteSheetGetImage(s_tile[k], 0);
            C3D_TexSetFilter(im.tex, GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(im.tex, GPU_REPEAT, GPU_REPEAT);
        }
    }
    if (kind < 0 || kind >= GT_KINDS || !s_tile[kind]) return 0;
    *img = C2D_SpriteSheetGetImage(s_tile[kind], 0);
    return 1;
}

// One rectangle of the plan: its own cut of the tile (coordinates past 1 repeat), lit at its two
// edges, fading out at the bottom if it was cut short.
static void rect(C2D_Image img, const GtRect *r, float a, float z) {
    Tex3DS_SubTexture cut = *img.subtex;
    float l = cut.left, rr = cut.right, t = cut.top, b = cut.bottom;
    C2D_ImageTint tint;
    u32 cl = RGBA(255, 255, 255, (u32)(r->al * a * 255.0f)), cr = RGBA(255, 255, 255, (u32)(r->ar * a * 255.0f));
    if (!draw_reserve(1)) return;
    cut.width = GT_TILE;
    cut.height = GT_TILE;
    cut.left = l + (rr - l) * r->u0;
    cut.right = l + (rr - l) * r->u1;
    cut.top = t + (b - t) * r->v0;       // t > b: the picture is stored upside down, so top > bottom
    cut.bottom = t + (b - t) * r->v1;
    img.subtex = &cut;
    C2D_SetImageTint(&tint, C2D_TopLeft, cl, 1.0f);
    C2D_SetImageTint(&tint, C2D_TopRight, cr, 1.0f);
    C2D_SetImageTint(&tint, C2D_BotLeft, r->fade ? (cl & 0x00FFFFFFu) : cl, 1.0f);
    C2D_SetImageTint(&tint, C2D_BotRight, r->fade ? (cr & 0x00FFFFFFu) : cr, 1.0f);
    C2D_DrawParams p = { .pos = { r->x, r->y, r->w, r->h }, .center = { r->w * 0.5f, 0.0f }, .depth = z,
                         .angle = r->rot };
    C2D_DrawImage(img, &p, &tint);
}

static void layer(const PdView *v, C2D_Image img, double R, Vec2d rel, GtLayer ly, float alpha, double ang0,
                  double step, const float *gr, int n, const float *lit) {
    static GtRect plan[GT_MAX_RECTS];
    int cnt = gt_plan(v, R, rel, ly.m, ang0, step, gr, n, lit, plan, GT_MAX_RECTS);
    float z = draw_under_depth();
    if (cnt == 0) return;
    // A rectangle wins only over what is above depth z: where two of this layer overlap the first
    // one drawn stays (the second layer, at a lower z, goes over the first).
    C2D_Flush();
    C3D_DepthTest(true, GPU_LESS, GPU_WRITE_ALL);
    for (int i = 0; i < cnt; i++) rect(img, &plan[i], alpha * ly.w, z);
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
    double R = g_bodies[body].radius;
    float a = gt_alpha((float)R * v->cam->scale);
    GtLayer ly[2];
    C2D_Image img;
    if (a < 0.01f || n < 2 || !tile(gt_kind(body), &img)) return;
    int nl = gt_layers(v->cam->scale, ly);
    for (int i = 0; i < nl; i++) layer(v, img, R, rel, ly[i], a, ang0, step, gr, n, lit);
}
