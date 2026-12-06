// test_bmp.c - the screen copy (columns, bottom pixel first) comes out as an upright BMP (NEW-11).
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "core/bmp.h"

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Pixel at screen (x, y), y = 0 the top, read the way a PC reads a bottom-up BMP.
static const uint8_t *px(const uint8_t *bmp, int w, int h, int x, int y) {
    return bmp + BMP_HEADER + (size_t)(h - 1 - y) * (size_t)w * 3 + (size_t)x * 3;
}

TEST(bmp_corners_land_where_they_were_on_screen) {
    const int w = 400, h = 240;
    uint8_t *lin = (uint8_t *)calloc((size_t)w * h, 3);
    uint8_t *out = (uint8_t *)malloc(bmp_size(w, h));
    CHECK(lin && out);
    if (!lin || !out) return;
    for (int x = 0; x < w; x++)
        for (int y = 0; y < h; y++) {   // every pixel says where it is
            uint8_t *p = lin + ((size_t)x * h + (size_t)(h - 1 - y)) * 3;
            p[0] = (uint8_t)x;
            p[1] = (uint8_t)y;
            p[2] = (uint8_t)(x >> 8);
        }
    bmp_from_screen(lin, w, h, out);
    CHECK(out[0] == 'B' && out[1] == 'M' && le32(out + 10) == 54 && le32(out + 14) == 40);
    CHECK(le32(out + 18) == 400 && le32(out + 22) == 240 && out[28] == 24);
    CHECK(bmp_size(w, h) == 288054 && le32(out + 2) == 288054);
    int wrong = 0;
    for (int x = 0; x < w; x++)
        for (int y = 0; y < h; y++) {
            const uint8_t *p = px(out, w, h, x, y);
            wrong += p[0] != (uint8_t)x || p[1] != (uint8_t)y || p[2] != (uint8_t)(x >> 8);
        }
    CHECK_MSG(wrong == 0, "%d pixels in the wrong place", wrong);
    free(lin);
    free(out);
}
