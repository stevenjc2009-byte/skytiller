// test_flight_util.c - helpers shared by the sim flight tests (no TESTs here).
#include <math.h>
#include <string.h>
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include <stdio.h>

int tf_find(const Craft *c, int def) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].def == def) return i;
    return -1;
}

void tf_ref2(Craft *bp) {
    int pod, sh, d1, t1, e1, d2, t2;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    sh = blueprint_attach(bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_DECOUPLER_2, sh, ATT_BOTTOM, 0.0f, 0);
    t1 = blueprint_attach(bp, P_TANK_2x4, d1, ATT_BOTTOM, 0.0f, 0);
    e1 = blueprint_attach(bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    d2 = blueprint_attach(bp, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(bp, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    blueprint_autostage(bp);
}

int tf_spawn(World *w, const Craft *bp) {
    Craft c;
    int i;
    world_init(w);
    blueprint_spawn(bp, &c, 0.0, 0, 0);
    i = world_add_craft(w, &c);
    w->active = i;
    return i;
}

void tf_place(World *w, int ci, int body, double ang, double alt, int aboveTerrain, double vr,
              double vt) {
    Craft *c = &w->crafts[ci];
    Vec2d e = v2d(cos(ang), sin(ang)), t = v2d(-sin(ang), cos(ang));
    double R = g_bodies[body].radius + alt;
    if (aboveTerrain) R += terrain_height(body, ang);
    c->soi = body;
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_add(v2d_scale(e, vr), v2d_scale(t, vt)));
    c->rot = ang - SKY_PI * 0.5;
    c->angv = 0.0;
    c->grounded = 0;
    c->parked = 0;
    c->onRails = 0;
    c->restFrames = 0;
}

void tf_run(World *w, double sec) {
    int n = (int)(sec / TF_DT + 0.5), i;
    for (i = 0; i < n; i++) {
        world_step(w, TF_DT);
        w->nevents = 0;
    }
}

Vec2d tf_rel_pos(const World *w, int ci) {
    const Craft *c = &w->crafts[ci];
    return v2d_sub(c->pos, body_pos(c->soi, w->time));
}

Vec2d tf_rel_vel(const World *w, int ci) {
    const Craft *c = &w->crafts[ci];
    return v2d_sub(c->vel, body_vel(c->soi, w->time));
}

int tf_count(const World *w, int kind) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && (kind < 0 || (int)w->crafts[i].kind == kind)) n++;
    return n;
}

int tf_events(World *w, int type, int clear) {
    int i, n = 0;
    for (i = 0; i < w->nevents; i++)
        if ((int)w->events[i].type == type) n++;
    if (clear) w->nevents = 0;
    return n;
}

// Steer the active craft toward world-frame rotation `target` with a PD controller.
void tf_steer(Craft *c, double target) {
    double err = wrap_angle(target - c->rot);
    double u = 4.0 * err - 2.5 * c->angv;
    c->rotInput = (float)(u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u));
}

static int craft_flamed_out(const Craft *c) {
    int i, lit = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (k == PK_ENGINE && (p->state & PS_ACTIVE)) {
            lit = 1;
            if (!(p->state & PS_FLAMEOUT)) return 0;
        }
    }
    return lit;
}

double tf_ascend(World *w, double targetPe, double maxTime) {
    const Body *b = &g_bodies[BODY_EARTH];
    double t0 = w->time, apTarget = targetPe + 8000.0;
    int phase = 0; // 0 climb, 1 coast, 2 circularise, 3 done
    Craft *c = &w->crafts[w->active];
    c->throttle = 1.0f;
    world_stage(w);
    while (w->time - t0 < maxTime) {
        Vec2d r, v;
        double alt, ang, up, pitch, vr, ap, pe;
        c = &w->crafts[w->active];
        if (!c->alive || c->destroyedFlag) return -1e9;
        r = tf_rel_pos(w, w->active);
        v = tf_rel_vel(w, w->active);
        alt = v2d_len(r) - b->radius;
        ang = atan2(r.y, r.x);
        up = ang - SKY_PI * 0.5;
        vr = v2d_dot(v, v2d_norm(r));
        ap = c->orbit.ra - b->radius;
        pe = c->orbit.rp - b->radius;
        if (craft_flamed_out(c) && c->throttle > 0.0f) {
            world_stage(w);
            c = &w->crafts[w->active];
        }
        if (phase == 0) {
            double f = (alt - 500.0) / 36000.0;
            f = f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
            pitch = 1.50 * pow(f, 0.55); // angle from vertical, tilting toward +x at launch
            tf_steer(c, up - pitch);
            c->throttle = 1.0f;
            if (ap > apTarget) { phase = 1; c->throttle = 0.0f; }
        } else if (phase == 1) {
            Vec2d pg = v2d_norm(v);
            tf_steer(c, atan2(-pg.x, pg.y));
            c->throttle = 0.0f;
            if (alt > b->atmoHeight && ap < apTarget - 1500.0) c->throttle = 1.0f; // drag sag
            if (vr < 80.0 && alt > b->atmoHeight) phase = 2;
        } else if (phase == 2) { // burn horizontally, pitching to hold the climb rate near 0
            Vec2d e = v2d_norm(r), tg = v2d(-e.y, e.x), dir;
            double pu = -vr / 120.0;
            if (v2d_dot(v, tg) < 0.0) tg = v2d_scale(tg, -1.0);
            pu = pu < -0.3 ? -0.3 : (pu > 0.7 ? 0.7 : pu);
            dir = v2d_add(v2d_scale(tg, cos(pu)), v2d_scale(e, sin(pu)));
            tf_steer(c, atan2(-dir.x, dir.y));
            c->throttle = 1.0f;
            if (pe > targetPe + 1500.0) { c->throttle = 0.0f; phase = 3; }
        } else {
            c->rotInput = 0.0f;
            return pe;
        }
        world_step(w, TF_DT);
        w->nevents = 0;
    }
    c = &w->crafts[w->active];
    return c->alive ? c->orbit.rp - b->radius : -1e9;
}
