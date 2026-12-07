// icon_preview.c - host picture of the builder's category tab bar (source/game/builder_icons.c).
// A tiny software rasteriser stands in for draw.h (pixel-centre sampling, no anti-aliasing, like the
// GPU's flat fills), the tab panels use the colours of builder_bot.c draw_picker, and the geometry is
// the normal layout of builder_logic.c (5 columns of 26 px x 2 rows of 22 px; 6 x 22 px with LEGACY).
// Output: a P6 .ppm of the 132 x 44 px tab bar; tools/art/icon_preview.py scales it up.
// Build + run: py -3 -X utf8 tools/art/icon_preview.py [out.png]
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../source/game/builder.h"
#include "../../source/gfx/draw.h"

#define W 132
#define H 44
#define UI_TEXT RGB(236, 238, 240)
#define UI_ACCENT RGB(255, 168, 64)
static float fb[H][W][3];

static void put(int x, int y, uint32_t c) {
    float a = (float)((c >> 24) & 255) / 255.0f;
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    fb[y][x][0] += ((float)(c & 255) - fb[y][x][0]) * a;
    fb[y][x][1] += ((float)((c >> 8) & 255) - fb[y][x][1]) * a;
    fb[y][x][2] += ((float)((c >> 16) & 255) - fb[y][x][2]) * a;
}
void draw_rect(float x, float y, float w, float h, uint32_t c) {
    for (int j = 0; j < H; j++)
        for (int i = 0; i < W; i++)
            if ((float)i + 0.5f >= x && (float)i + 0.5f < x + w && (float)j + 0.5f >= y && (float)j + 0.5f < y + h) put(i, j, c);
}
void draw_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c) {
    for (int j = 0; j < H; j++)
        for (int i = 0; i < W; i++) {
            float px = (float)i + 0.5f, py = (float)j + 0.5f;
            float d1 = (px - x2) * (y1 - y2) - (x1 - x2) * (py - y2);
            float d2 = (px - x3) * (y2 - y3) - (x2 - x3) * (py - y3);
            float d3 = (px - x1) * (y3 - y1) - (x3 - x1) * (py - y1);
            int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
            if (!(neg && pos)) put(i, j, c);
        }
}
void draw_circle(float x, float y, float r, uint32_t c) {
    for (int j = 0; j < H; j++)
        for (int i = 0; i < W; i++) {
            float dx = (float)i + 0.5f - x, dy = (float)j + 0.5f - y;
            if (dx * dx + dy * dy <= r * r) put(i, j, c);
        }
}
void draw_line(float x1, float y1, float x2, float y2, float t, uint32_t c) {
    float dx = x2 - x1, dy = y2 - y1, l = sqrtf(dx * dx + dy * dy), nx, ny;
    if (l < 1e-4f) return;
    nx = -dy / l * t * 0.5f; ny = dx / l * t * 0.5f;
    draw_tri(x1 + nx, y1 + ny, x1 - nx, y1 - ny, x2 + nx, y2 + ny, c);
    draw_tri(x1 - nx, y1 - ny, x2 - nx, y2 - ny, x2 + nx, y2 + ny, c);
}

// the tab panel of builder_bot.c draw_picker: fill + 1 px edge
static void panel(float x, float y, float w, float h, uint32_t fill, uint32_t edge) {
    draw_rect(x, y, w, h, edge);
    draw_rect(x + 1, y + 1, w - 2, h - 2, fill);
}

int main(int argc, char **argv) {
    int sel = argc > 2 ? atoi(argv[2]) : CAT_FLAME;
    int legacy = argc > 3 ? atoi(argv[3]) : 0;
    int cols = legacy ? 6 : 5, tw = legacy ? 22 : 26;
    for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) { fb[j][i][0] = 18; fb[j][i][1] = 22; fb[j][i][2] = 30; }
    for (int c = 0; c < CAT_COUNT; c++) {
        if (c == CAT_LEGACY && !legacy) continue;
        float x = (float)((c % cols) * tw), y = (float)((c / cols) * 22), w = (float)tw, h = 22.0f;
        int on = c == sel, leg = c == CAT_LEGACY;
        uint32_t fill = leg ? RGB(40, 30, 56) : on ? RGB(84, 62, 34) : RGB(28, 32, 38);
        uint32_t edge = leg ? RGB(110, 80, 150) : on ? UI_ACCENT : RGB(80, 84, 88);
        panel(x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, fill, edge);
        bld_cat_icon(c, x + w * 0.5f, y + h * 0.5f, 17.0f, leg ? RGB(206, 160, 255) : on ? UI_ACCENT : UI_TEXT,
                     leg ? RGB(40, 30, 56) : on ? RGB(84, 62, 34) : RGB(40, 44, 50));
    }
    FILE *f = fopen(argv[1], "wb");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int j = 0; j < H; j++)
        for (int i = 0; i < W; i++)
            for (int k = 0; k < 3; k++) fputc((int)(fb[j][i][k] + 0.5f), f);
    fclose(f);
    return 0;
}
