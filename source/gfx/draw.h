// draw.h - 2D drawing primitives on top of citro2d, with a per-frame object
// budget: citro2d holds at most C2D_DEFAULT_MAX_OBJECTS (4096) objects per
// frame (both screens together). Every primitive here counts as one or more
// objects; once DRAW_BUDGET is reached further draws are dropped (counted in
// draw_dropped()) instead of overflowing the citro2d buffer.
//
// Colours are citro2d u32 (C2D_Color32 layout); use RGBA()/RGB() below.
// Screen coordinates: pixels, (0,0) top-left, y down.
#ifndef SKY_DRAW_H
#define SKY_DRAW_H

#include <stdbool.h>
#include <stdint.h>

#include "gfx.h"

#define RGBA(r, g, b, a) ((uint32_t)(((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | \
                                     ((uint32_t)(g) << 8) | (uint32_t)(r)))
#define RGB(r, g, b) RGBA(r, g, b, 255)
#define COL_WHITE RGB(255, 255, 255)
#define COL_BLACK RGB(0, 0, 0)

#define DRAW_MAX_OBJECTS 4096
#define DRAW_BUDGET (DRAW_MAX_OBJECTS - 96)   // safety margin
#define DRAW_KEEP 1500      // what flames leave for parts, smoke and the panels
#define DRAW_UI_KEEP 700    // what the 3D view leaves for the panels of both screens

void draw_reset_count(void);  // called by gfx_frame_begin()
int draw_count(void);         // objects submitted this frame
int draw_dropped(void);       // draws refused this frame (budget hit)
void draw_keep_ui(bool on);   // on: drawing stops DRAW_UI_KEEP short of the budget
// A depth below everything drawn so far this frame (everything else sits at 0.5 and covers it):
// for the planet disc mask and the ground texture.
float draw_under_depth(void);
// Reserve n objects; false = over budget (draw must be skipped).
bool draw_reserve(int n);

// Sprite `idx` from atlas `sheet`. (cx, cy) = pivot inside the sprite, 0..1
// (0.5, 0.5 = centre); (x, y) is where the pivot lands. rot in radians,
// positive = clockwise on screen (citro2d, y-down). Scale 1 = native pixels;
// flipx mirrors the image left-right about its own pivot.
// tint is multiplied with the texture (COL_WHITE = unchanged, alpha fades).
void draw_sprite(SheetId sheet, int idx, float x, float y, float cx, float cy,
                 float rot, float sx, float sy, uint32_t tint, bool flipx);
// Only the rows v0..v1 (0 = image top, 1 = bottom) of a sprite; the pivot and the scale count
// inside that slice. Used for things that slide into something else (drill in the ground).
void draw_sprite_rows(SheetId sheet, int idx, float v0, float v1, float x, float y, float cx,
                      float cy, float rot, float sx, float sy, uint32_t tint, bool flipx);
// Native pixel size of a sprite (0,0 if missing).
void draw_sprite_size(SheetId sheet, int idx, float *w, float *h);

void draw_rect(float x, float y, float w, float h, uint32_t c);
void draw_rect_outline(float x, float y, float w, float h, float thick, uint32_t c);
void draw_line(float x1, float y1, float x2, float y2, float thick, uint32_t c);
void draw_circle(float x, float y, float r, uint32_t c);            // filled
void draw_gradient_v(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void draw_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c);
// Everything drawn between draw_clip() and draw_clip_end() is cut at the rectangle (screen pixels, y down;
// screenW = 400 for the top screen, 320 for the bottom): a scrolling list slides out under its edge.
void draw_clip(float x, float y, float w, float h, int screenW);
void draw_clip_end(void);

// Panel: a flat rounded rectangle in `fill` with a 1px `edge` border.
void draw_panel(float x, float y, float w, float h, uint32_t fill, uint32_t edge);
// The same panel, but the fill is a colour sample: dim panels never changes it.
void draw_swatch(float x, float y, float w, float h, uint32_t fill, uint32_t edge);

#endif
