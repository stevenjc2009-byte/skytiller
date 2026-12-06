// touchdown.c - plays the fall forward from where the craft is, with the game's own gravity, air,
// parachute rules and ground. First run: controls as they are. Second run: braking from now on,
// straight against the motion. Only when both end in a hit that breaks something is it too fast,
// so a normal landing burn that has not started yet stays quiet.
#include <math.h>
#include <string.h>
#include "touchdown.h"
#include "aero.h"
#include "aero_pod.h"
#include "atmo.h"
#include "bodies.h"
#include "collide.h"
#include "simint.h"
#include "terrain.h"
#include "thrust_lit.h"
#include "wheel.h"

#define WATER_MUL 2.5     // as collide_water.c: the sea forgives this much more
#define SKID 0.25         // as collide.c: speed along the ground counts this much
#define FIRST_M 0.15      // m: parts this close to the lowest one touch with it
#define SPLASH_M 1.5      // m: in the sea the parts above go in at nearly the same speed
#define SINKING 0.5       // m/s downward before there is anything to warn about
#define LEVEL_S 4.0       // s: how fast the braking run takes the sinking off while it still moves sideways
#define TURN_STEP 0.15    // rad: the air force is worked out again when the flow turns this far

typedef struct { double depth, tol, skid; } Foot;   // lowest point under the com and what it can take

static Craft s_c;         // scratch copy: the air and chute sums never touch the real craft

// The lowest part with the craft leaning `tilt` from upright. wet: for the sea, which only meets the
// part bodies (not the leg feet or tyres).
static Foot foot_of(const Craft *c, double tilt, int wet) {
    Foot f = { 0.0, 1e9, SKID };
    double cs = cos(tilt), sn = sin(tilt);
    int i, k, pass;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            const PartDef *d = &g_parts[p->def];
            float cx, cy, w, h;
            Vec2f pt[5];
            int n = 0;
            if (!part_alive(p)) continue;
            part_rect(p, &cx, &cy, &w, &h);
            if (d->kind == PK_WHEEL && !wet) pt[n++] = wheel_hub(p);
            else
                for (k = 0; k < 4; k++) pt[n++] = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * w, cy + ((k & 2) ? 0.5f : -0.5f) * h);
            if (d->kind == PK_LEGS && (p->state & PS_ACTIVE) && !wet) {
                Part out = *p;
                out.anim = 1.0f;   // legs on their way out will be out
                pt[n++] = part_leg_foot(&out);
            }
            for (k = 0; k < n; k++) {
                double dep = -(((double)pt[k].x - (double)c->com.x) * sn + ((double)pt[k].y - (double)c->com.y) * cs);
                if (d->kind == PK_WHEEL && !wet) dep += (double)wheel_radius(p);
                if (!pass) {
                    if (dep > f.depth) f.depth = dep;
                } else if (dep > f.depth - (wet ? SPLASH_M : FIRST_M) && (double)d->crashTol < f.tol) {
                    f.tol = (double)d->crashTol;
                    f.skid = d->kind == PK_WHEEL ? 0.0 : SKID;
                }
            }
        }
    return f;
}

// Drag and lift of the craft without its chutes, per unit of 1/2 rho v^2, for flow along `flow`
// (unit, craft frame): *along is negative (drag), *side is across the motion.
static void air_shape(Vec2d flow, double rot, double *along, double *side) {
    Vec2d v = v2d_rot(flow, rot);
    AeroOut a;
    s_c.rot = rot;
    aero_compute(&s_c, v, 2.0, &a);   // speed 1, density 2: 1/2 rho v^2 = 1
    *along = v2d_dot(a.force, v);
    *side = v2d_cross(v, a.force);
}

typedef struct { uint8_t state[CRAFT_MAX_PARTS]; float anim[CRAFT_MAX_PARTS]; } Chutes;

// One step of the parachutes (the rules of staging_devices). Returns their drag area, *open if any.
static double chute_step(Chutes *k, const Craft *c, double rho, double speed, double vUp, double alt,
                         double dt, int *open) {
    double area = 0.0;
    int i, mainFull = 0;
    *open = 0;
    for (i = 0; i < c->nparts; i++) {
        const PartDef *d = &g_parts[c->parts[i].def];
        uint8_t *s = &k->state[i];
        if (d->kind != PK_CHUTE || (*s & PS_DESTROYED)) continue;
        if (*s & PS_ACTIVE) {
            double rip = d->drogue ? DROGUE_RIP_V : CHUTE_RIP_V;
            if (rho * speed * speed > g_bodies[BODY_EARTH].rho0 * rip * rip) { *s |= PS_DESTROYED; continue; }
            k->anim[i] = (float)fmin(1.0, (double)k->anim[i] + dt / (double)CHUTE_OPEN_TIME);
            if (!(*s & PS_CHUTE_FULL) && rho > 0.0 && alt < (d->drogue ? DROGUE_FULL_ALT : CHUTE_FULL_ALT)) {
                *s |= PS_CHUTE_FULL;
                k->anim[i] = 0.0f;
            }
            if (!d->drogue && (*s & PS_CHUTE_FULL) && k->anim[i] > 0.6f) mainFull = 1;
        } else if ((*s & PS_ARMED) && rho > CHUTE_SEMI_RHO && vUp < 0.0 &&
                   speed < (d->drogue ? DROGUE_SEMI_MAXV : CHUTE_SEMI_MAXV)) {
            *s = (uint8_t)((*s & ~PS_ARMED) | PS_ACTIVE);
            k->anim[i] = 0.0f;
        }
        if (!(*s & PS_ACTIVE)) continue;
        *open = 1;
        area += (double)d->area * (double)((*s & PS_CHUTE_FULL) ? CHUTE_SEMI_FRAC + (1.0f - CHUTE_SEMI_FRAC) * k->anim[i]
                                                                 : CHUTE_SEMI_FRAC * k->anim[i]);
    }
    for (i = 0; mainFull && i < c->nparts; i++)   // the main is open: drogues are cut
        if (g_parts[c->parts[i].def].kind == PK_CHUTE && g_parts[c->parts[i].def].drogue && (k->state[i] & PS_ACTIVE))
            k->state[i] |= PS_DESTROYED;
    return area;
}

// The braking pilot's push (m/s^2, at most `acc`): first what stops the sinking by the ground, the
// rest against the sideways speed.
static Vec2d brake_push(Vec2d up, Vec2d side, double acc, double vUp, double vSide, double gEff,
                        double h, double soft, double dt) {
    double ay = fmax(0.0, gEff), ax;
    if (vUp < -soft) {
        double stop = (vUp * vUp - soft * soft) / (2.0 * fmax(h, 0.5));
        if (fabs(vSide) > 4.0 * soft) stop = fmax(stop, -vUp / LEVEL_S);   // still skating: level off first
        ay += stop;
    }
    if (ay > acc) ay = acc;
    ax = fmin(sqrt(fmax(0.0, acc * acc - ay * ay)), fabs(vSide) / dt);
    return v2d_add(v2d_scale(up, ay), v2d_scale(side, vSide > 0.0 ? -ax : ax));
}

// Plays the fall. brakeAcc < 0: the engines stay as they are; else a pilot braking with up to
// brakeAcc, from now if the engine is already pushing, else after TD_REACT.
// Returns 1 and fills out (secs, speed, tol) if it reaches the ground within TD_LOOK_S.
static int fall(const World *w, const Craft *c, double brakeAcc, Touchdown *out) {
    const Body *b = &g_bodies[c->soi];
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time)), v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    Vec2d up = v2d_norm(r), side = v2d_perp(up), flow = v2d(0.0, 0.0), nose = v2d(-sin(c->rot), cos(c->rot));
    double tilt = wrap_angle(c->rot - atan2(-up.x, up.y)), t = 0.0, m = (double)c->mass;
    double hold = brakeAcc < 0.0 ? (double)c->thrustNow / m : 0.0;
    double holdUp = hold * v2d_dot(nose, up), holdSide = hold * v2d_dot(nose, side), vt0 = v2d_dot(v, side);
    double along = 0.0, lift = 0.0, sea = terrain_sea_level(c->soi);
    Foot lean = foot_of(&s_c, tilt, 0), hang = foot_of(&s_c, 0.0, 0);
    Chutes k;
    int i, shaped = 0, open = 0;
    for (i = 0; i < c->nparts; i++) {
        k.state[i] = c->parts[i].state;
        k.anim[i] = c->parts[i].anim;
    }
    while (t < TD_LOOK_S) {
        double R = v2d_len(r), speed = v2d_len(v), vUp, alt, h, rho, area, dt, drag = 0.0, G = b->gm / (R * R);
        Vec2d a, e, dir;
        const Foot *f;
        int braking = brakeAcc >= 0.0 && t >= (c->thrustNow > 0.0f ? 0.0 : TD_REACT);
        up = v2d_scale(r, 1.0 / R);
        side = v2d_perp(up);
        vUp = v2d_dot(v, up);
        alt = collide_altitude(c->soi, r);
        f = open ? &hang : &lean;   // under a canopy it hangs upright
        h = alt - f->depth;
        if (h <= 0.0) {
            double ang = atan2(r.y, r.x), slope, G0 = b->radius + terrain_height_slope(c->soi, ang, &slope);
            int wet = sea > TERRAIN_NO_SEA && sea - terrain_height(c->soi, ang) > TD_DEEP;
            double vn, vs;
            e = wet ? up : v2d_norm(v2d_sub(up, v2d_scale(side, slope / G0)));
            vn = fmax(0.0, -v2d_dot(v, e));
            vs = f->skid * v2d_dot(v, v2d_perp(e));
            if (wet) vs = SKID * v2d_dot(v, side);
            out->secs = t;
            out->speed = sqrt(vn * vn + vs * vs);
            out->tol = wet ? foot_of(&s_c, open ? 0.0 : tilt, 1).tol * WATER_MUL : f->tol;
            if (!open && !wet && aero_pod_hard_fall(&s_c, -v2d_dot(v, up))) {   // collide.c: Titan takes the pod (ASK-A5)
                out->speed = -v2d_dot(v, up);
                out->tol = TITAN_FALL_V;
            }
            return 1;
        }
        if (braking && speed <= 0.8 * f->tol) return 0;   // saved
        dt = clampd(0.2 * h / (speed + 1.0), 0.05, 0.5);
        rho = atmo_density(c->soi, R - b->radius);
        area = chute_step(&k, c, rho, speed, vUp, alt, dt, &open);
        a = v2d_scale(up, -G);
        if (braking) {
            double vs = v2d_dot(v, side);
            a = v2d_add(a, brake_push(up, side, brakeAcc, vUp, vs, G - vs * vs / R, h, 0.7 * f->tol, dt));
        }
        else {
            if (holdSide * vt0 < 0.0 && v2d_dot(v, side) * vt0 <= 0.0) holdSide = 0.0;   // sideways speed is gone
            a = v2d_add(a, v2d_add(v2d_scale(up, holdUp), v2d_scale(side, holdSide)));
        }
        if (rho > 0.0 && speed > 0.5) {
            double rot = open ? atan2(v.x, -v.y) : atan2(-up.x, up.y) + tilt, q = 0.5 * rho * speed * speed;
            dir = v2d_rot(v2d_scale(v, 1.0 / speed), -rot);
            if (!shaped || v2d_dot(dir, flow) < cos(TURN_STEP)) {
                air_shape(dir, rot, &along, &lift);
                flow = dir;
                shaped = 1;
            }
            drag = 0.5 * rho * speed * (area - along) / m;   // 1/s, taken off implicitly below (stable)
            a = v2d_add(a, v2d_scale(v2d_perp(v), q * lift / (m * speed)));
        }
        v = v2d_add(v, v2d_scale(a, dt));
        v = v2d_scale(v, 1.0 / (1.0 + fmax(0.0, drag) * dt));
        r = v2d_add(r, v2d_scale(v, dt));
        t += dt;
    }
    return 0;
}

void touchdown_check(const World *w, int ci, double brake, Touchdown *out) {
    const Craft *c = &w->crafts[ci];
    const Body *b = &g_bodies[c->soi];
    Vec2d r, v;
    Touchdown saved;
    double R, G, vUp, h, p, full, spare;
    memset(out, 0, sizeof *out);
    if (!c->alive || c->kind != CRAFT_ROCKET || c->destroyedFlag || c->grounded || c->floating || c->parked ||
        c->onRails || !b->hasSurface || c->mass <= 0.0f) return;
    r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    R = v2d_len(r);
    G = b->gm / (R * R);
    vUp = v2d_dot(v, r) / R;
    if (vUp > -SINKING) return;
    h = collide_altitude(c->soi, r) - (double)c->halfExtent;
    if (h > -vUp * TD_LOOK_S + 0.5 * G * TD_LOOK_S * TD_LOOK_S) return;   // far out of reach
    s_c = *c;
    for (int i = 0; i < s_c.nparts; i++)
        if (g_parts[s_c.parts[i].def].kind == PK_CHUTE) s_c.parts[i].state &= (uint8_t)~PS_ACTIVE;
    if (!fall(w, c, -1.0, out) || out->speed <= out->tol) return;
    p = b->atmoHeight > 0.0 ? atmo_pressure_frac(c->soi, R - b->radius - (double)c->altitude) : 0.0;   // at the ground
    full = craft_lit_thrust(c, p, v2d_len(v)) / (double)c->mass;
    spare = full - G;
    if (spare <= 0.0) {
        out->warn = out->secs <= TD_NO_BRAKE_S;
        return;
    }
    memset(&saved, 0, sizeof saved);
    out->warn = fall(w, c, G + brake * spare, &saved) && saved.speed > saved.tol;
}

void touchdown_watch(TouchdownWatch *s, const World *w) {
    const Craft *c = &w->crafts[w->active];
    Touchdown t;
    if (s->serial != w->serial || s->uid != c->uid || w->time < s->at) {
        memset(s, 0, sizeof *s);
        s->serial = w->serial;
        s->uid = c->uid;
    }
    if (w->time < s->due) return;
    s->at = w->time;
    s->due = w->time + TD_EVERY;
    touchdown_check(w, w->active, TD_BRAKE, &t);
    if (t.warn) s->t = t;
    if (!c->alive || c->grounded || c->floating || c->onRails || c->parked) { s->on = s->count = 0; return; }
    if (t.warn == s->on) s->count = 0;
    else if (++s->count >= (s->on ? TD_OFF : TD_ON)) {
        s->on = t.warn;
        s->count = 0;
    }
}

int touchdown_secs(const TouchdownWatch *s, double now) {
    double left = s->t.secs - (now - s->at);
    return left > 1.0 ? (int)ceil(left) : 1;
}
