// test_collide_util.h - building blocks for the craft against craft tests
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/collide_craft.h"
#include "sim/debris.h"
#include "sim/dock.h"
#include "sim/eva.h"
#include "sim/staging.h"
#include "sim/simint.h"

#define DT (1.0 / 60.0)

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
}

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

static inline void open_part(Craft *c, int i) {
    c->parts[i].state |= PS_DEPLOYED;
    c->parts[i].anim = 1.0f;
}

// Free craft in orbit 400 km up at (x, y) metres from the reference point, relative velocity (vx, vy).
static inline int place(World *w, const Craft *src, double x, double y, double vx, double vy) {
    static const double ANG = 0.3;
    Craft c = *src;
    const Body *e = &g_bodies[BODY_EARTH];
    double R = e->radius + 4e5, vc = sqrt(e->gm / R);
    Vec2d er = v2d(cos(ANG), sin(ANG)), et = v2d(-sin(ANG), cos(ANG)), base;
    int ci;
    craft_recompute(&c);
    ci = world_add_craft(w, &c);
    c = w->crafts[ci];
    base = v2d_add(body_pos(BODY_EARTH, w->time), v2d_scale(er, R));
    w->crafts[ci].pos = v2d_add(base, v2d(x, y));
    w->crafts[ci].vel = v2d_add(body_vel(BODY_EARTH, w->time), v2d_add(v2d_scale(et, vc), v2d(vx, vy)));
    w->crafts[ci].rot = 0.0;
    w->crafts[ci].angv = 0.0;
    w->crafts[ci].soi = BODY_EARTH;
    if (w->active < 0 || w->active == ci) w->active = ci;
    return ci;
}

static inline int alive_parts(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += part_alive(&c->parts[i]);
    return n;
}

static inline double lin_mom(const World *w, const int *ix, int n, double *py) {
    double px = 0.0;
    int i;
    *py = 0.0;
    for (i = 0; i < n; i++) {
        const Craft *c = &w->crafts[ix[i]];
        px += (double)c->mass * c->vel.x;
        *py += (double)c->mass * c->vel.y;
    }
    return px;
}

// L about `o`, positions given (so only the velocities change between two calls).
static inline double ang_mom(const World *w, const int *ix, int n, const Vec2d *at, Vec2d o) {
    double L = 0.0;
    int i;
    for (i = 0; i < n; i++) {
        const Craft *c = &w->crafts[ix[i]];
        Vec2d r = v2d_sub(at[i], o);
        L += (double)c->inertia * c->angv + (double)c->mass * v2d_cross(r, c->vel);
    }
    return L;
}

// A: 1x2 tank at the origin. B: 1x1 tank to its right, overlapping by `ov` at the end of the step,
// `dy` higher, closing at `closing` m/s (relative velocity -closing in x).
static inline void ram(World *w, double ov, double dy, double closing, int *ia, int *ib) {
    Craft a, b;
    double wa = (double)g_parts[P_TANK_1x2].w, wb = (double)g_parts[P_TANK_1x1].w;
    world_init(w);
    mk(&a, P_TANK_1x2);
    mk(&b, P_TANK_1x1);
    *ia = place(w, &a, 0.0, 0.0, 0.0, 0.0);
    *ib = place(w, &b, wa * 0.5 + wb * 0.5 - ov, dy, -closing, 0.0);
}
