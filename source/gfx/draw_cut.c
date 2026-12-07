// draw_cut.c - see draw_cut.h
#include "draw_cut.h"
#include <math.h>
#include "draw.h"

#define CUT_DEPTH 0.5f   // as every sprite in draw.c

static bool cut_image(SheetId sheet, int idx, float sx, float sy, C2D_Image *out)
{
    C2D_SpriteSheet s = gfx_sheet(sheet);
    float m = fabsf(sx) > fabsf(sy) ? fabsf(sx) : fabsf(sy);
    if (m > 0.8f && gfx_sharp_image(sheet, idx, out)) return true;   // drawn large: the sharp copy, as draw.c
    if (!s || idx < 0 || (size_t)idx >= C2D_SpriteSheetCount(s)) return false;
    *out = C2D_SpriteSheetGetImage(s, (size_t)idx);
    return true;
}

void draw_sprite_cut(SheetId sheet, int idx, float u0, float v0, float u1, float v1, float x, float y, float cx,
                     float cy, float rot, float sx, float sy, uint32_t tint, bool flipx)
{
    C2D_Image img;
    if (u1 - u0 < 0.001f || v1 - v0 < 0.001f || !cut_image(sheet, idx, sx, sy, &img) || !draw_reserve(1)) return;
    Tex3DS_SubTexture cut = *img.subtex;
    if (Tex3DS_SubTextureRotated(&cut)) return;   // the atlases are packed without rotation (gfx/*.t3s)
    float l = cut.left, r = cut.right, t = cut.top, b = cut.bottom;
    cut.left = l + (r - l) * u0;
    cut.right = l + (r - l) * u1;
    cut.top = t + (b - t) * v0;
    cut.bottom = t + (b - t) * v1;
    if (flipx) {
        float f = cut.left;
        cut.left = cut.right;
        cut.right = f;
    }
    float w = (float)cut.width * (u1 - u0) * sx, h = (float)cut.height * (v1 - v0) * sy;
    img.subtex = &cut;
    C2D_DrawParams p = {
        .pos = { x, y, w, h },
        .center = { cx * w, cy * h },
        .depth = CUT_DEPTH,
        .angle = rot,
    };
    C2D_ImageTint tn;
    C2D_PlainImageTint(&tn, tint, 1.0f);
    C2D_DrawImage(img, &p, &tn);
}
