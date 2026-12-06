// font.c - see font.h
#include "font.h"
#include "../core/uiopt.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#include "draw.h"

#define GLYPHS 95   // ASCII 32..126; large set starts at index 95

static const uint32_t s_shadow = RGBA(0, 0, 0, 180);   // black, 70% alpha

#define TALL_BASE (2 * GLYPHS)

static bool s_tall;

bool font_set_tall(bool on)
{
    const bool was = s_tall;
    s_tall = on;
    return was;
}
int font_small_h(void) { return s_tall ? FONT_TALL_H : FONT_SMALL_H; }

// Only unscaled small text has a tall form.
static bool is_tall(float scale, int flags) { return s_tall && !(flags & FONT_BIG) && scale == 1.0f; }

static float cell_w(int flags) { return (flags & FONT_BIG) ? FONT_BIG_W : FONT_SMALL_W; }
static float cell_h(int flags) { return (flags & FONT_BIG) ? FONT_BIG_H : FONT_SMALL_H; }

static int line_len(const char *s)
{
    int n = 0;
    while (s[n] && s[n] != '\n') n++;
    return n;
}

float font_width(const char *str, float scale, int flags)
{
    int best = 0;
    while (str && *str) {
        int n = line_len(str);
        if (n > best) best = n;
        str += n;
        if (*str == '\n') str++;
    }
    return (float)best * cell_w(flags) * scale;
}

float font_height(const char *str, float scale, int flags)
{
    int lines = 1;
    for (const char *p = str; p && *p; p++)
        if (*p == '\n') lines++;
    return (float)lines * (is_tall(scale, flags) ? (float)FONT_TALL_H : cell_h(flags)) * scale;
}

// Draws one pass of the text at an offset in one colour.
static void draw_pass(float x0, float y0, float scale, uint32_t color, int flags,
                      const char *str)
{
    C2D_SpriteSheet sheet = gfx_sheet(SHEET_FONT);
    int have = sheet ? (int)C2D_SpriteSheetCount(sheet) : 0;
    bool tall = is_tall(scale, flags);
    int base = (flags & FONT_BIG) ? GLYPHS : tall ? TALL_BASE : 0;
    float cw = cell_w(flags) * scale, ch = (tall ? (float)FONT_TALL_H : cell_h(flags)) * scale;
    float y = y0;
    const char *p = str;
    while (*p) {
        int n = line_len(p);
        float x = x0;
        if ((flags & 3) == FONT_CENTER) x -= (float)n * cw * 0.5f;
        else if ((flags & 3) == FONT_RIGHT) x -= (float)n * cw;
        // Integer scale: snap to whole pixels so nearest filtering stays crisp.
        if (scale == floorf(scale)) x = floorf(x + 0.5f);
        for (int i = 0; i < n; i++, x += cw) {
            unsigned char c = (unsigned char)p[i];
            if (c == ' ') continue;
            if (c < 32 || c > 126) c = '?';
            int idx = base + (c - 32);
            if (idx < have) {
                draw_sprite(SHEET_FONT, idx, x, y, 0.0f, 0.0f, 0.0f, scale, scale, color, false);
            } else {
                // No font atlas: a block keeps layout visible instead of nothing.
                draw_rect(x + scale, y + scale, cw - 2.0f * scale, ch - 2.0f * scale,
                          (color & 0x00FFFFFFu) | 0x80000000u);
            }
        }
        p += n;
        if (*p == '\n') p++;
        y += ch;
    }
}

void font_draw(float x, float y, float scale, uint32_t color, int flags, const char *str)
{
    if (!str || !*str) return;
    color = uiopt_ink(color);
    if (flags & FONT_VCENTER) y -= font_height(str, scale, flags) * 0.5f;
    else if (is_tall(scale, flags)) y -= 1.0f;   // grows evenly above and below
    if (scale == floorf(scale)) y = floorf(y + 0.5f);
    // Shadow alpha follows the text alpha so faded text fades whole.
    uint32_t sa = ((s_shadow >> 24) * (color >> 24)) / 255u;
    uint32_t sh = (s_shadow & 0x00FFFFFFu) | (sa << 24);
    if (flags & FONT_SHADOW) draw_pass(x + scale, y + scale, scale, sh, flags, str);
    draw_pass(x, y, scale, color, flags, str);
}

void font_drawf(float x, float y, float scale, uint32_t color, int flags, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    font_draw(x, y, scale, color, flags, buf);
}
