// font.h - Skytiller's own pixel font (atlas romfs:/gfx/font.t3x, made by
// tools/gen_font.py). Monospaced: small cell 6x8, large bold cell 12x16, both
// multiplied by `scale`. Supports '\n'. Missing atlas => grey blocks.
#ifndef SKY_FONT_H
#define SKY_FONT_H

#include <stdint.h>

// `flags` = one alignment + any options, OR-ed together.
enum {
    FONT_LEFT = 0,
    FONT_CENTER = 1,   // x is the centre of each line
    FONT_RIGHT = 2,    // x is the right edge of each line
    FONT_BIG = 4,      // 12x16 bold glyphs instead of 6x8
    FONT_SHADOW = 8,   // 1px (x scale) dark drop shadow
    FONT_VCENTER = 32, // y is the vertical centre of the text block
};

#define FONT_SMALL_W 6
#define FONT_SMALL_H 8
#define FONT_BIG_W 12
#define FONT_BIG_H 16

void font_draw(float x, float y, float scale, uint32_t color, int flags, const char *str);
void font_drawf(float x, float y, float scale, uint32_t color, int flags, const char *fmt, ...)
    __attribute__((format(printf, 6, 7)));
// Width in pixels of the widest line / total height of all lines.
float font_width(const char *str, float scale, int flags);
float font_height(const char *str, float scale, int flags);

#endif
