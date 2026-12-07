// paint.h - rocket paint (NEW-9). One byte per part (Part.paint), host-compilable.
// 0 = as built. Bits 0..2 = the colour 1..7. Bits 3..5 = the pattern (PAT_*): 0 solid, 1 stripe (the old
// PAINT_STRIPE bit: every byte written before patterns reads the same), 2.. the tank / shell patterns.
// Bits 6..7 stay 0. The QR code carries the pattern: format 4 holds 4 bits (colour + stripe), and a design
// with a pattern past the stripe is written as format 5 with the whole 6-bit paint byte (blueprint_qr.c).
// Colours are pure since 2026-12-07 (steve: not faint tints); only the hull of a part takes them
// (pmask sheets, tools/art/pmask.py): windows, bells, lights and dark details keep their own colour.
#ifndef SKY_PAINT_H
#define SKY_PAINT_H

#include <stdint.h>
#include "craft.h"

#define PAINT_COLORS 7          // colours 1..PAINT_COLORS
#define PAINT_STRIPE 8          // the pattern-1 bit: PAT_STRIPE << PAINT_PATTERN_SHIFT
#define PAINT_PATTERN_SHIFT 3
#define PAINT_HEAT_FADE0 0.4f   // share of maxTemp where paint starts to burn pale ...
#define PAINT_HEAT_FADE1 0.7f   // ... and where it is gone, so the heat colour reads as on bare parts

typedef enum {
    PAT_SOLID,     // the whole hull in the colour
    PAT_STRIPE,    // a band across the middle, the rest as built (any part)
    PAT_SPLIT,     // upper half the colour, lower half dark (tanks / shells)
    PAT_CHECKER,   // the colour with a chequered dark / bare band across the middle
    PAT_SIDES,     // the colour with a dark stripe down each side
    PAT_PATCHES,   // the colour with three dark blocks
    PAINT_PATTERNS
} PaintPattern;

static inline int paint_color(uint8_t v) { return v & 7; }
static inline int paint_pattern(uint8_t v) { return (v >> PAINT_PATTERN_SHIFT) & 7; }
static inline int paint_stripe(uint8_t v) { return paint_pattern(v) == PAT_STRIPE; }
static inline uint8_t paint_make(int color, int pattern) {
    return color < 1 || color > 7 || pattern < 0 || pattern >= PAINT_PATTERNS
               ? 0 : (uint8_t)(color | (pattern << PAINT_PATTERN_SHIFT));
}
// The 4 bits the QR code holds: colour + stripe; patterns past the stripe go as a solid of the colour.
static inline unsigned paint_qr_bits(uint8_t v) { return paint_pattern(v) <= PAT_STRIPE ? (unsigned)v : (unsigned)paint_color(v); }
// A pattern needs a colour; bits 6..7 and patterns past the last are no value.
static inline int paint_ok(unsigned v) {
    return v == 0u || (v < ((unsigned)PAINT_PATTERNS << PAINT_PATTERN_SHIFT) && (v & 7u) != 0u);
}
// Which parts can wear which pattern: solid and stripe anywhere, the rest on tanks and fairing shells.
static inline int paint_pattern_for_kind(int kind, int pattern) {
    return pattern >= 0 && pattern < PAINT_PATTERNS && (pattern <= PAT_STRIPE || kind == PK_TANK || kind == PK_SHELL);
}
static inline const char *paint_pattern_name(int pattern) {
    static const char *const n[PAINT_PATTERNS] = { "SOLID", "STRIPE", "SPLIT", "CHECKER", "SIDES", "PATCHES" };
    return n[pattern >= 0 && pattern < PAINT_PATTERNS ? pattern : 0];
}

static inline const char *paint_name(int color) {
    static const char *const n[PAINT_COLORS + 1] = { "NONE", "RED", "ORANGE", "YELLOW",
                                                     "GREEN", "BLUE", "PURPLE", "DARK" };
    return n[color >= 0 && color <= PAINT_COLORS ? color : 0];
}

// The colour a painted part is multiplied by. heat = its temperature / the most it can take.
static inline void paint_rgb(uint8_t paint, float heat, int rgb[3]) {
    static const uint8_t c[PAINT_COLORS + 1][3] = {
        { 255, 255, 255 }, { 255, 0, 0 }, { 255, 128, 0 }, { 255, 255, 0 },
        { 0, 255, 0 }, { 0, 70, 255 }, { 140, 0, 255 }, { 24, 24, 28 },   // red .. purple, then DARK = black
    };
    float k = (heat - PAINT_HEAT_FADE0) / (PAINT_HEAT_FADE1 - PAINT_HEAT_FADE0);
    k = k > 1.0f ? 1.0f : k > 0.0f ? k : 0.0f;
    for (int i = 0; i < 3; i++) {
        int v = c[paint_color(paint)][i];
        rgb[i] = v + (int)((float)(255 - v) * k);
    }
}

// The dark of the patterns (PAINT_SLOT_DARK): the same black as colour 7.
static inline void paint_dark_rgb(int rgb[3]) { paint_rgb((uint8_t)PAINT_COLORS, 0.0f, rgb); }

// A pattern is drawn on the part's mask in texture coordinates u (0 left .. 1 right) and v (0 top .. 1
// bottom), as rectangles painted in order, a later one over an earlier one. What a rectangle shows:
// BARE = the hull as built (the mask drawn white), COLOR = the part's colour, DARK = the pattern's black.
// Outside every rectangle nothing is drawn. The renderer draws these rectangles; paint_pattern_at is the
// same picture for one point.
enum { PAINT_SLOT_BARE, PAINT_SLOT_COLOR, PAINT_SLOT_DARK };
#define PAINT_RECTS_MAX 12
typedef struct { float u0, v0, u1, v1; uint8_t slot; } PaintRect;

static inline int paint_pattern_rects(int pattern, PaintRect out[PAINT_RECTS_MAX]) {
    int n = 0;
#define PR_(a, b, c, d, s) out[n++] = (PaintRect){ a, b, c, d, (uint8_t)(s) }
    switch (pattern) {
    case PAT_SOLID:
        PR_(0.0f, 0.0f, 1.0f, 1.0f, PAINT_SLOT_COLOR);
        break;
    case PAT_STRIPE:
        PR_(0.0f, 0.39f, 1.0f, 0.61f, PAINT_SLOT_COLOR);
        break;
    case PAT_SPLIT:
        PR_(0.0f, 0.0f, 1.0f, 1.0f, PAINT_SLOT_COLOR);
        PR_(0.0f, 0.5f, 1.0f, 1.0f, PAINT_SLOT_DARK);
        break;
    case PAT_CHECKER:
        PR_(0.0f, 0.0f, 1.0f, 1.0f, PAINT_SLOT_COLOR);
        for (int row = 0; row < 2; row++)
            for (int col = 0; col < 4; col++)
                PR_(0.25f * (float)col, 0.40f + 0.10f * (float)row, 0.25f * (float)(col + 1), 0.50f + 0.10f * (float)row,
                    (col + row) % 2 == 0 ? PAINT_SLOT_DARK : PAINT_SLOT_BARE);
        break;
    case PAT_SIDES:
        PR_(0.0f, 0.0f, 1.0f, 1.0f, PAINT_SLOT_COLOR);
        PR_(0.10f, 0.0f, 0.22f, 1.0f, PAINT_SLOT_DARK);
        PR_(0.78f, 0.0f, 0.90f, 1.0f, PAINT_SLOT_DARK);
        break;
    case PAT_PATCHES:
        PR_(0.0f, 0.0f, 1.0f, 1.0f, PAINT_SLOT_COLOR);
        PR_(0.12f, 0.10f, 0.48f, 0.30f, PAINT_SLOT_DARK);
        PR_(0.52f, 0.40f, 0.88f, 0.60f, PAINT_SLOT_DARK);
        PR_(0.12f, 0.70f, 0.48f, 0.90f, PAINT_SLOT_DARK);
        break;
    default:
        break;
    }
#undef PR_
    return n;
}

static inline int paint_pattern_at(int pattern, float u, float v) {
    PaintRect r[PAINT_RECTS_MAX];
    int n = paint_pattern_rects(pattern, r), slot = PAINT_SLOT_BARE;
    for (int i = 0; i < n; i++)
        if (u >= r[i].u0 && u < r[i].u1 && v >= r[i].v0 && v < r[i].v1) slot = r[i].slot;
    return slot;
}

static inline int craft_painted(const Craft *c) {
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].paint) return 1;
    return 0;
}

#endif
