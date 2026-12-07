// draw.c - see draw.h
#include "draw.h"
#include "../core/uiopt.h"

#include <math.h>

#include "../core/limits.h"

#define DEPTH 0.5f

static int s_count, s_dropped, s_keep, s_under;

void draw_reset_count(void)
{
    s_count = 0;
    s_dropped = 0;
    s_keep = 0;
    s_under = 0;
}

float draw_under_depth(void)
{
    if (s_under < 200) s_under++;
    return DEPTH - 0.002f * (float)s_under;
}

void draw_keep_ui(bool on) { s_keep = on ? DRAW_UI_KEEP : 0; }

int draw_count(void) { return s_count; }
int draw_dropped(void) { return s_dropped; }

// Every texture-sheet or solid/textured switch is a citro2d flush (~40-70 words of GPU commands);
// the buffer (C3D_DEFAULT_CMDBUF_SIZE) is shared by both screens and a full one crashes the app,
// so draws also stop while the words left are under LIM_CMD_MARGIN (plus LIM_CMD_UI_KEEP under a UI keep).

bool draw_reserve(int n)
{
    if (s_count + n > DRAW_BUDGET - s_keep ||
        !limit_cmd_room(gpuCmdBufOffset, gpuCmdBufSize, LIM_CMD_MARGIN + (s_keep ? LIM_CMD_UI_KEEP : 0))) {
        s_dropped += n;
        limit_hit(LIM_DRAW, n);
        return false;
    }
    s_count += n;
    return true;
}

static bool get_image(SheetId sheet, int idx, C2D_Image *out)
{
    C2D_SpriteSheet s = gfx_sheet(sheet);
    if (!s || idx < 0 || (size_t)idx >= C2D_SpriteSheetCount(s)) return false;
    *out = C2D_SpriteSheetGetImage(s, (size_t)idx);
    return true;
}

// Drawn larger than about its own pixels: the sharp (2x) copy of the same art, if there is one.
// Smaller: the normal copy, which suits that size better (the sharp one would shimmer).
static bool get_image_at(SheetId sheet, int idx, float sx, float sy, C2D_Image *out)
{
    float s = fabsf(sx) > fabsf(sy) ? fabsf(sx) : fabsf(sy);
    if (s > 0.8f && gfx_sharp_image(sheet, idx, out)) return true;
    return get_image(sheet, idx, out);
}

void draw_sprite_size(SheetId sheet, int idx, float *w, float *h)
{
    C2D_Image img;
    if (!get_image(sheet, idx, &img)) {
        *w = *h = 0.0f;
        return;
    }
    *w = img.subtex->width;
    *h = img.subtex->height;
}

void draw_sprite(SheetId sheet, int idx, float x, float y, float cx, float cy,
                 float rot, float sx, float sy, uint32_t tint, bool flipx)
{
    C2D_Image img;
    if (!get_image_at(sheet, idx, sx, sy, &img) || !draw_reserve(1)) return;
    Tex3DS_SubTexture flipped;
    if (flipx) {
        // Swapping left/right mirrors the image horizontally for both plain
        // and rotated atlas entries (see Tex3DS_SubTexture* corner helpers).
        flipped = *img.subtex;
        float t = flipped.left;
        flipped.left = flipped.right;
        flipped.right = t;
        img.subtex = &flipped;
    }
    float w = img.subtex->width * sx, h = img.subtex->height * sy;
    C2D_DrawParams p = {
        .pos = { x, y, w, h },
        .center = { cx * w, cy * h },
        .depth = DEPTH,
        .angle = rot,
    };
    C2D_ImageTint t;
    C2D_PlainImageTint(&t, sheet == SHEET_UI ? uiopt_ink(tint) : tint, 1.0f);   // icons soften with dim panels
    C2D_DrawImage(img, &p, &t);
}

void draw_sprite_rows(SheetId sheet, int idx, float v0, float v1, float x, float y, float cx,
                      float cy, float rot, float sx, float sy, uint32_t tint, bool flipx)
{
    C2D_Image img;
    if (v1 - v0 < 0.001f || !get_image_at(sheet, idx, sx, sy, &img) || !draw_reserve(1)) return;
    Tex3DS_SubTexture cut = *img.subtex;
    float a = cut.top, b = cut.bottom;   // image top -> bottom runs a -> b (b -> a when rotated)
    if (Tex3DS_SubTextureRotated(&cut)) {
        cut.bottom = b + (a - b) * v0;
        cut.top = b + (a - b) * v1;
    } else {
        cut.top = a + (b - a) * v0;
        cut.bottom = a + (b - a) * v1;
    }
    if (flipx) {
        float t = cut.left;
        cut.left = cut.right;
        cut.right = t;
    }
    float w = (float)cut.width * sx, h = (float)cut.height * (v1 - v0) * sy;
    img.subtex = &cut;
    C2D_DrawParams p = {
        .pos = { x, y, w, h },
        .center = { cx * w, cy * h },
        .depth = DEPTH,
        .angle = rot,
    };
    C2D_ImageTint t;
    C2D_PlainImageTint(&t, tint, 1.0f);
    C2D_DrawImage(img, &p, &t);
}

void draw_rect(float x, float y, float w, float h, uint32_t c)
{
    if (w <= 0.0f || h <= 0.0f || !draw_reserve(1)) return;
    C2D_DrawRectSolid(x, y, DEPTH, w, h, c);
}

void draw_rect_outline(float x, float y, float w, float h, float t, uint32_t c)
{
    if (w <= 0.0f || h <= 0.0f) return;
    if (2.0f * t >= w || 2.0f * t >= h) {
        draw_rect(x, y, w, h, c);
        return;
    }
    if (!draw_reserve(4)) return;
    C2D_DrawRectSolid(x, y, DEPTH, w, t, c);
    C2D_DrawRectSolid(x, y + h - t, DEPTH, w, t, c);
    C2D_DrawRectSolid(x, y + t, DEPTH, t, h - 2.0f * t, c);
    C2D_DrawRectSolid(x + w - t, y + t, DEPTH, t, h - 2.0f * t, c);
}

void draw_line(float x1, float y1, float x2, float y2, float thick, uint32_t c)
{
    if (!draw_reserve(1)) return;
    C2D_DrawLine(x1, y1, c, x2, y2, c, thick, DEPTH);
}

void draw_circle(float x, float y, float r, uint32_t c)
{
    if (r <= 0.0f || !draw_reserve(1)) return;
    C2D_DrawCircleSolid(x, y, DEPTH, r, c);
}

void draw_gradient_v(float x, float y, float w, float h, uint32_t top, uint32_t bottom)
{
    if (w <= 0.0f || h <= 0.0f || !draw_reserve(1)) return;
    C2D_DrawRectangle(x, y, DEPTH, w, h, top, top, bottom, bottom);
}

void draw_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c)
{
    if (!draw_reserve(1)) return;
    C2D_DrawTriangle(x1, y1, c, x2, y2, c, x3, y3, c, DEPTH);
}

void draw_clip(float x, float y, float w, float h, int screenW)
{
    C2D_Flush();   // what is queued so far is drawn unclipped
    // the screens are rotated 90 degrees on the GPU: scissor x runs along the screen's short side
    C3D_SetScissor(GPU_SCISSOR_NORMAL, (u32)(240.0f - (y + h)), (u32)((float)screenW - (x + w)),
                   (u32)(240.0f - y), (u32)((float)screenW - x));
}

void draw_clip_end(void)
{
    C2D_Flush();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}

static void flat_panel(float x, float y, float w, float h, uint32_t fill, uint32_t edge)
{
    if (w < 6.0f || h < 6.0f) {
        draw_rect(x, y, w, h, fill);
        return;
    }
    if (!draw_reserve(13)) return;
    // Fill with 2px rounded corners.
    C2D_DrawRectSolid(x + 2, y, DEPTH, w - 4, h, fill);
    C2D_DrawRectSolid(x + 1, y + 1, DEPTH, 1, h - 2, fill);
    C2D_DrawRectSolid(x + w - 2, y + 1, DEPTH, 1, h - 2, fill);
    C2D_DrawRectSolid(x, y + 2, DEPTH, 1, h - 4, fill);
    C2D_DrawRectSolid(x + w - 1, y + 2, DEPTH, 1, h - 4, fill);
    // 1px edge following the rounded outline.
    C2D_DrawRectSolid(x + 2, y, DEPTH, w - 4, 1, edge);
    C2D_DrawRectSolid(x + 2, y + h - 1, DEPTH, w - 4, 1, edge);
    C2D_DrawRectSolid(x, y + 2, DEPTH, 1, h - 4, edge);
    C2D_DrawRectSolid(x + w - 1, y + 2, DEPTH, 1, h - 4, edge);
    C2D_DrawRectSolid(x + 1, y + 1, DEPTH, 1, 1, edge);
    C2D_DrawRectSolid(x + w - 2, y + 1, DEPTH, 1, 1, edge);
    C2D_DrawRectSolid(x + 1, y + h - 2, DEPTH, 1, 1, edge);
    C2D_DrawRectSolid(x + w - 2, y + h - 2, DEPTH, 1, 1, edge);
}

void draw_panel(float x, float y, float w, float h, uint32_t fill, uint32_t edge)
{
    flat_panel(x, y, w, h, uiopt_fill(fill), uiopt_edge(edge));
}

void draw_swatch(float x, float y, float w, float h, uint32_t fill, uint32_t edge)
{
    flat_panel(x, y, w, h, fill, uiopt_edge(edge));
}
