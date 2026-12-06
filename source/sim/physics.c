// physics.c - one physics step for one craft. Forces that change slowly (aero, heat,
// engines, devices) are evaluated once per step; gravity and terrain contacts are
// integrated in 4 sub-steps near the ground (semi-implicit Euler). Rotation damping
// (aero, SAS reaction wheels) is implicit so a light craft cannot oscillate.
#include <math.h>
#include "physics.h"
#include "aero.h"
#include "aero_wing.h"
#include "heat.h"
#include "collide.h"
#include "legs.h"
#include "staging.h"
#include "eva.h"
#include "bodies.h"
#include "atmo.h"
#include "simint.h"
#include "resources.h"
#include "goals.h"
#include "drive.h"

#define SAS_KILL_TIME 0.3     // s: SAS gimbal tries to stop the spin in this time
#define SAS_KP 1.5            // 1/s: SAS turn rate per rad of heading error (last bit)
#define SAS_WMAX 0.6          // rad/s: fastest SAS turn towards a target heading
#define SAS_BRAKE 0.5         // SAS plans its stop with this share of the wheel torque
#define WHEEL_WMAX 1.5        // rad/s: the stick cannot spin a craft faster than this with its wheels
#define REST_V 0.05           // m/s
#define REST_W 0.005          // rad/s
#define REST_MU 0.8           // static-friction cone for the rest hold: = FRIC_MU in collide.c
#define REST_CREEP_V 0.5      // m/s: a steady creep below this is caught by the rest hold
#define REST_CREEP_DV 0.002   // m/s per step (0.12 m/s^2): "steady" = speed changes less
#define REST_SPAN 0.01        // share of the half size: contacts on both sides of the com, give or take this
#define LAND_FRAMES 30
#define NEAR_GROUND 2.0       // m of clearance below which contact sub-steps are used
#define SEA_REST_V 0.3        // m/s: afloat, slower than this (the sea never holds still) ...
#define SEA_REST_W 0.05       // rad/s: ... and turning slower than this counts as splashed down

static int finite2(Vec2d a) { return isfinite(a.x) && isfinite(a.y); }

// SAS turn rate wanted at heading rot towards target tgt (NAN: just stop the spin).
// Never faster than the wheels can stop within the remaining error: no overshoot.
static double sas_want(double tgt, double rot, double alpha) {
    double e, ae, wv;
    if (isnan(tgt)) return 0.0;
    e = wrap_angle(tgt - rot);
    ae = fabs(e);
    wv = SAS_KP * ae;
    if (alpha > 0.0 && sqrt(alpha * ae) < wv) wv = sqrt(alpha * ae);
    if (wv > SAS_WMAX) wv = SAS_WMAX;
    return e < 0.0 ? -wv : wv;
}

// SAS turn rate wanted now: towards its target, or a slow lean that puts a hanging leg down (legs.c).
static double sas_rate(const Craft *c, double tgt, double rot, double alpha, double lean) {
    return c->legLean ? (double)c->legLean * lean : sas_want(tgt, rot, alpha);
}

// Wheel torque of stick input rin: never past WHEEL_WMAX (slowing a faster spin is always allowed).
static double wheel_stick(double rin, double wheel, double angv, double I, double h) {
    double tq = rin * wheel, room = (WHEEL_WMAX - (tq > 0.0 ? angv : -angv)) * I / h;
    if (room < 0.0) room = 0.0;
    return fabs(tq) > room ? (tq > 0.0 ? room : -room) : tq;
}

static void destroy_all(World *w, int ci) {
    Craft *c = &w->crafts[ci];
    int i;
    for (i = 0; i < c->nparts; i++) c->parts[i].state |= PS_DESTROYED;
    c->needSplit = 1;
    world_push_event(w, EV_EXPLODE, c->pos, c->vel, c->halfExtent * 2.0f, ci, c->parts[0].def);
}

void physics_step(World *w, int ci, double t, double dt) {
    Craft *c = &w->crafts[ci];
    const Body *b;
    Vec2d r, r0, v, v0, g, fAero, fEng = v2d(0.0, 0.0), fl, fNon;
    double R, h, rho, pfrac, speed, altT, tAero, dAero, tEng = 0.0, thrust, wheel;
    double hstep, rot, angv, m, I, u, maxAcc = 0.0, gRef = 0.0;
    double rin, tgt, alpha, want0, tWant, rcsCap, rcsRot = 0.0, wheelWork = 0.0, lean, lo = 1e9, hi = -1e9;
    int nsub, k, contacts = 0, hard = 0, wet = 0, walking, gOk = 0, steer, powered, sasOn;
    AeroOut ao;
    ContactOut co;
    Vec2d nsum = v2d(0.0, 0.0);
    if (!c->alive || c->nparts <= 0 || c->onRails || c->parked || c->mass <= 0.0f) return;
    if (eva_climbing(c)) return;   // riding a ladder: eva_climb_update places it
    b = &g_bodies[c->soi];
    r = v2d_sub(c->pos, body_pos(c->soi, t));
    v = v2d_sub(c->vel, body_vel(c->soi, t));
    if (!finite2(v)) v = v2d(0.0, 0.0);              // a bad rate (NaN / inf) is zeroed
    if (!isfinite(c->angv)) c->angv = 0.0;
    if (!isfinite(c->rotInput)) c->rotInput = 0.0f;
    R = v2d_len(r);
    if (!b->hasSurface && R < b->radius) {
        destroy_all(w, ci);
        return;
    }
    h = R - b->radius;
    rho = atmo_density(c->soi, h);
    pfrac = atmo_pressure_frac(c->soi, h);
    speed = v2d_len(v);
    altT = b->hasSurface ? collide_altitude(c->soi, r) : h;
    if (b->hasSurface) { gRef = R - altT; gOk = 1; }   // ground radius under the com, reused by sub-step 0

    staging_devices(w, ci, rho, speed, R > 0.0 ? v2d_dot(r, v) / R : 0.0, altT, dt);
    if (c->kind != CRAFT_ASTRONAUT) {   // power, deployables, drills, refinery, fuel cells
        res_step(w, ci, t, dt, 0.5 * rho * speed * speed, c->grounded);
        r = v2d_sub(c->pos, body_pos(c->soi, t));   // ore / fuel mass may have moved the com
        v = v2d_sub(c->vel, body_vel(c->soi, t));
        if (!finite2(v)) v = v2d(0.0, 0.0);
    }
    // steering: a probe-only craft without charge cannot steer at all; wheels and SAS need
    // charge (a crewed pod still turns by hand with gimbal / RCS)
    steer = res_can_steer(c);
    powered = res_powered(c);
    rin = steer ? (double)c->rotInput : 0.0;
    sasOn = c->sas && steer && powered;
    wheel = powered ? physics_wheel_torque(c) : 0.0;
    c->tipping = c->handTurn && rin != 0.0 && wheel > 0.0 && b->gm / (R * R) < GRIP_G;
    rcsCap = steer ? res_rcs_torque_cap(c, pfrac) : 0.0;
    alpha = SAS_BRAKE * wheel / (double)c->inertia;
    tgt = sasOn ? res_sas_target(c, t) : (double)NAN;
    lean = legs_lean_rate(b->gm / (R * R), (double)c->halfExtent);
    if (c->throttle > 0.0f) c->legLean = 0;
    want0 = sas_rate(c, tgt, c->rot, alpha, lean);
    tWant = sasOn ? (want0 - c->angv) * (double)c->inertia / SAS_KILL_TIME : 0.0;
    aero_surfaces(c, v, rho, rin, tWant, dt);   // control surfaces follow the stick / SAS first
    aero_compute(c, v, rho, &ao);
    heat_step(w, ci, speed, rho, pfrac, dt);
    fAero = ao.force;
    tAero = ao.torque;
    dAero = ao.damp;
    u = rin != 0.0 ? rin : (double)NAN;
    {   // an ion engine that was running and now cannot (no EC / no gas): tell the player once
        int was = (c->resWhy >> RES_WHY_ION_SHIFT) & 15, now;
        thrust = physics_engines(c, pfrac, speed, dt, u, tWant, &fl, &tEng);
        now = (c->resWhy >> RES_WHY_ION_SHIFT) & 15;
        if (now && !was) world_push_event(w, EV_ION_STOP, c->pos, c->vel, 1.0f, ci, now);
    }
    // SAS order: wheels first, then gimbal, then RCS for what the wheels cannot give
    if (rin != 0.0) rcsRot = rin;
    else if (sasOn && rcsCap > 0.0 && fabs(tWant) > wheel)
        rcsRot = clampd((tWant - (tWant > 0.0 ? wheel : -wheel)) / rcsCap, -1.0, 1.0);
    if (steer && c->rcsOn) {
        Vec2d fr;
        double tr, th = res_rcs(c, pfrac, dt, (double)c->rcsX, (double)c->rcsY, rcsRot, &fr, &tr);
        if (th > 0.0) {
            fl = v2d_add(fl, fr);
            tEng += tr;
            thrust += th;
        }
    }
    if (thrust > 0.0) {
        fEng = v2d_rot(fl, c->rot);
        // fuel burnt: mass / com moved (pos follows the new com). Not when parts broke this step:
        // recompute drops them, and world_split (which recomputes) must still see them.
        if (!c->needSplit) craft_recompute(c);
        r = v2d_sub(c->pos, body_pos(c->soi, t));
        v = v2d_sub(c->vel, body_vel(c->soi, t));
        gOk = 0;
    }
    if (c->kind == CRAFT_ASTRONAUT) thrust += eva_jetpack(c, dt, &fEng);
    c->thrustNow = (float)thrust;
    m = c->mass;
    I = c->inertia;
    fNon = v2d_add(fAero, fEng);
    r0 = r;
    v0 = v;

    walking = c->kind == CRAFT_ASTRONAUT && c->evaWalkDir != 0;
    c->driveNow = ci == w->active ? drive_amount(c) : 0.0f;   // rover motor wheels (drive.c): collide pushes with it
    c->driveTouch = 0;
    nsub = (b->hasSurface && altT < (double)c->halfExtent + NEAR_GROUND + speed * dt) ? 4 : 1;
    hstep = dt / nsub;
    rot = c->rot;
    angv = c->angv;
    for (k = 0; k < nsub; k++) {
        double R3, tq, pred, tw;
        Vec2d a, fc;
        if (nsub > 1) {
            if (!gOk) gRef = v2d_len(r) - collide_altitude(c->soi, r);
            gOk = 0;
            collide_contacts(w, ci, r, v, rot, angv, 1, gRef, &co);
            fc = co.force;
            contacts += co.contacts;
            hard += co.hard;
            if (co.lo < lo) lo = co.lo;
            if (co.hi > hi) hi = co.hi;
            v = v2d_add(v, v2d_scale(co.imp, 1.0 / m));   // broken parts took part of the hit
            angv += co.impT / I;
            r = v2d_add(r, co.push);
            wet += co.wet;
            nsum = v2d_add(nsum, co.nsum);
        } else {
            fc = v2d(0.0, 0.0);
            co.torque = 0.0;
        }
        R3 = v2d_len(r);
        R3 = R3 * R3 * R3;
        g = v2d_scale(r, -b->gm / R3);
        a = v2d_add(g, v2d_scale(v2d_add(fNon, fc), 1.0 / m));
        {
            double acc = v2d_len(v2d_scale(v2d_add(fNon, fc), 1.0 / m));
            if (acc > maxAcc) maxAcc = acc;
        }
        v = v2d_add(v, v2d_scale(a, hstep));
        r = v2d_add(r, v2d_scale(v, hstep));
        tq = tAero + tEng + co.torque;
        pred = angv + hstep * tq / I;
        if (rin != 0.0) tw = wheel_stick(rin, wheel, pred, I, hstep);
        else if (sasOn) tw = clampd((sas_rate(c, tgt, rot, alpha, lean) - pred) * I / hstep, -wheel, wheel);
        else tw = 0.0;
        wheelWork += fabs(tw) * hstep;
        angv = pred + hstep * tw / I;
        angv /= 1.0 + hstep * dAero / I;
        rot += angv * hstep;
    }
    legs_adapt(c, r, rot, angv, v2d_dot(v, v2d_norm(r)), contacts > 0, hard, nsub > 1, dt);
    c->grounded = contacts > 0 || wet > 0;   // afloat counts as down (no rails, no warp, EVA swims)
    c->floating = contacts == 0 && wet > 0;
    res_wheel_drain(c, wheelWork, dt);
    drive_after_step(w, ci, c->driveTouch, v, dt);
    if (c->kind == CRAFT_ASTRONAUT) eva_ground(c, r, &v, rot, &angv, dt);
    if (contacts > 0) {
        Vec2d e = v2d_norm(r), nb = v2d_norm(nsum);
        // held only inside the friction cone (tan slope < mu = 38.7 deg); the old
        // sin < 0.5 gate (30 deg) left 30-38.7 deg slopes creeping on viscous friction forever
        double cn = v2d_dot(nb, e);
        int flat = cn > 0.0 && fabs(v2d_cross(nb, e)) < REST_MU * cn;
        double sp = v2d_len(v), sp0 = v2d_len(v0);
        // still, or creeping at a steady speed: inside the cone viscous friction settles at
        // a constant creep (0.11 m/s on a 33 deg Mercury slope) that static friction stops
        int slow = sp < REST_V || (sp < REST_CREEP_V && fabs(sp - sp0) < REST_CREEP_DV);
        // it must stand on something: a craft balancing on one foot is not at rest
        double span = REST_SPAN * (double)c->halfExtent;
        int stands = c->kind == CRAFT_ASTRONAUT || (lo < span && hi > -span);
        // feet can rock to and fro from one sub-step to the next (long legs, weight high): that goes
        // nowhere, so a craft whose attitude did not move over the whole step is not turning either
        int still = fabs(angv) < REST_W || (contacts > 0 && fabs(rot - c->rot) < REST_W * dt);
        if (flat && stands && !walking && !c->tipping && c->driveNow == 0.0f && thrust <= 0.0 && slow && still) {
            Vec2d tg = v2d_perp(nb);   // static friction: resting contacts do not slide
            r = v2d_sub(r, v2d_scale(tg, v2d_dot(v2d_sub(r, r0), tg)));
            v = v2d(0.0, 0.0);
            angv = 0.0;
            rot = c->rot;              // nor tilt: no slow attitude creep while held
            if (c->restFrames < 100000) c->restFrames++;
            if (c->restFrames == LAND_FRAMES) {
                world_push_event(w, EV_LANDED, c->pos, c->vel, 0.0f, ci, -1);
                goals_landed(w, ci, 0);
            }
        } else if (c->restFrames < LAND_FRAMES) c->restFrames = 0;
    } else if (c->floating) {   // afloat: never held, splashed down once it has settled
        if (!walking && thrust <= 0.0 && v2d_len(v) < SEA_REST_V && fabs(angv) < SEA_REST_W) {
            if (c->restFrames < 100000) c->restFrames++;
            if (c->restFrames == LAND_FRAMES) {
                world_push_event(w, EV_LANDED, c->pos, c->vel, 0.0f, ci, -1);
                goals_landed(w, ci, 1);
            }
        } else if (c->restFrames < LAND_FRAMES) c->restFrames = 0;
    } else {
        c->restFrames = 0;
    }
    if (!finite2(r) || !finite2(v) || !isfinite(rot) || !isfinite(angv)) {
        r = r0;   // a NaN came out of the step: keep the last good state, stop the spin
        v = v0;
        rot = c->rot;
        angv = 0.0;
    }
    c->rot = wrap_angle(rot);
    c->angv = angv;
    c->pos = v2d_add(body_pos(c->soi, t + dt), r);
    c->vel = v2d_add(body_vel(c->soi, t + dt), v);
    c->altitude = (float)(b->hasSurface ? collide_altitude(c->soi, r) : v2d_len(r) - b->radius);
    if (maxAcc / SIM_G0 > (double)c->maxG) c->maxG = (float)(maxAcc / SIM_G0);
}
