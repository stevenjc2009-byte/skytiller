// test_qr_util.h - draws a QR code into a grey "camera picture" for the scanner tests:
// module size, rotation, perspective, blur, noise and contrast are all adjustable.
#ifndef SKY_TEST_QR_UTIL_H
#define SKY_TEST_QR_UTIL_H

#include <stdint.h>
#include "core/qr.h"

#define QRT_MAX_W 640
#define QRT_MAX_H 480

typedef struct {
    float ms;         // module size (px) at the picture centre
    float ang;        // rotation (degrees)
    float persp;      // perspective: 0 = flat; 0.2 = the right side is clearly nearer
    int blur;         // 3x3 box blur passes
    float noise;      // Gaussian-like noise, standard deviation in grey levels
    float contrast;   // 1 = black on white, 0.4 = dark grey on light grey
    unsigned seed;    // noise seed
} QrtView;

// Picture w x h (<= QRT_MAX_W x QRT_MAX_H) of q centred, the rest white paper.
void qrt_render(const QrCode *q, const QrtView *v, uint8_t *img, int w, int h);

// qr_scan with a static work buffer. Returns qr_scan's result.
int qrt_scan(const uint8_t *img, int w, int h, uint8_t *out, int cap, int *outLen);

// Binary PGM (P5) file -> img (at most cap bytes). Returns 0 and the size, or -1.
int qrt_read_pgm(const char *path, uint8_t *img, int cap, int *w, int *h);

#endif
