// test_eva_util.h - tests that only need an astronaut standing on the ground (a flag, a walk, a board)
// use this after world_eva(): a pod high on a rocket now drops him from the hatch (eva.c, 2026-12-06),
// and a fall of more than ~3 m on Earth kills him. Owner lane-e.
#ifndef SKY_TEST_EVA_UTIL_H
#define SKY_TEST_EVA_UTIL_H

#include <math.h>
#include "sim/world.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

// Put astronaut craft ai on the terrain straight below where he is, at rest, upright.
static inline void te_stand_on_ground(World *w, int ai) {
    Craft *a = &w->crafts[ai];
    Vec2d bp = body_pos(a->soi, w->time), rr = v2d_sub(a->pos, bp);
    double ang = atan2(rr.y, rr.x);
    a->pos = v2d_add(bp, v2d_scale(v2d(cos(ang), sin(ang)), g_bodies[a->soi].radius +
                     terrain_surface(a->soi, ang) + (double)g_parts[P_ASTRONAUT].h * 0.5 + 0.02));
    a->vel = body_vel(a->soi, w->time);
    a->rot = ang - SKY_PI * 0.5;
    a->angv = 0.0;
}

#endif
