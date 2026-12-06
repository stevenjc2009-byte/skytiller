// uiopt.c - see uiopt.h.
#include "uiopt.h"

#define BRIGHT 150u   // only colours brighter than this are softened

static bool s_left, s_big, s_dim;

void uiopt_set(int leftHand, int bigText, int dimPanels) {
    s_left = leftHand != 0;
    s_big = bigText != 0;
    s_dim = dimPanels != 0;
}

bool uiopt_left(void) { return s_left; }
bool uiopt_big(void) { return s_big; }
bool uiopt_dim(void) { return s_dim; }

float uiopt_mx(float x, float w) { return s_left ? UIOPT_BOT_W - x - w : x; }

static uint32_t scale_rgb(uint32_t c, uint32_t num, uint32_t den) {
    uint32_t r = (c & 255u) * num / den, g = ((c >> 8) & 255u) * num / den, b = ((c >> 16) & 255u) * num / den;
    return (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
}

uint32_t uiopt_ink(uint32_t c) {
    if (!s_dim) return c;
    uint32_t r = c & 255u, g = (c >> 8) & 255u, b = (c >> 16) & 255u;
    uint32_t m = r > g ? r : g;
    if (b > m) m = b;
    return m > BRIGHT ? scale_rgb(c, BRIGHT + (m - BRIGHT) / 2u, m) : c;
}

uint32_t uiopt_fill(uint32_t c) {
    if (!s_dim) return c;
    uint32_t a = c >> 24;
    // A faint wash over a panel only gets fainter: made solid it would be a grey tile.
    if (a < 128u) return (c & 0x00FFFFFFu) | ((a * 7u / 10u) << 24);
    a += (255u - a) * 2u / 3u;   // less of a bright sky shows through
    return (scale_rgb(c, 9u, 20u) & 0x00FFFFFFu) | (a << 24);
}

uint32_t uiopt_edge(uint32_t c) {
    if (!s_dim) return c;
    uint32_t a = c >> 24;
    if (a >= 128u) return uiopt_ink(c);   // a coloured "this one is on" edge
    return (c & 0x00FFFFFFu) | ((a * 7u / 10u) << 24);
}
