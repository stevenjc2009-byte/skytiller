// navball_draw.c - see navball_draw.h. A round dial, nose-up:
//   disc      sky colour of the body; the ground half (body surface colour) is the half-turn that
//             lies away from local up, so the white horizon line tilts as the craft pitches
//   gold      the pointer at the top and the little craft at the centre never move: the nose
//   green     PROGRADE (ring and dot): where the craft is going; red ring with a cross: RETROGRADE
//   blue      the planned burn of the first maneuver node, when there is one
//   cyan      the direction SAS holds, small wedge on the rim
//   text      NOSE n: the nose's height above the horizon in degrees (negative = pointing down)
// Roughly 25 draw objects at most (the dial it replaces took about 40).
#include <math.h>
#include <stdio.h>

#include "navball_draw.h"
#include "../core/navball_logic.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define PI_F 3.14159265f
#define GOLD RGB(255, 196, 64)
#define GROUND_FAN 4   // triangles in the ground half

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static uint32_t mix_rgb(Rgb8 a, Rgb8 b, float t, float scale, int lo) {
    int r = (int)(lerpf((float)a.r, (float)b.r, t) * scale), g = (int)(lerpf((float)a.g, (float)b.g, t) * scale),
        bl = (int)(lerpf((float)a.b, (float)b.b, t) * scale);
    r = r < lo ? lo : r > 255 ? 255 : r;
    g = g < lo ? lo : g > 255 ? 255 : g;
    bl = bl < lo ? lo : bl > 255 ? 255 : bl;
    return RGB(r, g, bl);
}

// Sky: the body's low sky climbing to its high sky, then to the dark of space; darkened so that
// the white horizon and the coloured markers stay clear of it. Airless bodies: dark blue.
static uint32_t sky_colour(const Body *b, float altFrac) {
    Rgb8 space = { 12, 16, 36 };
    if (b->atmoHeight <= 0.0) return RGB(20, 30, 62);
    if (altFrac >= 1.0f) return RGB(space.r, space.g, space.b);
    if (altFrac < 0.55f) return mix_rgb(b->skyLow, b->skyHigh, altFrac / 0.55f, 0.62f, 22);
    return mix_rgb(b->skyHigh, space, (altFrac - 0.55f) / 0.45f, 0.62f, 12);
}

static uint32_t ground_colour(const Body *b) {
    return mix_rgb(b->surface, b->rock, 0.4f, 0.5f, 34);
}

// A marker ring: coloured disc with a dark hole, optionally a dot in it.
static void ring(float x, float y, uint32_t col, int dot) {
    draw_circle(x, y, 3.8f, col);
    draw_circle(x, y, 2.2f, RGBA(8, 10, 16, 235));
    if (dot) draw_circle(x, y, 1.0f, col);
}

void navball_draw(const NavballIn *in) {
    const float cx = in->cx, cy = in->cy, R = in->r, rm = R - 5.0f;
    const Body *b = &g_bodies[in->body];
    float upBall = nb_ball_angle(in->upAng, in->noseRot), g0 = nb_ground_start(upBall), x, y, x2, y2;
    char buf[16];
    int i, pitch;

    draw_circle(cx, cy, R + 1.5f, RGBA(255, 255, 255, 150));   // rim
    draw_circle(cx, cy, R, sky_colour(b, in->altFrac));
    for (i = 0; i < GROUND_FAN; i++) {   // the half-turn away from up, as a fan of triangles
        float a0 = g0 + (float)i * PI_F / (float)GROUND_FAN, a1 = a0 + PI_F / (float)GROUND_FAN;
        float px, py, qx, qy;
        nb_point(cx, cy, a0, R, &px, &py);
        nb_point(cx, cy, a1, R, &qx, &qy);
        draw_tri(cx, cy, px, py, qx, qy, ground_colour(b));
    }
    nb_point(cx, cy, g0, R, &x, &y);   // horizon: the two ends of the split
    nb_point(cx, cy, g0 + PI_F, R, &x2, &y2);
    draw_line(x, y, x2, y2, 1.5f, RGBA(255, 255, 255, 235));

    if (in->hasSas) {   // small wedge on the rim, tip inward
        float a = nb_ball_angle(in->sasAng, in->noseRot), lx, ly, rx, ry;
        nb_point(cx, cy, a, R - 6.0f, &x, &y);
        nb_point(cx, cy, a + 0.28f, R - 0.5f, &lx, &ly);
        nb_point(cx, cy, a - 0.28f, R - 0.5f, &rx, &ry);
        draw_tri(x, y, lx, ly, rx, ry, RGB(120, 220, 255));
    }
    if (in->hasNode) {   // blue diamond
        float a = nb_ball_angle(in->nodeAng, in->noseRot);
        nb_point(cx, cy, a, rm, &x, &y);
        draw_tri(x, y - 4.0f, x - 3.5f, y, x + 3.5f, y, RGB(110, 160, 255));
        draw_tri(x, y + 4.0f, x - 3.5f, y, x + 3.5f, y, RGB(110, 160, 255));
    }
    if (in->hasVel) {
        float a = nb_ball_angle(in->velAng, in->noseRot);
        nb_point(cx, cy, a, rm, &x, &y);
        ring(x, y, UI_GOOD, 1);   // prograde: ring and dot
        nb_point(cx, cy, a + PI_F, rm, &x, &y);
        ring(x, y, UI_BAD, 0);    // retrograde: ring with a cross
        draw_line(x - 2.0f, y - 2.0f, x + 2.0f, y + 2.0f, 1.0f, UI_BAD);
        draw_line(x - 2.0f, y + 2.0f, x + 2.0f, y - 2.0f, 1.0f, UI_BAD);
    }
    // the nose: a pointer at the top of the rim and the craft at the centre, fixed on the screen
    draw_tri(cx, cy - R + 5.5f, cx - 3.0f, cy - R - 0.5f, cx + 3.0f, cy - R - 0.5f, GOLD);
    draw_tri(cx, cy - 4.0f, cx - 3.0f, cy + 3.0f, cx + 3.0f, cy + 3.0f, GOLD);

    pitch = (int)lroundf(nb_pitch_deg(in->noseRot, in->upAng));
    snprintf(buf, sizeof buf, "NOSE %d", pitch);
    font_draw(cx, cy + R + 3.0f, 1.0f, UI_TEXT, FONT_CENTER, buf);
}
