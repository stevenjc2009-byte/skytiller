// bmp.c - see bmp.h.
#include <string.h>
#include "bmp.h"

static void put16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    put16(p, v & 0xFFFFu);
    put16(p + 2, v >> 16);
}

size_t bmp_size(int w, int h) { return BMP_HEADER + (size_t)w * 3 * (size_t)h; }

void bmp_from_screen(const uint8_t *lin, int w, int h, uint8_t *out) {
    const size_t row = (size_t)w * 3;
    memset(out, 0, BMP_HEADER);
    out[0] = 'B';
    out[1] = 'M';
    put32(out + 2, (uint32_t)bmp_size(w, h));
    put32(out + 10, BMP_HEADER);
    put32(out + 14, 40);
    put32(out + 18, (uint32_t)w);
    put32(out + 22, (uint32_t)h);   // positive height: the bottom row of the picture comes first
    put16(out + 26, 1);
    put16(out + 28, 24);
    put32(out + 34, (uint32_t)(row * (size_t)h));
    for (int up = 0; up < h; up++) {   // `up` counts from the bottom of the screen
        uint8_t *dst = out + BMP_HEADER + (size_t)up * row;
        for (int x = 0; x < w; x++) memcpy(dst + x * 3, lin + ((size_t)x * (size_t)h + (size_t)up) * 3, 3);
    }
}
