// ui.c - see ui.h.
#include "ui.h"
#include "../core/tapmute.h"
#include "../core/touchgate.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/audio.h"
#include "../platform/input.h"

static int s_down_x = -1000, s_down_y = -1000;

static bool inside(int px, int py, float x, float y, float w, float h) {
    return (float)px >= x && (float)px < x + w && (float)py >= y && (float)py < y + h;
}

void ui_update(void) {
    if (input_touch_down()) { s_down_x = input_touch_x(); s_down_y = input_touch_y(); }
}

void ui_drop_touch(void) { s_down_x = s_down_y = -1000; }

bool ui_tap(float x, float y, float w, float h) {
    bool hit = input_touch_up() && inside(s_down_x, s_down_y, x, y, w, h) &&
               inside(input_touch_x(), input_touch_y(), x, y, w, h);
    if (hit && !tapmute_silent(input_touch_x(), input_touch_y())) audio_play(SND_TAP, 1.0f);   // greyed: silent
    return hit;
}

static bool ui_touch_started_in(float x, float y, float w, float h) {
    return input_touch_held() && inside(s_down_x, s_down_y, x, y, w, h);
}

bool ui_touching(float x, float y, float w, float h) {
    if (touchgate_on()) return false;   // drawing a control a dialog covers: no pressed look
    return ui_touch_started_in(x, y, w, h) && inside(input_touch_x(), input_touch_y(), x, y, w, h);
}

int ui_touch_y(void) { return input_touch_y(); }

void ui_panel(float x, float y, float w, float h) {
    tapmute_add(x, y, w, h, 0);
    draw_panel(x, y, w, h, UI_PANEL_FILL, UI_PANEL_EDGE);
}

void ui_button(float x, float y, float w, float h, int icon, const char *label, int flags) {
    tapmute_add(x, y, w, h, flags & UI_DISABLED);
    bool pressed = !(flags & UI_DISABLED) && ui_touching(x, y, w, h);
    uint32_t fill = pressed ? RGBA(70, 78, 88, 230)
                  : (flags & UI_ON) ? RGBA(84, 62, 34, 225) : UI_PANEL_FILL;
    uint32_t edge = (flags & UI_ON) ? UI_ACCENT : UI_PANEL_EDGE;
    draw_panel(x, y, w, h, fill, edge);
    uint32_t col = (flags & UI_DISABLED) ? UI_DIM : ((flags & UI_ON) ? UI_ACCENT : UI_TEXT);
    float th = label ? (float)font_small_h() : 0.0f;
    float iw = 0.0f, ih = 0.0f;
    if (icon >= 0) draw_sprite_size(SHEET_UI, icon, &iw, &ih);
    if ((flags & UI_ROW) && icon >= 0 && label) {
        float s = ih > h - 4.0f && ih > 0.0f ? (h - 4.0f) / ih : 1.0f;   // short rows: the icon shrinks to fit
        draw_sprite(SHEET_UI, icon, x + 24.0f, y + h * 0.5f, 0.5f, 0.5f, 0.0f, s, s, col, false);
        font_draw(x + 46.0f, y + h * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, label);
        return;
    }
    bool both = icon >= 0 && label && ih + th + 3.0f <= h - 2.0f;
    if (icon >= 0 && (both || !label)) {
        float iy = both ? y + (h - ih - th - 2.0f) * 0.5f + ih * 0.5f : y + h * 0.5f;
        draw_sprite(SHEET_UI, icon, x + w * 0.5f, iy, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f, col, false);
        if (both)
            font_draw(x + w * 0.5f, iy + ih * 0.5f + 2.0f, 1.0f, col, FONT_CENTER, label);
    } else if (label) {
        font_draw(x + w * 0.5f, y + h * 0.5f, 1.0f, col, FONT_CENTER | FONT_VCENTER, label);
    }
}

void ui_bar(float x, float y, float w, float h, float v, uint32_t col) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    draw_rect(x, y, w, h, RGBA(0, 0, 0, 140));
    if (v > 0.0f) draw_rect(x + 1.0f, y + 1.0f, (w - 2.0f) * v, h - 2.0f, col);
}
