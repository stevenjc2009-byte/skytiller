// camera.h - world <-> screen mapping with a floating origin (header-only).
// World space: metres, Sun-centred doubles, +y up, angles CCW.
// Screen space: pixels, y down. The world point `pos` lands on pixel (cx, cy).
// `rot` turns the view: the world direction (-sin rot, cos rot) points straight
// up on screen. For a craft near a body use camera_up_rot() so "away from the
// ground" is screen-up (the horizon stays level, like Spaceflight Simulator).
#ifndef SKY_CAMERA_H
#define SKY_CAMERA_H

#include "../core/vec.h"

typedef struct {
    Vec2d pos;      // world point at the screen centre
    float scale;    // pixels per metre (16 = parts at native sprite size)
    float rot;      // view rotation (rad), see above
    float cx, cy;   // screen pixel of `pos` (200,120 top screen; 160,120 bottom)
} Camera;

static inline void camera_init(Camera *c, float cx, float cy) {
    c->pos = v2d(0.0, 0.0); c->scale = 16.0f; c->rot = 0.0f; c->cx = cx; c->cy = cy;
}

// View rotation that makes the radial direction from `centre` through `p` screen-up.
static inline float camera_up_rot(Vec2d centre, Vec2d p) {
    Vec2d d = v2d_sub(p, centre);
    return (float)atan2(-d.x, d.y);
}

// World -> screen pixel. Subtraction in double first (floating origin).
static inline Vec2f camera_to_screen(const Camera *c, Vec2d w) {
    Vec2d d = v2d_rot(v2d_sub(w, c->pos), -(double)c->rot);
    return v2f(c->cx + (float)d.x * c->scale, c->cy - (float)d.y * c->scale);
}

// Screen pixel -> world.
static inline Vec2d camera_to_world(const Camera *c, float sx, float sy) {
    Vec2d d = v2d((double)((sx - c->cx) / c->scale), (double)((c->cy - sy) / c->scale));
    return v2d_add(c->pos, v2d_rot(d, (double)c->rot));
}

// Rotation to pass to draw_sprite() (clockwise-positive) for something whose
// world rotation is `worldRot` (CCW, 0 = local +y up).
static inline float camera_sprite_rot(const Camera *c, double worldRot) {
    return -(float)(worldRot - (double)c->rot);
}

// Is a world circle (centre, radius m) possibly visible on a w x h screen?
static inline int camera_visible(const Camera *c, Vec2d w, double radius, float sw, float sh) {
    Vec2d d = v2d_sub(w, c->pos);
    double r = radius * (double)c->scale;
    double half = 0.5 * sqrt((double)(sw * sw + sh * sh));
    double dist = v2d_len(d) * (double)c->scale;
    return dist - r < half + 4.0;
}

#endif
