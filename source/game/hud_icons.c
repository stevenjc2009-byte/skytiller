// hud_icons.c - small line-art pictures for the bottom-screen flight HUD (SAS hold modes,
// RCS), drawn from primitives so they stay crisp at any size. See hud_bottom.c.
#include <math.h>
#include "hud_bottom_int.h"
#include "../sim/resources.h"
#include "../ui/ui.h"

#define PI_F 3.14159265f

static void ring(float cx, float cy, float r, float th, uint32_t col) {
    int i;
    for (i = 0; i < 12; i++) {
        float a0 = (float)i * PI_F / 6.0f, a1 = (float)(i + 1) * PI_F / 6.0f;
        draw_line(cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, th, col);
    }
}

// Planet surface arc under a radial icon (centre below the icon, top at cy + 7).
static void planet_arc(float cx, float cy, uint32_t col) {
    int i;
    const float R = 11.0f, oy = cy + 18.0f;
    for (i = 0; i < 6; i++) {
        float a0 = -PI_F * (0.80f - 0.10f * (float)i), a1 = -PI_F * (0.70f - 0.10f * (float)i);
        draw_line(cx + cosf(a0) * R, oy + sinf(a0) * R, cx + cosf(a1) * R, oy + sinf(a1) * R, 2.0f, col);
    }
}

// The SAS mode pictures (about 18 x 18 around cx, cy). dim = no craft to steer.
void hud_mode_icon(int mode, float cx, float cy, int dim) {
    uint32_t green = dim ? UI_DIM : UI_GOOD, red = dim ? UI_DIM : UI_BAD;
    uint32_t blue = dim ? UI_DIM : RGB(110, 190, 255), white = dim ? UI_DIM : UI_TEXT;
    uint32_t ground = dim ? UI_DIM : RGB(170, 130, 90);
    switch (mode) {
    case SAS_HOLD:   // padlock: hold this heading
        draw_line(cx - 4.0f, cy, cx - 4.0f, cy - 4.0f, 2.0f, white);
        draw_line(cx - 4.0f, cy - 4.0f, cx - 2.0f, cy - 6.5f, 2.0f, white);
        draw_line(cx - 2.0f, cy - 6.5f, cx + 2.0f, cy - 6.5f, 2.0f, white);
        draw_line(cx + 2.0f, cy - 6.5f, cx + 4.0f, cy - 4.0f, 2.0f, white);
        draw_line(cx + 4.0f, cy - 4.0f, cx + 4.0f, cy, 2.0f, white);
        draw_rect(cx - 6.0f, cy - 1.0f, 12.0f, 9.0f, white);
        draw_rect(cx - 1.0f, cy + 1.5f, 2.0f, 4.0f, RGB(28, 32, 38));
        break;
    case SAS_PROGRADE:   // ring + dot, spikes up / left / right (like a marker ahead of you)
        ring(cx, cy, 5.0f, 1.5f, green);
        draw_rect(cx - 1.0f, cy - 1.0f, 2.0f, 2.0f, green);
        draw_line(cx, cy - 5.0f, cx, cy - 9.0f, 1.5f, green);
        draw_line(cx - 5.0f, cy, cx - 9.0f, cy, 1.5f, green);
        draw_line(cx + 5.0f, cy, cx + 9.0f, cy, 1.5f, green);
        break;
    case SAS_RETROGRADE:   // ring + X, spikes down / left / right
        ring(cx, cy, 5.0f, 1.5f, red);
        draw_line(cx - 3.0f, cy - 3.0f, cx + 3.0f, cy + 3.0f, 1.5f, red);
        draw_line(cx - 3.0f, cy + 3.0f, cx + 3.0f, cy - 3.0f, 1.5f, red);
        draw_line(cx, cy + 5.0f, cx, cy + 9.0f, 1.5f, red);
        draw_line(cx - 5.0f, cy, cx - 9.0f, cy, 1.5f, red);
        draw_line(cx + 5.0f, cy, cx + 9.0f, cy, 1.5f, red);
        break;
    case SAS_RADIAL_IN:   // arrow down into the planet
        planet_arc(cx, cy, blue);
        draw_line(cx, cy - 9.0f, cx, cy + 0.0f, 2.0f, blue);
        draw_tri(cx, cy + 5.0f, cx - 4.5f, cy - 1.0f, cx + 4.5f, cy - 1.0f, blue);
        break;
    case SAS_RADIAL_OUT:   // arrow up away from the planet
        planet_arc(cx, cy, blue);
        draw_line(cx, cy + 5.0f, cx, cy - 4.0f, 2.0f, blue);
        draw_tri(cx, cy - 9.5f, cx - 4.5f, cy - 3.5f, cx + 4.5f, cy - 3.5f, blue);
        break;
    case SAS_SURFACE_UP:   // a rocket standing upright on flat ground
        draw_line(cx - 9.0f, cy + 7.0f, cx + 9.0f, cy + 7.0f, 2.0f, ground);
        draw_rect(cx - 2.0f, cy - 3.0f, 4.0f, 9.0f, white);
        draw_tri(cx, cy - 9.0f, cx - 2.0f, cy - 3.0f, cx + 2.0f, cy - 3.0f, white);
        draw_tri(cx - 2.0f, cy + 1.0f, cx - 5.0f, cy + 6.0f, cx - 2.0f, cy + 6.0f, white);
        draw_tri(cx + 2.0f, cy + 1.0f, cx + 5.0f, cy + 6.0f, cx + 2.0f, cy + 6.0f, white);
        break;
    default: break;
    }
}

// Four-way puffer: a block with a puff of gas out of each side.
void hud_rcs_icon(float cx, float cy, uint32_t col) {
    draw_rect_outline(cx - 3.5f, cy - 3.5f, 7.0f, 7.0f, 1.5f, col);
    draw_tri(cx, cy - 5.0f, cx - 3.0f, cy - 10.0f, cx + 3.0f, cy - 10.0f, col);
    draw_tri(cx, cy + 5.0f, cx - 3.0f, cy + 10.0f, cx + 3.0f, cy + 10.0f, col);
    draw_tri(cx - 5.0f, cy, cx - 10.0f, cy - 3.0f, cx - 10.0f, cy + 3.0f, col);
    draw_tri(cx + 5.0f, cy, cx + 10.0f, cy - 3.0f, cx + 10.0f, cy + 3.0f, col);
}
