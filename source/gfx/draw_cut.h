// draw_cut.h - a rectangle of a sprite (paint masks: the pattern pieces, craftdraw_paint.c).
#ifndef SKY_DRAW_CUT_H
#define SKY_DRAW_CUT_H

#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"

// Only the part u0..u1 (0 = image left, 1 = right) x v0..v1 (0 = top, 1 = bottom) of sprite `idx`, as
// draw_sprite would draw it: (cx, cy) = pivot inside that piece (0..1), (x, y) = where the pivot lands,
// sx / sy = screen pixels per native pixel, rot clockwise. flipx mirrors the piece about its pivot.
void draw_sprite_cut(SheetId sheet, int idx, float u0, float v0, float u1, float v1, float x, float y, float cx,
                     float cy, float rot, float sx, float sy, uint32_t tint, bool flipx);

#endif
