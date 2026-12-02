// greytex.c - see greytex.h.
#include <string.h>
#include "greytex.h"
#include "draw.h"

bool greytex_init(GreyTex *t, int texW, int texH, bool nearest) {
    memset(t, 0, sizeof *t);
    if (!C3D_TexInit(&t->tex, (u16)texW, (u16)texH, GPU_L8)) return false;
    GPU_TEXTURE_FILTER_PARAM f = nearest ? GPU_NEAREST : GPU_LINEAR;
    C3D_TexSetFilter(&t->tex, f, f);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    memset(t->tex.data, 255, t->tex.size);
    C3D_TexFlush(&t->tex);
    t->ok = true;
    return true;
}

void greytex_free(GreyTex *t) {
    if (t->ok) C3D_TexDelete(&t->tex);
    t->ok = false;
}

// The GPU keeps textures in 8x8 tiles, pixels inside a tile in Morton (Z) order.
static inline int tiled(int x, int y, int texW) {
    return ((((y >> 3) * (texW >> 3) + (x >> 3)) << 6) |
            ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) |
             ((y & 4) << 3)));
}

void greytex_upload(GreyTex *t, const uint8_t *grey, int w, int h, int stride) {
    if (!t->ok) return;
    int tw = t->tex.width, th = t->tex.height;
    if (w > tw) w = tw;
    if (h > th) h = th;
    uint8_t *d = (uint8_t *)t->tex.data;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = grey + y * stride;
        for (int x = 0; x < w; x++) d[tiled(x, y, tw)] = row[x];
    }
    C3D_TexFlush(&t->tex);
    t->w = w;
    t->h = h;
    t->sub.width = (u16)w;
    t->sub.height = (u16)h;
    t->sub.left = 0.0f;
    t->sub.top = 1.0f;
    t->sub.right = (float)w / (float)tw;
    t->sub.bottom = 1.0f - (float)h / (float)th;
}

void greytex_draw(const GreyTex *t, float x, float y, float scale) {
    if (!t->ok || t->w == 0 || !draw_reserve(1)) return;
    C2D_Image img = { (C3D_Tex *)&t->tex, &t->sub };
    C2D_DrawImageAt(img, x, y, 0.5f, NULL, scale, scale);
}
