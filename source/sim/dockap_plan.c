// dockap_plan.c - the docking autopilot's far rendezvous: a grid search over (wait, transfer
// time) with the Lambert solver for the cheapest transfer from A's orbit to a standoff point
// ds->xh in front of B's docking port, one slice of the grid a frame.
#include <math.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "dock.h"
#include "lambert.h"

#define NW 24
#define NT 32
#define NREF 8
#define SLICE 16       // Lambert solves a frame (about 8 ms on the 3DS)
#define WMIN 90.0      // s: least wait before the first burn (time to turn)
#define NBLOCK 24       // orbits of waiting looked through: the next one only when the one before had no transfer
#define TIME_COST 0.004   // m/s of delta-v a plan is charged per second it takes

typedef struct {
    Orbit oa, ob;
    Vec2d offB, uB;   // B's port centre from B's centre of mass (world), outward normal
    double xh;
} Leg;

static int leg_init(const Autopilot *ap, const World *w, const Craft *c, const Craft *b, Leg *g) {
    Vec2f tb, nb;
    if (!ap_orbit(w, c, &g->oa) || !ap_orbit(w, b, &g->ob)) return 0;
    if (!dock_face(b, ap->dk.pb, &tb, &nb)) return 0;
    g->offB = v2d_sub(craft_local_to_world(b, tb), b->pos);
    g->uB = v2d_rot(v2d((double)nb.x, (double)nb.y), b->rot);
    g->xh = ap->dk.xh;
    return 1;
}

// Cost of leaving at time t0 and arriving T s later at B's standoff point; 0 = no such transfer.
static int leg_eval(const Leg *g, double t0, double T, double dvLimit, double *cost, Vec2d *dv1, Vec2d *dv2) {
    Vec2d rA, vA, rB, vB, S, v1, v2, a, b;
    double eps, h, e, rp, gm = g->oa.gm;
    orbit_state_at(&g->oa, t0, &rA, &vA);
    orbit_state_at(&g->ob, t0 + T, &rB, &vB);
    S = v2d_add(v2d_add(rB, g->offB), v2d_scale(g->uB, g->xh));
    if (!lambert2d(gm, rA, S, T, g->oa.dir, &v1, &v2)) return 0;
    a = v2d_sub(v1, vA);
    b = v2d_sub(vB, v2);
    eps = 0.5 * v2d_dot(v1, v1) - gm / v2d_len(rA);
    h = v2d_cross(rA, v1);
    if (eps >= 0.0) return 0;
    e = sqrt(fmax(0.0, 1.0 + 2.0 * eps * h * h / (gm * gm)));
    rp = h * h / gm / (1.0 + e);
    if (rp < transfer_safe_radius(g->oa.body)) return 0;
    if (v2d_len(a) + v2d_len(b) > dvLimit) return 0;
    *cost = v2d_len(a) + v2d_len(b);
    *dv1 = a;
    *dv2 = b;
    return 1;
}

int dockap_solve_leg(const Autopilot *ap, const World *w, const Craft *c, const Craft *b, double lead, double T, Vec2d *dv1, Vec2d *dv2) {
    Leg g;
    double cost;
    if (!leg_init(ap, w, c, b, &g) || T < 30.0) return 0;
    return leg_eval(&g, w->time + lead, T, 1e30, &cost, dv1, dv2);
}

int dockap_plan_step(Autopilot *ap, const World *w, const Craft *c, const Craft *b) {
    DockAp *ds = &ap->dk;
    Leg g;
    double pa, pb, wSpan, w0, tMin, tMax, dvLimit;
    int n, N1 = NW * NT, N2 = NREF * NREF;
    if (!leg_init(ap, w, c, b, &g)) { ds->bestCost = 1e30; ds->block = 0; return 1; }
    pa = g.oa.period;
    pb = g.ob.period;
    wSpan = pa;
    w0 = WMIN + (double)ds->block * pa;
    tMin = 0.1 * fmin(pa, pb);
    tMax = 1.15 * fmax(pa, pb);
    dvLimit = 0.8 * transfer_dv_have(c);
    if (ds->gi == 0) ds->bestCost = 1e30;
    for (n = 0; n < SLICE && ds->gi < N1 + N2; n++, ds->gi++) {
        double W, T, cost;
        Vec2d d1, d2;
        if (ds->gi == N1) { ds->refW = ds->bestW; ds->refT = ds->bestT; }
        if (ds->gi < N1) {
            W = w0 + wSpan * (double)(ds->gi / NT) / (double)(NW - 1);
            T = tMin + (tMax - tMin) * (double)(ds->gi % NT) / (double)(NT - 1);
        } else {
            int k = ds->gi - N1;
            W = ds->refW + wSpan / (double)(NW - 1) * ((double)(k / NREF) - 3.5) / 3.5;
            T = ds->refT + (tMax - tMin) / (double)(NT - 1) * ((double)(k % NREF) - 3.5) / 3.5;
            if (W < WMIN || T < tMin) continue;
        }
        if (!leg_eval(&g, w->time + W, T, dvLimit, &cost, &d1, &d2)) continue;
        cost += TIME_COST * (W + T);
        if (cost < ds->bestCost) {
            ds->bestCost = cost;
            ds->bestW = W;
            ds->bestT = T;
            ds->bestDv = d1;
            ds->bestArr = v2d_len(d2);
        }
    }
    if (ds->gi < N1 + N2) return 0;
    if (ds->bestCost < 1e29 || ds->block + 1 >= NBLOCK ||
        w->time - ds->tStart + w0 + 2.0 * wSpan + tMax > DOCK_MAX_RUN) { ds->block = 0; return 1; }
    ds->block++;   // nothing in this orbit: look through the next one
    ds->gi = 0;
    return 0;
}
