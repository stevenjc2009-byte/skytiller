// remote.c - moving the copies of other players' crafts, see remote.h.
#include <math.h>
#include <string.h>
#include "remote.h"
#include "world_int.h"
#include "collide.h"
#include "collide_craft.h"
#include "simint.h"

#define GUESS_H (1.0 / 60.0)      // the owner's physics step: the guess ahead uses the same one
#define STALE_S 3.0               // s without a pose: engines are taken as off
#define HOLD_MORE 1.5             // s: how much longer poses from before a crash are ignored
#define HOLD_DV 3.0               // m/s: a smaller knock is not worth it
#define POSE_MAX_R 1e15           // m: the guess of a pose (the wire allows 1e14) may not put a copy further from its body than this ...
#define POSE_MAX_V 1e8            // ... or give it more speed (the wire allows 1e7); the world's own check is 1e16

static Vec2d gravity(int soi, Vec2d r) {
    double R = v2d_len(r);
    if (R < 1.0) return v2d(0.0, 0.0);
    return v2d_scale(r, -g_bodies[soi].gm / (R * R * R));
}

// Keep a copy from sinking into the hills between two messages.
static void clamp_ground(const Craft *c, Vec2d *r, Vec2d *v) {
    double alt, vr, R = v2d_len(*r), lift = c->halfExtent < 0.6f ? (double)c->halfExtent : 0.6;
    Vec2d e;
    if (!g_bodies[c->soi].hasSurface || R > world_safe_radius(c->soi)) return;
    alt = collide_altitude(c->soi, *r);
    if (alt >= lift || R < 1.0) return;
    e = v2d_scale(*r, 1.0 / R);
    *r = v2d_add(*r, v2d_scale(e, lift - alt));
    vr = v2d_dot(*v, e);
    if (vr < 0.0) *v = v2d_sub(*v, v2d_scale(e, vr));
}

static void set_altitude(const World *w, Craft *c) {
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    c->altitude = (float)(g_bodies[c->soi].hasSurface ? collide_altitude(c->soi, r)
                                                      : v2d_len(r) - g_bodies[c->soi].radius);
}

void remote_step(World *w, int ci, double t, double dt) {
    Craft *c = &w->crafts[ci];
    Vec2d r = v2d_sub(v2d_sub(c->pos, body_pos(c->soi, t)), c->netErr);
    Vec2d v = v2d_sub(c->vel, body_vel(c->soi, t));
    double rot = c->rot - c->netErrRot, k = exp(-dt / REMOTE_TAU);
    if (c->grounded) c->netAcc = v2d(0.0, 0.0);
    else {
        if (t - c->netT > STALE_S) c->netAcc = v2d(0.0, 0.0);
        v = v2d_add(v, v2d_scale(v2d_add(gravity(c->soi, r), c->netAcc), dt));
        c->netAcc = v2d_rot(c->netAcc, c->angv * dt);
    }
    r = v2d_add(r, v2d_scale(v, dt));
    rot += c->angv * dt;
    clamp_ground(c, &r, &v);
    c->netErr = v2d_scale(c->netErr, k);
    c->netErrRot *= k;
    c->pos = v2d_add(v2d_add(body_pos(c->soi, t + dt), r), c->netErr);
    c->vel = v2d_add(body_vel(c->soi, t + dt), v);
    c->rot = wrap_angle(rot + c->netErrRot);
    set_altitude(w, c);
}

void remote_coast(World *w, int ci, double t0) {
    Craft *c = &w->crafts[ci];
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, t0)), v = v2d_sub(c->vel, body_vel(c->soi, t0));
    c->netErr = v2d(0.0, 0.0);
    c->netErrRot = 0.0;
    c->netAcc = v2d(0.0, 0.0);
    if (!c->grounded && v2d_len(r) > world_safe_radius(c->soi)) {
        if (orbit_from_state(&c->orbit, c->soi, g_bodies[c->soi].gm, r, v, t0) == 0) {
            c->onRails = 1;
            world_move_rails(w, ci, t0);
            return;
        }
    }
    c->pos = v2d_add(body_pos(c->soi, w->time), r);   // in the air or on the ground: wait for its owner
    c->vel = v2d_add(body_vel(c->soi, w->time), v);
}

int remote_near(const World *w, int k) {
    const Craft *c = &w->crafts[k];
    int i;
    if (!w->net.player || c->remote || !c->alive || c->kind != CRAFT_ROCKET) return 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        if (!o->alive || !o->remote || o->kind != CRAFT_ROCKET || o->soi != c->soi) continue;
        if (v2d_len2(v2d_sub(o->pos, c->pos)) <= NC_BUBBLE * NC_BUBBLE) return 1;
    }
    return 0;
}

// Steps of the owner's integrator, from r, v over `left` seconds (forward or back).
static void guess(int soi, Vec2d *r, Vec2d *v, Vec2d acc, double angv, double left) {
    while (fabs(left) > 1e-9) {
        double h = left > 0.0 ? GUESS_H : -GUESS_H;
        if (fabs(h) > fabs(left)) h = left;
        *v = v2d_add(*v, v2d_scale(v2d_add(gravity(soi, *r), acc), h));
        *r = v2d_add(*r, v2d_scale(*v, h));
        acc = v2d_rot(acc, angv * h);
        left -= h;
    }
}

void remote_predict(const RemotePose *p, double t, Vec2d *ro, Vec2d *vo, double *rot) {
    Vec2d r = p->r, v = p->v;
    double left = t - p->t, turn = clampd(left, -REMOTE_MAX_GUESS, REMOTE_MAX_GUESS);
    if (p->landed) {   // standing or sliding: hold, with a little of its speed
        if (v2d_len(v) > 0.05) r = v2d_add(r, v2d_scale(v, turn));
        if (fabs(p->angv) <= 0.005) turn = 0.0;
    } else {
        Orbit o;
        Vec2d rk, vk;
        if (v2d_len(p->acc) > 1e-4 && left > 0.0) {   // thrust is guessed for a limited time
            guess(p->soi, &r, &v, p->acc, p->angv, turn);
            left -= turn;
        }
        if (fabs(left) <= 0.5 && !p->rails) guess(p->soi, &r, &v, v2d(0.0, 0.0), 0.0, left);
        else if (orbit_from_state(&o, p->soi, g_bodies[p->soi].gm, r, v, t - left) == 0) {
            orbit_state_at(&o, t, &rk, &vk);
            if (isfinite(rk.x) && isfinite(rk.y) && isfinite(vk.x) && isfinite(vk.y)) { r = rk; v = vk; }
        }
        if (p->rails && fabs(t - p->t) > REMOTE_MAX_GUESS) turn = 0.0;
    }
    *rot = p->rot + p->angv * turn;
    *ro = r;
    *vo = v;
}

// After a crash seen here: does this pose come from before its owner knew of it?
static int before_hit(const Craft *c, const RemotePose *p) {
    double d0 = v2d_len(v2d_sub(p->v, c->netV0)), d1 = v2d_len(v2d_sub(p->v, c->netV1));
    return v2d_len(v2d_sub(c->netV1, c->netV0)) > HOLD_DV && d0 < d1;
}

// A guess that is finite and inside what a world can hold: a pose that predicts anything else is not applied.
static int sane_guess(Vec2d r, Vec2d v, double rot) {
    return isfinite(r.x) && isfinite(r.y) && isfinite(v.x) && isfinite(v.y) && isfinite(rot) &&
           fabs(r.x) <= POSE_MAX_R && fabs(r.y) <= POSE_MAX_R && fabs(v.x) <= POSE_MAX_V && fabs(v.y) <= POSE_MAX_V;
}

int remote_pose(World *w, int ci, const RemotePose *p) {
    Craft *c = &w->crafts[ci];
    Vec2d r, v, at, e;
    double rot, t = w->time, age = w->time - p->t;
    int still = p->landed && v2d_len(p->v) < 0.05 && fabs(p->angv) < 0.005;
    if (!c->alive || !c->remote) return 0;
    // Late or doubled, however late: a resent CRAFT can be many seconds old. Only when my own clock was set
    // back (the newest one used is in the future now) does an older time count as news.
    if (p->t <= c->netT && !(c->netT > t + 2.0 && p->t < c->netT - 2.0)) return 0;
    if (t < c->netHold + HOLD_MORE && t > c->netHold - 5.0) {
        if (t < c->netHold || before_hit(c, p)) return 0;
    }
    remote_predict(p, t, &r, &v, &rot);
    if (!sane_guess(r, v, rot)) return 0;
    at = v2d_add(body_pos(p->soi, t), r);
    e = v2d_sub(c->pos, at);
    if (c->soi != p->soi || v2d_len(e) > REMOTE_SNAP || c->netT == 0.0 || still || p->rails) {
        c->netErr = v2d(0.0, 0.0);
        c->netErrRot = 0.0;
    } else {
        c->netErr = e;
        c->netErrRot = wrap_angle(c->rot - rot);
    }
    c->soi = p->soi;
    c->netT = p->t;
    c->grounded = p->landed;
    c->floating = p->splashed;
    c->parked = 0;
    c->onRails = 0;
    c->netAcc = p->acc;
    if (age > 0.0 && age < REMOTE_MAX_GUESS) c->netAcc = v2d_rot(p->acc, p->angv * age);
    c->angv = still || p->rails ? 0.0 : p->angv;
    c->vel = v2d_add(body_vel(p->soi, t), v);
    c->pos = v2d_add(at, c->netErr);
    c->rot = wrap_angle(rot + c->netErrRot);
    if (still) {
        c->parked = 1;
        c->parkRel = r;
        c->vel = body_vel(p->soi, t);
    } else if (p->rails && orbit_from_state(&c->orbit, p->soi, g_bodies[p->soi].gm, r, v, t) == 0) {
        c->onRails = 1;
    }
    set_altitude(w, c);
    return 1;
}
