// paint.h - rocket paint (NEW-9). One byte per part (Part.paint), host-compilable.
// 0 = as built, 1..7 = a colour; + PAINT_STRIPE = only a stripe of that colour.
#ifndef SKY_PAINT_H
#define SKY_PAINT_H

#include <stdint.h>
#include "craft.h"

#define PAINT_COLORS 7          // colours 1..PAINT_COLORS
#define PAINT_STRIPE 8
#define PAINT_HEAT_FADE0 0.4f   // share of maxTemp where paint starts to burn pale ...
#define PAINT_HEAT_FADE1 0.7f   // ... and where it is gone, so the heat colour reads as on bare parts

static inline int paint_color(uint8_t v) { return v & 7; }
static inline int paint_stripe(uint8_t v) { return (v & PAINT_STRIPE) != 0; }
static inline int paint_ok(unsigned v) { return v < 16u && v != PAINT_STRIPE; }   // a stripe needs a colour

static inline const char *paint_name(int color) {
    static const char *const n[PAINT_COLORS + 1] = { "NONE", "RED", "ORANGE", "YELLOW",
                                                     "GREEN", "BLUE", "PURPLE", "DARK" };
    return n[color >= 0 && color <= PAINT_COLORS ? color : 0];
}

// The colour a painted part is multiplied by. heat = its temperature / the most it can take.
static inline void paint_rgb(uint8_t paint, float heat, int rgb[3]) {
    static const uint8_t c[PAINT_COLORS + 1][3] = {
        { 255, 255, 255 }, { 240, 105, 95 }, { 255, 165, 80 }, { 255, 220, 95 },
        { 125, 205, 125 }, { 115, 165, 245 }, { 185, 135, 230 }, { 115, 120, 132 },
    };
    float k = (heat - PAINT_HEAT_FADE0) / (PAINT_HEAT_FADE1 - PAINT_HEAT_FADE0);
    k = k > 1.0f ? 1.0f : k > 0.0f ? k : 0.0f;
    for (int i = 0; i < 3; i++) {
        int v = c[paint_color(paint)][i];
        rgb[i] = v + (int)((float)(255 - v) * k);
    }
}

static inline int craft_painted(const Craft *c) {
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].paint) return 1;
    return 0;
}

#endif
