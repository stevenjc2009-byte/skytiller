// test_plane.c - reference plane helpers (see test_plane.h).
#include <math.h>
#include "test_plane.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"

void tp_plane(Craft *bp) {
    int pod, tank;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    tank = blueprint_attach(bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_JET_S, tank, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_WING_S, tank, ATT_SIDE_R, 0.1f, 1);
    blueprint_attach(bp, P_ELEVATOR, tank, ATT_SIDE_R, -1.8f, 1);
    blueprint_autostage(bp);
}

int tp_fly(World *w, double alt, double speed, float thr) {
    Craft bp;
    Craft *c;
    double ang;
    int ci, i;
    tp_plane(&bp);
    ci = tf_spawn(w, &bp);
    c = &w->crafts[ci];
    ang = atan2(c->pos.y - body_pos(BODY_EARTH, w->time).y, c->pos.x - body_pos(BODY_EARTH, w->time).x);
    tf_place(w, ci, BODY_EARTH, ang, alt, 1, 0.0, speed);
    c->rot = ang;                     // nose along the CCW tangent (level, "east")
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].jetMach > 0.0f) {
            c->parts[i].state |= PS_ACTIVE;
            c->parts[i].anim = thr;
        }
    c->nextStage = 1;
    c->throttle = thr;
    c->sas = 1;
    return ci;
}

double tp_alt(const World *w, int ci) {
    return v2d_len(tf_rel_pos(w, ci)) - g_bodies[w->crafts[ci].soi].radius;
}

double tp_gamma(const World *w, int ci) {
    Vec2d r = tf_rel_pos(w, ci), v = tf_rel_vel(w, ci);
    double sp = v2d_len(v);
    return sp > 0.0 ? asin(v2d_dot(r, v) / (v2d_len(r) * sp)) : 0.0;
}
