// craftdraw_day.c - see craftdraw_day.h.
#include "craftdraw_day.h"
#include "planetdraw_int.h"
#include "../core/mathx.h"
#include "../sim/bodies.h"

// The edge of a body's shadow is soft over this share of its radius each side (Earth about 16 km, Moon 4 km): a
// craft crossing it (or the terminator on the ground) fades between light and dark over a second or so of orbit
// instead of switching in one frame. The sim keeps its hard test (res_sunlight, power); only the look is soft.
#define CD_SHADOW_EDGE 0.0025

static float day_smooth(float v) {   // smoothstep(0, 1, v)
    float t = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    return t * t * (3.0f - 2.0f * t);
}

float cd_sun_soft(int soi, Vec2d pos, double t) {
    Vec2d d = v2d_sub(body_pos(BODY_SUN, t), pos), s;
    double dist = v2d_len(d), f = 1.0;
    int k, b = soi;
    if (dist <= 1.0) return 1.0f;
    s = v2d_scale(d, 1.0 / dist);
    // Same occluders as res_sunlight: the SOI body, then its planet.
    for (k = 0; k < 2 && b > BODY_SUN && b < BODY_COUNT; k++, b = g_bodies[b].parent) {
        Vec2d bc = v2d_sub(body_pos(b, t), pos);   // occluder centre relative to the craft
        double R = g_bodies[b].radius, w = R * CD_SHADOW_EDGE, along = v2d_dot(bc, s), perp, dark;
        if (along <= 0.0) continue;                // the body is behind the craft: no shadow
        perp = v2d_len(v2d_sub(bc, v2d_scale(s, along)));
        // inside the shadow cylinder (perp < R) and past the terminator plane (along > 0): both edges soft
        dark = (1.0 - smoothstepd(R - w, R + w, perp)) * smoothstepd(0.0, w, along);
        if (1.0 - dark < f) f = 1.0 - dark;
    }
    return (float)f;
}

float cd_day_calc(int soi, Vec2d pos, double t) {
    Vec2d up, sun, bp;
    double r;
    float soft, surf;
    if (soi <= BODY_SUN || soi >= BODY_COUNT) return 1.0f;
    soft = cd_sun_soft(soi, pos, t);
    bp = body_pos(soi, t);
    up = v2d_sub(pos, bp);
    r = v2d_len(up);
    if (r < 1.0) return soft;
    up = v2d_scale(up, 1.0 / r);
    sun = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), pos));
    // Near the ground the smooth terminator decides (the same curve as the ground: pd_day_factor); high up,
    // only the shadow does.
    surf = pd_day_factor(v2d_dot(up, sun));
    return surf + (1.0f - surf) * day_smooth((float)((r - g_bodies[soi].radius) / (g_bodies[soi].radius * 0.3))) * soft;
}
