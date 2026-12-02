// test_qr_util.c - see test_qr_util.h.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_qr_util.h"

static int module_at(const QrCode *q, const QrtView *v, float px, float py, int w, int h) {
    float dx = px - (float)w * 0.5f, dy = py - (float)h * 0.5f;
    float a = v->ang * 3.14159265f / 180.0f, c = cosf(a), s = sinf(a);
    float u = c * dx + s * dy, t = -s * dx + c * dy;   // undo the rotation
    float d = 1.0f + v->persp * u / (float)w;           // projective: a homography as well
    if (d < 0.05f) return 0;
    float mx = u / d / v->ms + (float)q->size * 0.5f, my = t / d / v->ms + (float)q->size * 0.5f;
    if (mx < 0.0f || my < 0.0f || mx >= (float)q->size || my >= (float)q->size) return 0;
    return q->m[(int)my * q->size + (int)mx];
}

static unsigned s_rng;
static float urand(void) {   // 0..1
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) / 16777216.0f;
}

void qrt_render(const QrCode *q, const QrtView *v, uint8_t *img, int w, int h) {
    static float f[QRT_MAX_W * QRT_MAX_H], g[QRT_MAX_W * QRT_MAX_H];
    float hi = 128.0f + 127.0f * v->contrast, lo = 128.0f - 127.0f * v->contrast;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {   // 2x2 samples a pixel: soft edges like a lens
            int n = 0;
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++)
                    n += module_at(q, v, (float)x + 0.25f + 0.5f * (float)i,
                                   (float)y + 0.25f + 0.5f * (float)j, w, h);
            f[y * w + x] = hi + (lo - hi) * (float)n / 4.0f;
        }
    for (int p = 0; p < v->blur; p++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float sum = 0.0f;
                int n = 0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++) {
                        int xx = x + i, yy = y + j;
                        if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                        sum += f[yy * w + xx];
                        n++;
                    }
                g[y * w + x] = sum / (float)n;
            }
        memcpy(f, g, sizeof(float) * (size_t)(w * h));
    }
    s_rng = v->seed * 2654435761u + 1u;
    for (int i = 0; i < w * h; i++) {
        float e = (urand() + urand() + urand() + urand() - 2.0f) / 0.57735f;   // sd 1
        float val = f[i] + e * v->noise;
        img[i] = (uint8_t)(val < 0.0f ? 0 : val > 255.0f ? 255 : (int)(val + 0.5f));
    }
}

int qrt_scan(const uint8_t *img, int w, int h, uint8_t *out, int cap, int *outLen) {
    static uint8_t work[QRT_MAX_W * QRT_MAX_H * 2];
    if (qr_scan_work_size(w, h) > (int)sizeof work) return -9;
    return qr_scan(img, w, h, work, out, cap, outLen);
}

int qrt_read_pgm(const char *path, uint8_t *img, int cap, int *w, int *h) {
    FILE *f = fopen(path, "rb");
    int mx;
    if (!f) return -1;
    if (fscanf(f, "P5 %d %d %d", w, h, &mx) != 3 || mx != 255 || *w * *h > cap || fgetc(f) < 0 ||
        fread(img, 1, (size_t)(*w * *h), f) != (size_t)(*w * *h)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}
