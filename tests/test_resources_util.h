// test_resources_util.h - building blocks for the resource tests
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include "sim/physics.h"
#include "sim/bodies.h"

static inline void mk(Craft *c, int root) {
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->kind = CRAFT_ROCKET;
    c->soi = BODY_EARTH;
    c->nparts = 1;
    c->parts[0].def = (uint8_t)root;
    c->parts[0].parent = -1;
    c->parts[0].stage = -1;
    c->parts[0].temp = 290.0f;
    c->parts[0].fuel = part_start_fill(root);
    if (root == P_POD1) c->crew = 1;
}

// Part def at (x, y) hanging off the root; flip 1 = on the left side (faces -x).
static inline int add(Craft *c, int def, float x, float y, int flip) {
    Part *p = &c->parts[c->nparts];
    memset(p, 0, sizeof *p);
    p->def = (uint8_t)def;
    p->parent = 0;
    p->attach = (uint8_t)(x > 0.01f ? ATT_SIDE_R : x < -0.01f ? ATT_SIDE_L : ATT_BOTTOM);
    p->flip = (uint8_t)flip;
    p->x = x;
    p->y = y;
    p->stage = -1;
    p->temp = 290.0f;
    p->fuel = part_start_fill(def);
    return c->nparts++;
}

// 0 EC, 1 fuel, 2 mono, 3 ore (in doubles, carry included)
static inline double pool(const Craft *c, int which) {
    static const PartContent pc[4] = { PC_EC, PC_FUEL, PC_MONO, PC_ORE };
    double a, m;
    res_pool_get(c, pc[which], &a, &m);
    return a;
}

// World with craft c as the only, active craft at rest in space (time 0).
static inline int put(World *w, const Craft *c) {
    int ci;
    world_init(w);
    ci = world_add_craft(w, c);
    w->active = ci;
    craft_recompute(&w->crafts[ci]);
    return ci;
}

// Unit vector from Earth towards the Sun at t.
static inline Vec2d sun_dir(double t) {
    return v2d_norm(v2d_sub(body_pos(BODY_SUN, t), body_pos(BODY_EARTH, t)));
}

// Craft c at 400 km above Earth on the side `side` (+1 towards the Sun, -1 away).
static inline void at_earth(Craft *c, double side, double t) {
    c->soi = BODY_EARTH;
    c->pos = v2d_add(body_pos(BODY_EARTH, t),
                     v2d_scale(sun_dir(t), side * (g_bodies[BODY_EARTH].radius + 4e5)));
    c->vel = body_vel(BODY_EARTH, t);
}

// Rotation that points the craft's local +x at world direction d.
static inline double face_x(Vec2d d) { return atan2(d.y, d.x); }
