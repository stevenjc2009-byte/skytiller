// autopilot_down.c - the last part of the debug autopilot's landing: level braking, the fall
// through air, the last burn and the touchdown (see landap.h).
#include <math.h>
#include <stdio.h>
#include "autopilot_int.h"
#include "atmo.h"
#include "bodies.h"
#include "resources.h"
#include "simint.h"
#include "terrain.h"

#define FINAL_H 5.0        // m under the feet: from here down at the touchdown speed
#define CURVE 0.72         // share of the spare thrust the last burn is planned with
#define TILT 0.45          // sideways push at most this share of the upward push
#define SETTLE 300.0       // s to come to rest after the first contact

// Full-throttle acceleration of the lit engines at this air pressure.
static double thrust_acc(const Craft *c, double pfrac) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p) || d->kind != PK_ENGINE || !(p->state & PS_ACTIVE) || (p->state & PS_FLAMEOUT)) continue;
        f += (double)d->thrust * ((double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac) / (double)d->ispVac;
    }
    return c->mass > 0.0f ? f / (double)c->mass : 0.0;
}

// How far the lowest part (legs out) hangs below the centre of mass, standing upright.
static double below_com(const Craft *c) {
    double lo = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float cx, cy, w, h;
        if (!part_alive(p)) continue;
        part_rect(p, &cx, &cy, &w, &h);
        lo = fmax(lo, (double)(c->com.y - (cy - 0.5f * h)));
        if (g_parts[p->def].kind == PK_LEGS) lo = fmax(lo, (double)(c->com.y - part_leg_foot(p).y));
    }
    return lo;
}

// Push along (ax sideways, ay up) m/s^2: turn the nose there, thrust once it points.
static void thrust_to(const Craft *c, Vec2d up, Vec2d side, double ax, double ay, double aMax, ApControl *k) {
    Vec2d d = v2d_add(v2d_scale(up, ay), v2d_scale(side, ax));
    double n = v2d_len(d), off;
    ap_steer(c, ap_heading_of(d), 1.0, k);
    off = ap_off(c, d);
    if (off < 0.6 && aMax > 0.01) k->throttle = (float)clampd(n / aMax, 0.0, 1.0);
    else if (aMax <= 0.01) k->throttle = 0.01f;   // asks for the next stage (ap_update)
}

void ap_land_down(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    LandAp *la = &ap->la;
    const Body *b = &g_bodies[c->soi];
    Vec2d r, v, up, side;
    double R, vz, vh, g, aMax, aLow, hb, air, ang, sp, vFinal, gEff, tilt;
    ap_rel(w, c, &r, &v);
    R = v2d_len(r);
    up = v2d_scale(r, 1.0 / R);
    side = v2d_perp(up);   // counter-clockwise round the body
    vz = v2d_dot(v, up);
    vh = v2d_dot(v, side);
    sp = v2d_len(v);
    ang = atan2(r.y, r.x);
    g = b->gm / (R * R);
    gEff = g - vh * vh / R;
    air = b->atmoHeight > 0.0 ? 1.0 : 0.0;
    aMax = thrust_acc(c, air > 0.0 ? atmo_pressure_frac(c->soi, R - b->radius) : 0.0);
    aLow = thrust_acc(c, air > 0.0 ? atmo_pressure_frac(c->soi, R - b->radius - (double)c->altitude) : 0.0);   // thrust drops on the way down
    hb = (double)c->altitude - below_com(c);
    vFinal = clampd(0.2 + 0.6 * g, 0.2, 1.2);
    tilt = wrap_angle(ap_heading_of(up) - c->rot);
    if (la->sub >= LD_ENTRY) {
        k->chutes = b->atmoHeight > 0.0;
        k->legs = hb < fmax(150.0, 8.0 * -vz) && la->sub >= LD_DOWN;
    }
    if (c->grounded && la->sub >= LD_BRAKE && la->sub != LD_REST) {
        la->sub = LD_REST;
        la->tTouch = la->tFoot = w->time;
    }
    switch ((LandSub)la->sub) {
    case LD_BRAKE: {   // take the sideways speed off, level
        double vs = fabs(vh), dh = R - la->rLow, vzd, ay, ax, dir = vh >= 0.0 ? 1.0 : -1.0;
        double aUse = aMax > 0.01 ? aMax : 1.0, room = fmax(0.0, hb - 30.0), drift = fmin(40.0, 0.2 * sqrt(2.0 * g * fmax(hb, 1.0)));
        snprintf(k->status, sizeof k->status, "BRAKING %.0f M/S", vs);
        if (dh > 0.0) vzd = -sqrt(0.4 * fmax(0.05, aUse - g) * dh);
        else vzd = fmin(fmin(10.0, 0.05 * -dh), sqrt(g * -dh));   // never thrown up off a tiny moon
        if (vz < 0.0 && -vz > sqrt(2.0 * 0.6 * fmax(0.05, aUse - g) * room)) vzd = 0.0;   // the ground comes first
        ay = clampd((vzd - vz) / 4.0 + gEff, 0.0, 0.92 * aUse);
        if (!la->haveSite && la->vKeep <= 0.0 && vs < fmin(40.0, 0.12 * sqrt(b->gm / b->radius) + 2.0)) {
            double tf = 1.2 * sqrt(2.0 * fmax(hb, 1.0) / g), reach = b->radius > 5000.0 ? fmin(vs, drift) * tf : 0.0, step;
            step = fmax(6.0, (reach + 400.0) / 120.0);
            la->siteAng = ap_land_pick(c->soi, ang, dir > 0.0 ? reach : 0.0, dir > 0.0 ? 0.0 : reach, step);
            la->haveSite = 1;
        }
        if (la->vKeep <= 0.0 && la->haveSite) {   // leave just the speed that drifts it to the landing place
            double dx = wrap_angle(la->siteAng - ang) * b->radius, tf = 1.2 * sqrt(2.0 * fmax(hb, 1.0) / g);
            double want = clampd(dx / tf, -drift, drift), err = want - vh;
            if (fabs(err) < fmin(1.0, 0.05 + 0.1 * vs) || err * dir > 0.0) { la->sub = LD_DOWN; break; }
            ax = err / 2.0;
        } else {
            if (la->vKeep > 0.0 && vs <= la->vKeep) { la->sub = LD_ENTRY; break; }
            ax = -dir * fmax(vs - la->vKeep + 1.0, 1.0) / 2.0;
        }
        {
            double axMax = sqrt(fmax(0.0, aUse * aUse - ay * ay));
            thrust_to(c, up, side, clampd(ax, -axMax, axMax), ay, aMax, k);
        }
        break;
    }
    case LD_ENTRY:   // falling through air, tail first
        snprintf(k->status, sizeof k->status, "ENTERING AIR %.0f M/S", sp);
        if (la->capsule == 1 && ap_land_shield_covered(c)) {   // let the stages under the shield go
            // pushed off downward: a stage let go straight ahead is braked by the air and comes back
            Vec2d d = R > b->radius + b->atmoHeight ? up : v2d_scale(v, -1.0);
            ap_steer(c, ap_heading_of(d), 0.0, k);
            if (w->time - ap->tStage > 2.0 && ap_off(c, d) < 0.15) {
                if (c->nextStage > craft_max_stage(c)) la->capsule = 2;   // nothing left to fire
                else { k->stage = 1; ap->tStage = w->time; }
            }
            break;
        }
        if (la->capsule) k->warp = sp > 400.0 ? 0 : ap_warp_for(dt, hb / fmax(1.0, sp) - 10.0, 0);
        if (sp > 30.0) k->sasMode = SAS_RETROGRADE;   // SAS holds against the air with all the wheels have
        else ap_steer(c, ap_heading_of(up), 0.0, k);
        if (la->powered) {
            double stop = sp * sp / (2.0 * 0.55 * fmax(0.1, aLow - g));
            if ((fabs(vh) < 40.0 && hb < 4000.0) || hb < 1.3 * stop + 100.0) {
                la->siteAng = ap_land_pick(c->soi, ang, 150.0, 150.0, 6.0);
                la->haveSite = 1;
                la->sub = LD_DOWN;
            }
        } else if (hb < 150.0) la->sub = LD_DOWN;
        break;
    case LD_DOWN: {
        double aNet = fmax(0.05, 0.95 * aLow - g), h = fmax(0.0, hb - FINAL_H), vc, dx, vxd, ax, axMax, ay, ff = 0.0, cap;
        int tiny = g < 0.1;
        if (!la->powered) {   // chutes alone
            snprintf(k->status, sizeof k->status, "LANDING %.1f M/S", -vz);
            ap_steer(c, ap_heading_of(up), 0.0, k);
            break;
        }
        vc = sqrt(2.0 * CURVE * aNet * h) + vFinal;
        cap = (tiny ? 0.15 : 0.35) * vc;   // m/s sideways at most
        if (h > 0.0) ff = CURVE * aNet;
        if (!la->lit && (-vz > 0.93 * vc || hb < FINAL_H)) la->lit = 1;
        if (la->lit && -vz < 0.5 * vc && hb > 60.0) la->lit = 0;
        snprintf(k->status, sizeof k->status, la->lit ? "LANDING BURN %.1f M/S" : "FALLING %.0f M/S", fabs(vz));
        if (!la->lit) {
            double vd = clampd(hb / 30.0, 0.5, 15.0);
            if (g < 0.1 && hb > 60.0 && -vz < 0.6 * vd && vd < 0.5 * vc) {   // hardly any weight: push it down
                thrust_to(c, up, side, clampd(-vh, -0.3, 0.3), clampd(-vd - vz, -0.6, 0.0), aMax, k);
                break;
            }
            ap_steer(c, ap_heading_of(up), 0.0, k);
            k->warp = ap_warp_for(dt, (vc + vz) / g * 0.5 - 4.0, 0);
            break;
        }
        if (la->lit == 1) {   // where it comes down now: the flattest ground near there
            double tGo = 1.6 * hb / fmax(1.0, -vz), far = hb > 40.0 ? 0.2 * hb + 10.0 : 0.0, mid = 0.5 * vh * tGo;
            if (far > 0.0) {
                la->siteAng = ap_land_pick(c->soi, ang + mid / b->radius, far, far, fmax(3.0, far / 30.0));
                la->haveSite = 1;
            }
            la->lit = 2;
        }
        dx = la->haveSite ? wrap_angle(la->siteAng - ang) * b->radius : 0.0;
        vxd = hb > (tiny ? 25.0 : 14.0) ? clampd(1.8 * dx / fmax(2.0, 1.6 * hb / fmax(0.5, -vz)), -cap, cap) : 0.0;
        ay = (-vc - vz) / 0.6 + gEff + (vz < -vFinal ? ff * fmin(1.0, -vz / vc) : 0.0);
        if (ay < 0.0) ay = 0.0;
        axMax = TILT * fmax(ay, 0.3 * g);
        if (hb > (tiny ? 5.0 : 10.0)) axMax = fmax(axMax, 0.15);   // hardly any weight: the push goes sideways
        ax = clampd((vxd - vh) / (hb > 10.0 ? 1.5 : 1.0), -axMax, axMax);
        if (ay > 0.97 * aMax) ay = 0.97 * aMax;
        if (hb < 1.5) ax = clampd(ax, -0.1 * ay, 0.1 * ay);
        if (ay <= 0.02 * g && fabs(vxd - vh) < 0.1 + 0.05 * vc) { ap_steer(c, ap_heading_of(up), 0.0, k); break; }
        thrust_to(c, up, side, ax, ay, aMax, k);
        break;
    }
    default: {   // LD_REST: engine off, hold level with the ground until it stands
        double s, lean, upright;
        snprintf(k->status, sizeof k->status, "TOUCHDOWN");
        terrain_height_slope(c->soi, ang, &s);
        lean = ap_heading_of(v2d_sub(up, v2d_scale(side, s / b->radius)));
        upright = fabs(tilt) < 0.7;
        if (c->grounded) la->tFoot = w->time;
        else if (la->powered && upright && w->time - la->tFoot > 0.5 && hb > 0.3) { la->sub = LD_DOWN; break; }   // bounced
        if (fabs(wrap_angle(lean - c->rot)) > 0.15 && w->time - la->tTouch < 20.0) ap_steer(c, lean, 0.0, k);
        if ((c->grounded && c->restFrames >= 30) || w->time - la->tTouch > SETTLE) {
            if (!upright) ap_abort(ap, "TIPPED OVER");
            else if (c->grounded) ap_set_phase(ap, w, AP_DONE);
            else ap_abort(ap, "COULD NOT SETTLE");
        }
        break;
    }
    }
}
