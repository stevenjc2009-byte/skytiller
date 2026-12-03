// dockap_norcs.c - the docking autopilot's near part for a craft without working thrusters: the
// wheels turn it, short bursts of the main engine push it, and it coasts in between.
//   STOP  kill the drift next to B.
//   MOVE  one push, a coast to a waiting point in front of B's port, then STOP.
//   SHOT  one push aimed so that A's port meets B's port at a chosen moment (both orbits and B's
//         turning are predicted), then turn to face the port and coast in. Small course
//         corrections on the way while there is time to turn and back; a miss flies past and
//         starts again.
#include <math.h>
#include <stdio.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "dock.h"
#include "res_int.h"

enum { NR_IDLE = 0, NR_STOP, NR_MOVE, NR_SHOT };

#define NEAR_IN 600.0      // m and
#define NEAR_V 4.0         // m/s to B: this mode takes over from the far servo
#define NEAR_OUT 2500.0    // m: given back past this
#define STAND 24.0         // m between the hulls at the waiting point
#define FAST_SPIN 0.004    // rad/s: B's port comes round often enough to wait for it
#define VC_WANT 0.45       // m/s closing speed wanted at the port
#define VC_MIN 0.20
#define VC_MAX 0.75
#define SLOPE 0.32         // sideways / closing speed at the port at most
#define NGRID 60           // arrival times looked at
#define GSLICE 6           // of those a frame
#define TGRID0 35.0        // s: first arrival time, the last is TGRID0 + TGRID
#define TGRID 200.0
#define MISS 0.10          // m: predicted miss worth a correction burn
#define GAP 0.15           // m between the port faces aimed for
#define GIVE_UP 10800.0    // s beside B without docking

// A and B as the shot sees them.
typedef struct {
    Vec2d r, v, dr, dv;     // B about the planet; A's centre of mass from B's
    double gm, wB, rot0;    // B's turn rate; A's rotation when its port faces B's port now
    Vec2d offB, u, offA;    // B's port from B's centre, its outward normal, A's port (A at rot0)
} Pair;

static Vec2d acc(Vec2d r, double gm) {
    double R2 = v2d_len2(r);
    return v2d_scale(r, -gm / (R2 * sqrt(R2)));
}

// A's place and speed from B after T s of coasting (4th order steps, both bodies).
static void coast_to(const Pair *p, Vec2d dv0, double T, Vec2d *dr, Vec2d *dv) {
    Vec2d r = p->r, v = p->v, d = p->dr, e = dv0;
    int i, j, n = 6 + (int)(T / 12.0);
    double h = T / (double)n;
    for (i = 0; i < n; i++) {
        Vec2d kr[4], kv[4], kd[4], ke[4], R = r, V = v, D = d, E = e;
        for (j = 0; j < 4; j++) {
            Vec2d aB = acc(R, p->gm);
            kr[j] = V;
            kv[j] = aB;
            kd[j] = E;
            ke[j] = v2d_sub(acc(v2d_add(R, D), p->gm), aB);
            if (j < 3) {
                double s = j == 2 ? h : 0.5 * h;
                R = v2d_add(r, v2d_scale(kr[j], s));
                V = v2d_add(v, v2d_scale(kv[j], s));
                D = v2d_add(d, v2d_scale(kd[j], s));
                E = v2d_add(e, v2d_scale(ke[j], s));
            }
        }
#define RK(y, kk) y = v2d_add(y, v2d_scale(v2d_add(v2d_add(kk[0], kk[3]), v2d_scale(v2d_add(kk[1], kk[2]), 2.0)), h / 6.0))
        RK(r, kr); RK(v, kv); RK(d, kd); RK(e, ke);
#undef RK
    }
    *dr = d;
    *dv = e;
}

// Velocity change that brings A to `want` (from B) in T s. vEnd: speed from B on arrival.
static Vec2d aim(const Pair *p, Vec2d want, double T, Vec2d *vEnd) {
    Vec2d d0, dx, dy, e0, ex, ey, m, dv;
    double det;
    coast_to(p, p->dv, T, &d0, &e0);
    coast_to(p, v2d_add(p->dv, v2d(1.0, 0.0)), T, &dx, &ex);
    coast_to(p, v2d_add(p->dv, v2d(0.0, 1.0)), T, &dy, &ey);
    m = v2d_sub(want, d0);
    dx = v2d_sub(dx, d0); dy = v2d_sub(dy, d0);
    ex = v2d_sub(ex, e0); ey = v2d_sub(ey, e0);
    det = v2d_cross(dx, dy);
    if (fabs(det) < 1e-9) det = 1e-9;
    dv = v2d((m.x * dy.y - m.y * dy.x) / det, (dx.x * m.y - dx.y * m.x) / det);
    *vEnd = v2d_add(e0, v2d_add(v2d_scale(ex, dv.x), v2d_scale(ey, dv.y)));
    return dv;
}

// Where A must be (from B) when the ports meet T s from now, B's port normal then in *u.
static Vec2d meet_point(const Pair *p, double T, Vec2d *u) {
    double a = p->wB * T;
    *u = v2d_rot(p->u, a);
    return v2d_sub(v2d_add(v2d_rot(p->offB, a), v2d_scale(*u, GAP)), v2d_rot(p->offA, a));
}

// Is meeting T s from now a good approach? Returns the cost (>= 1e9: no).
static double shot_cost(const Pair *p, double T) {
    Vec2d u, W = meet_point(p, T, &u), vE, vp;
    double vc, vs, dv = v2d_len(aim(p, W, T, &vE));
    vp = v2d_add(vE, v2d_scale(v2d_perp(v2d_sub(v2d_rot(p->offA, p->wB * T), v2d_rot(p->offB, p->wB * T))), p->wB));
    vc = -v2d_dot(vE, u);
    vs = fabs(v2d_dot(vE, v2d_perp(u)));
    if (vc < VC_MIN || vc > VC_MAX || vs > SLOPE * vc || v2d_len(vp) > 0.9) return 1e9;
    return dv + fabs(vc - VC_WANT) + 0.5 * vs + 0.0005 * T;
}

// Turn along d, then burn until the push asked for is done. 1 = finished.
static int push(Autopilot *ap, const World *w, const Craft *c, Vec2d d, ApControl *k) {
    DockAp *ds = &ap->dk;
    double along;
    if (ds->nrBurn == 0) {
        ds->nrBurn = 1;
        ds->nrDir = v2d_norm(d);
    }
    if (ds->nrBurn == 1) ds->nrDir = v2d_norm(d);
    along = v2d_dot(d, ds->nrDir);
    ap_steer(c, ap_heading_of(ds->nrDir), 0.0, k);
    if (ds->nrBurn == 1) {
        if (ap_off(c, ds->nrDir) < 0.02 && fabs((double)c->angv) < 0.01) ds->nrBurn = 2;
        return 0;
    }
    if (along <= 0.0004) {
        ds->nrBurn = 0;
        return 1;
    }
    if (ap_off(c, ds->nrDir) < 0.06) k->throttle = (float)ap_throttle_for(c, along, w->time - ap->tLast);
    return 0;
}

static void set_mode(DockAp *ds, int mode, double tArr) {
    ds->nrMode = mode;
    ds->nrArr = tArr;
    ds->nrBurn = mode == NR_IDLE ? 0 : 1;
    ds->nrGrid = 0;
}

int ap_dock_norcs(Autopilot *ap, const World *w, const Craft *c, const Craft *b, double dt, ApControl *k) {
    DockAp *ds = &ap->dk;
    Vec2f ta, na, tb, nb;
    Pair p;
    Vec2d rc, vc, u, W, vE, d, rel, G;
    double dB, vrel, Rc, rotT, turn = 0.7 * ap_flip_time(c) + 2.0, Tg = ds->nrArr - w->time, e, xs, wB;
    int detour = 0, facing = 1;
    char dd[16];
    dB = v2d_len(v2d_sub(c->pos, b->pos));
    rel = v2d_sub(c->vel, b->vel);
    vrel = v2d_len(rel);
    if (!ds->nr) {
        if (dB > NEAR_IN || vrel > NEAR_V) return 0;
        ds->nr = 1;
        ds->tClose = w->time;
        set_mode(ds, NR_STOP, 0.0);
    }
    if (dB > NEAR_OUT) { ds->nr = 0; return 0; }
    if (w->time - ds->tClose > GIVE_UP) { ap_abort(ap, "COULD NOT LINE UP"); return 1; }
    if (!dock_face(b, ds->pb, &tb, &nb) || !dock_face(c, ds->pa, &ta, &na)) {
        if (!dockap_pick_ports(c, b, &ds->pa, &ds->pb) || !dock_face(b, ds->pb, &tb, &nb) || !dock_face(c, ds->pa, &ta, &na)) {
            ap_abort(ap, "NO PORT THAT FITS");
            return 1;
        }
    }
    k->rcs = 3;
    wB = (double)b->angv;
    ap_rel(w, b, &p.r, &p.v);
    ap_rel(w, c, &rc, &vc);
    p.dr = v2d_sub(rc, p.r);
    p.dv = v2d_sub(vc, p.v);
    p.gm = g_bodies[c->soi].gm;
    p.wB = wB;
    u = p.u = v2d_rot(v2d((double)nb.x, (double)nb.y), b->rot);
    p.offB = v2d_sub(craft_local_to_world(b, tb), b->pos);
    rotT = p.rot0 = atan2(-u.y, -u.x) - atan2((double)na.y, (double)na.x);
    p.offA = v2d_rot(v2d_sub(craft_local_to_world(c, ta), c->pos), rotT - c->rot);
    Rc = (double)(c->halfExtent + b->halfExtent) + 8.0;
    xs = Rc + STAND;
    dockap_fmt_dist(dd, (int)sizeof dd, dB);
    snprintf(k->status, sizeof k->status, "CLOSING IN %s", dd);

    switch (ds->nrMode) {
    case NR_STOP:
        if (vrel < 0.03 || push(ap, w, c, v2d_scale(rel, -1.0), k)) {
            if (vrel < 0.1) set_mode(ds, NR_IDLE, 0.0);
            break;
        }
        facing = 0;
        break;
    case NR_MOVE:
        if (Tg < turn + 3.0) { set_mode(ds, NR_STOP, 0.0); break; }
        d = aim(&p, ds->nrTo, Tg, &vE);
        if (ds->nrBurn) {
            facing = 0;
            push(ap, w, c, d, k);
        } else if (Tg > 2.0 * turn + 20.0 && v2d_len(d) * Tg > 6.0 + 0.1 * v2d_len(v2d_sub(p.dr, ds->nrTo))) {
            ds->nrBurn = 1;
        } else {
            k->warp = ap_warp_for(dt, Tg - turn - 3.0, 0);
        }
        break;
    case NR_SHOT:
        if (Tg < -4.0) { set_mode(ds, NR_STOP, 0.0); break; }   // missed
        if (Tg < 1.0) { snprintf(k->status, sizeof k->status, "DOCKING"); break; }
        W = meet_point(&p, Tg, &d);
        d = aim(&p, W, Tg, &vE);
        snprintf(k->status, sizeof k->status, "DOCKING %.1f M/S", v2d_len(rel));
        if (ds->nrBurn) {
            if (Tg < turn + 4.0 || (dB < Rc - 4.0 && ds->nrBurn == 1)) { ds->nrBurn = 0; break; }   // no time left: face the port
            facing = 0;
            push(ap, w, c, d, k);
            break;
        }
        if (v2d_len(d) * Tg > MISS && Tg > 2.0 * turn + 4.0 && dB > Rc) {   // room for another correction
            ds->nrBurn = 1;
            facing = 0;
            push(ap, w, c, d, k);
            break;
        }
        if (Tg > 40.0 && dB > Rc + 4.0) k->warp = ap_warp_for(dt, Tg - 40.0, 0);
        break;
    default:
        snprintf(k->status, sizeof k->status, "LINING UP PORTS");
        if (vrel > 0.5) { set_mode(ds, NR_STOP, 0.0); break; }
        // waiting point: on the port's line (where it will be), or anywhere round a fast tumbler
        if (fabs(wB) > FAST_SPIN) {
            G = v2d_add(b->pos, v2d_scale(v2d_norm(p.dr), xs + 6.0));
        } else {
            W = v2d_rot(v2d_sub(v2d_add(p.offB, v2d_scale(u, xs)), p.offA), wB * 150.0);
            G = dockap_goal_point(b, c->pos, v2d_add(b->pos, W), Rc, &detour);
        }
        e = v2d_len(v2d_sub(G, c->pos));
        if (!detour && e < 0.5 * xs) {   // in place: look for a good moment to go in
            double cost, T;
            int i;
            if (ds->nrGrid == 0) ds->nrCost = 1e9;
            for (i = 0; i < GSLICE && ds->nrGrid < NGRID; i++, ds->nrGrid++) {
                T = TGRID0 + turn + TGRID * (double)ds->nrGrid / (double)(NGRID - 1);
                cost = shot_cost(&p, T);
                if (cost < ds->nrCost) { ds->nrCost = cost; ds->nrBestT = w->time + T; }
            }
            if (ds->nrGrid >= NGRID) {
                if (ds->nrCost < 1e9) { set_mode(ds, NR_SHOT, ds->nrBestT); break; }
                ds->nrGrid = 0;
                if (e < 14.0) break;   // wait for the port to come round
            } else if (e < 0.35 * xs) break;
        }
        {
            double v = clampd(0.012 * e, 0.4, 4.0), T = fmax(e / v, 2.0 * turn + 20.0);
            ds->nrTo = v2d_sub(G, b->pos);
            set_mode(ds, NR_MOVE, w->time + T);
        }
        break;
    }
    if (facing) ap_steer_w(c, rotT, wB, 0.0, k);
    return 1;
}
