// dockap_close.c - the docking autopilot's near part: a velocity servo in B's port frame.
//   o = (A's port) - (B's port); x along B's port normal u (out of B), y along s = perp(u).
//   Far from the axis: fly to a standoff point in front of the port (round B's hull if the
//   straight way is blocked). Inside the funnel: close along the axis at a speed that grows
//   with the distance, correct sideways, and hold off while the ports are not lined up.
//   Engine pushes while the wanted acceleration is large and B is far; RCS translates close in.
#include <math.h>
#include <stdio.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "dock.h"
#include "res_int.h"
#include "resources.h"

#define RCS_FAR 160.0      // m: RCS only inside this range
#define V_MIN 0.25         // m/s closing speed at the port
#define V_MAX 6.0
#define LAT_MAX 0.8        // m/s sideways correction at most
#define CORR_IN 1.25       // funnel: entered within this many standoff distances of the port,
#define CORR_OUT 1.7       // given up past this many (a tumbling port's axis sweeps too fast there)
#define ALIGN_RAD 0.10     // rad of port misalignment tolerated while closing (about 6 deg)

static Vec2d grav(const World *w, Vec2d pos, int soi) {
    Vec2d r = v2d_sub(pos, body_pos(soi, w->time));
    double R = v2d_len(r);
    return v2d_scale(r, -g_bodies[soi].gm / (R * R * R));
}

static double rcs_min(const Craft *c) {
    double m = res_rcs_accel(c, v2d(1.0, 0.0)), a;
    a = res_rcs_accel(c, v2d(-1.0, 0.0)); if (a < m) m = a;
    a = res_rcs_accel(c, v2d(0.0, 1.0)); if (a < m) m = a;
    a = res_rcs_accel(c, v2d(0.0, -1.0)); if (a < m) m = a;
    return m > 0.02 ? m : 0.02;
}

// Fastest speed e metres from the goal (dB from B): the engine has to turn round and brake far
// out, and leave no more than RCS alone can stop from RCS_FAR in.
static double approach_speed(double e, double dB, double aEng, double aRcs, double flip) {
    double dR = dB > RCS_FAR ? fmin(dB - RCS_FAR, e) : 0.0, a = 0.45 * aEng, v;
    double vR = sqrt(0.9 * aRcs * fmax(e - dR, 10.0));
    v = sqrt(flip * flip * a * a + vR * vR + 2.0 * a * dR) - flip * a;
    return v > vR ? v : vR;
}

// Where to fly while not in the funnel: the standoff point, or a waypoint round B's hull.
Vec2d dockap_goal_point(const Craft *b, Vec2d pa, Vec2d W, double Rc, int *detour) {
    Vec2d d = v2d_sub(W, pa), cl, n;
    double dd = v2d_len2(d), t, dist, dB = v2d_len(v2d_sub(pa, b->pos));
    *detour = 0;
    if (dB < 1.15 * Rc) {   // inside the keep-out circle: leave it radially first
        n = dB > 1.0 ? v2d_scale(v2d_sub(pa, b->pos), 1.0 / dB) : v2d(0.0, 1.0);
        *detour = 1;
        return v2d_add(b->pos, v2d_scale(n, 1.4 * Rc));
    }
    if (dd < 1.0) return W;
    t = clampd(v2d_dot(v2d_sub(b->pos, pa), d) / dd, 0.0, 1.0);
    cl = v2d_add(pa, v2d_scale(d, t));
    dist = v2d_len(v2d_sub(cl, b->pos));
    if (dist >= Rc || v2d_len(v2d_sub(W, b->pos)) < Rc) return W;
    n = dist > 1.0 ? v2d_scale(v2d_sub(cl, b->pos), 1.0 / dist) : v2d_perp(v2d_norm(d));
    *detour = 1;
    return v2d_add(b->pos, v2d_scale(n, 1.4 * Rc));
}

void ap_dock_close(Autopilot *ap, const World *w, const Craft *c, const Craft *b, double dt, ApControl *k) {
    DockAp *ds = &ap->dk;
    Vec2f ta, na, tb, nb;
    Vec2d u, s, PA, PB, vPA, vPB, o, vo, offT, vT, vF, accT, aFF = v2d(0.0, 0.0), gA, aT, vcmd, W, G, loc, ex;
    double x, y, vx, vy, tol, q, vc, vlat, dB, aEng, aRcs, aAx, tau, Rc, rotT, off, wB, vmax, e, vcl, flip;
    int detour = 0, engine;
    char dd[16];
    if (!dockap_rcs_ok(c)) ds->noRcs = 1;
    if (ds->noRcs) {
        const char *why = dockap_why_norcs(c);
        if (why) { ap_abort(ap, why); return; }
        if (ap_dock_norcs(ap, w, c, b, dt, k)) return;
    }
    if (!dock_face(b, ds->pb, &tb, &nb) || !dock_face(c, ds->pa, &ta, &na)) {
        if (!dockap_pick_ports(c, b, &ds->pa, &ds->pb) || !dock_face(b, ds->pb, &tb, &nb) || !dock_face(c, ds->pa, &ta, &na)) {
            ap_abort(ap, "NO PORT THAT FITS");
            return;
        }
    }
    u = v2d_rot(v2d((double)nb.x, (double)nb.y), b->rot);
    s = v2d_perp(u);
    PB = craft_local_to_world(b, tb);
    PA = craft_local_to_world(c, ta);
    vPB = craft_point_vel(b, tb);
    vPA = craft_point_vel(c, ta);
    o = v2d_sub(PA, PB);
    vo = v2d_sub(vPA, vPB);
    x = v2d_dot(o, u);
    y = v2d_dot(o, s);
    vx = v2d_dot(vo, u);
    vy = v2d_dot(vo, s);
    dB = v2d_len(v2d_sub(c->pos, b->pos));
    aEng = ap_accel(c);
    aRcs = rcs_min(c);
    Rc = (double)(c->halfExtent + b->halfExtent) + 15.0;
    // attitude: A's port normal opposite B's port normal, turning with B
    rotT = atan2(-u.y, -u.x) - atan2((double)na.y, (double)na.x);
    wB = b->angv;
    off = fabs(wrap_angle(rotT - c->rot));
    tol = 0.2 + 0.12 * fmax(x, 0.0);
    q = fabs(y) / tol;
    if (!ds->noRcs && !ds->corr && x > 5.0 && x < CORR_IN * ds->xh && q < 1.0 && fabs(vy) < 1.0 + 0.05 * x) ds->corr = 1;
    if (ds->corr && (ds->noRcs || x < -0.6 || x > CORR_OUT * ds->xh)) ds->corr = 0;
    offT = v2d_sub(PB, b->pos);
    accT = v2d_sub(grav(w, b->pos, c->soi), v2d_scale(offT, wB * wB));
    gA = grav(w, c->pos, c->soi);
    engine = dB > RCS_FAR || ds->noRcs;
    aAx = engine ? aEng : aRcs;
    if (aAx < 0.02) aAx = 0.02;
    tau = dB > 100.0 ? 6.0 : 3.0;

    if (ds->corr) {   // funnel: close along the axis, correct sideways
        vc = clampd(V_MIN + 0.05 * fmax(x, 0.0), V_MIN, V_MAX);
        vc = fmin(vc, sqrt(0.5 * aAx * fmax(x, 0.0)) + V_MIN);
        if (q > 1.0) vc *= fmax(0.0, 2.0 - q);
        if (off > ALIGN_RAD && x < 40.0) vc = 0.0;
        if (x < 3.0 && (off > 0.07 || q > 1.5)) vc = 0.0;
        vlat = -clampd(0.25 * y, -LAT_MAX, LAT_MAX);
        vcmd = v2d_add(v2d_scale(u, -vc), v2d_scale(s, vlat + wB * x));
        if (x < 3.0 && q > 2.5) vcmd = v2d_add(v2d_scale(u, 0.4), v2d_scale(s, vlat + wB * x));
        if (vc <= 0.0 || off > ALIGN_RAD) snprintf(k->status, sizeof k->status, "LINING UP PORTS");
        else if (x < 20.0) snprintf(k->status, sizeof k->status, "DOCKING %.1f M/S", -vx);
        else { dockap_fmt_dist(dd, (int)sizeof dd, x); snprintf(k->status, sizeof k->status, "CLOSING IN %s", dd); }
        vT = v2d_add(vPB, vcmd);
    } else {   // fly to the standoff point in front of the port
        W = v2d_add(PB, v2d_scale(u, ds->xh));
        G = dockap_goal_point(b, PA, W, Rc, &detour);
        ex = v2d_sub(G, PA);
        e = v2d_len(ex);
        flip = ap_flip_time(c);
        vmax = fmin(50.0, fmin(0.12 * e, approach_speed(e, dB, aEng, aRcs, flip)));
        vcmd = e > 1e-3 ? v2d_scale(ex, vmax / e) : v2d(0.0, 0.0);
        vF = detour ? b->vel : v2d_add(vPB, v2d_scale(s, wB * ds->xh));
        vT = v2d_add(vF, vcmd);
        vcl = e > 1e-3 ? v2d_dot(v2d_sub(vPA, vF), ex) / e : 0.0;
        if (vcl > 0.9 * vmax) {   // on the braking curve: brake as hard as the curve asks, not after the error grows
            double g = approach_speed(e + 1.0, dB + 1.0, aEng, aRcs, flip) - approach_speed(e, dB, aEng, aRcs, flip);
            aFF = v2d_scale(ex, -fmin(vcl * fmin(g, 0.12), 0.8 * fmax(aEng, aRcs)) / e);
        }
        dockap_fmt_dist(dd, (int)sizeof dd, dB);
        snprintf(k->status, sizeof k->status, "CLOSING IN %s", dd);
    }
    aT = v2d_add(v2d_add(v2d_scale(v2d_sub(vT, vPA), 1.0 / tau), aFF), v2d_sub(accT, gA));
    // too fast for the RCS to stop in time: the engine brakes, even near B
    if (!ds->corr && !engine && dB > 0.6 * RCS_FAR && v2d_len(v2d_sub(vT, vPA)) > 4.0 + 8.0 * aRcs) engine = 1;
    // execute
    ds->eng = engine && v2d_len(aT) > 1.2 * aRcs;
    if (ds->eng) {   // main engine: nose along the push, thrust once it points
        double th = 0.0;
        ap_steer(c, ap_heading_of(aT), 1.0, k);
        if (ap_off(c, aT) < ALIGN_RAD) th = fmin(1.0, v2d_len(aT) / (aEng > 0.01 ? aEng : 0.01));
        k->throttle = (float)th;
        k->rcs = 3;
    } else {
        double rx, ry, m;
        loc = v2d_rot(aT, -c->rot);
        rx = loc.x / (res_rcs_accel(c, v2d(loc.x >= 0.0 ? 1.0 : -1.0, 0.0)) + 1e-6);
        ry = loc.y / (res_rcs_accel(c, v2d(0.0, loc.y >= 0.0 ? 1.0 : -1.0)) + 1e-6);
        m = fmax(fabs(rx), fabs(ry));
        if (m > 1.0) { rx /= m; ry /= m; }
        ap_steer_w(c, rotT, wB, 0.0, k);
        k->rcs = ds->noRcs ? 3 : 1;
        k->rcsX = (float)rx;
        k->rcsY = (float)ry;
        k->throttle = 0.0f;
    }
}
