// greytex.h - a grey (8-bit luminance) texture filled from the CPU each time it changes:
// the QR share code (one texel a module) and the camera preview of the QR scanner.
#ifndef SKY_GREYTEX_H
#define SKY_GREYTEX_H

#include <stdbool.h>
#include <stdint.h>
#include <citro2d.h>

typedef struct {
    C3D_Tex tex;
    Tex3DS_SubTexture sub;
    int w, h;      // picture size in the texture (top-left)
    bool ok;
} GreyTex;

// Texture of texW x texH (powers of two, >= 8). False = out of GPU memory.
bool greytex_init(GreyTex *t, int texW, int texH, bool nearest);
void greytex_free(GreyTex *t);
// Picture w x h (<= the texture), row stride `stride` bytes, 0 = black.
void greytex_upload(GreyTex *t, const uint8_t *grey, int w, int h, int stride);
// Draw it with its top-left at (x,y), scaled. One draw object.
void greytex_draw(const GreyTex *t, float x, float y, float scale);

#endif
