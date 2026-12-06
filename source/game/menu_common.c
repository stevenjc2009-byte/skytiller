// menu_common.c - see menu_common.h.
#include <math.h>
#include "menu_common.h"
#include "game.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/audio.h"
#include "../platform/timing.h"
#include "../ui/ui.h"

void menu_apply_settings(void) {
    int m = g_game.settings.fpsMode;
    timing_force_mode(m == 30 || m == 60 ? m : 0);
    audio_set_volume(g_game.settings.soundVol, g_game.settings.musicVol);
    uiopt_set(g_game.settings.leftHand, g_game.settings.bigText, g_game.settings.dimPanels);
    gfx_set_clear_colors(RGB(0, 0, 4), RGB(4, 6, 10));
}

static uint32_t hash(uint32_t i) {
    i = i * 2654435761u + 0x9E3779B9u;
    i ^= i >> 15; i *= 2246822519u; i ^= i >> 13;
    return i;
}

static void stars(int n, float w, float h, float maxY, float t) {
    for (int i = 0; i < n; i++) {
        uint32_t r = hash((uint32_t)i);
        float x = (float)(r % (uint32_t)w);
        float y = (float)((r >> 12) % (uint32_t)maxY);
        float tw = 0.8f + 0.2f * sinf(t * 1.3f + (float)(r & 255));
        int b = (int)((60 + (r >> 24) % 150) * tw);
        float sz = (r & 0x700) == 0x700 ? 2.0f : 1.0f;
        if (sz > 1.0f) b = b > 200 ? b : 200;
        draw_rect(x, y, sz, sz, RGB(b, b, b + 20 > 255 ? 255 : b + 20));
    }
    (void)h;
}

void menu_top_stars(float t) {
    draw_gradient_v(0, 0, TOP_W, TOP_H, RGB(4, 7, 20), RGB(0, 0, 4));
    stars(90, TOP_W, TOP_H, TOP_H - 40, t);
}

void menu_top_planet(float planetH) {
    const float R = 520.0f;
    float cx = TOP_W * 0.5f - 30.0f;
    float top = TOP_H - planetH;
    float cy = top + R;
    // atmosphere glow: wide faint halos of scattered blue
    for (int i = 0; i < 5; i++) {
        float grow = 22.0f - (float)i * 4.5f;
        draw_circle(cx, cy, R + grow, RGBA(70, 130, 230, 10 + i * 4));
    }
    draw_circle(cx, cy, R + 1.5f, RGB(120, 176, 255));     // bright limb line
    draw_circle(cx, cy + 2.0f, R - 0.5f, RGB(34, 74, 138));  // thin lit rim of air
    draw_circle(cx, cy + 5.0f, R - 6.0f, RGB(22, 50, 100));
    draw_circle(cx, cy + 16.0f, R - 24.0f, RGB(14, 33, 72));
    draw_circle(cx, cy + 40.0f, R - 60.0f, RGB(8, 20, 48));
    // sun glint on the limb
    draw_circle(cx - 150.0f, top + 14.0f, 18.0f, RGBA(190, 220, 255, 22));
    draw_circle(cx - 150.0f, top + 12.0f, 9.0f, RGBA(230, 242, 255, 50));
}

void menu_bottom_bg(float t) {
    draw_gradient_v(0, 0, BOT_W, BOT_H, RGB(10, 13, 22), RGB(4, 5, 10));
    stars(28, BOT_W, BOT_H, BOT_H, t * 0.7f);
}

void menu_rule(float cx, float y, float halfW, uint32_t rgb) {
    uint32_t r = rgb & 0xFFu, g = (rgb >> 8) & 0xFFu, b = (rgb >> 16) & 0xFFu;
    draw_rect(cx - halfW, y, halfW * 2.0f, 1.0f, RGBA(r, g, b, 70));
    draw_rect(cx - halfW * 0.6f, y, halfW * 1.2f, 1.0f, RGBA(r, g, b, 140));
    draw_rect(cx - halfW * 0.25f, y, halfW * 0.5f, 1.0f, RGBA(r, g, b, 230));
}

void menu_bottom_heading(const char *text) {
    font_draw(BOT_W / 2, 9, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, text);
    menu_rule(BOT_W / 2, 30, 110, RGB(160, 200, 255));
}

void menu_fps_overlay(int onTop) {
    if (onTop && g_game.settings.showFps) timing_draw_overlay(4.0f, 4.0f);
}
