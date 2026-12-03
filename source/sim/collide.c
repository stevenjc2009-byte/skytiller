// collide.c - part corners / leg feet against the terrain of the SOI body.
// Each point uses its own effective mass m_eff = 1/(1/m + (r x n)^2 / I) so every
// contact has the same natural frequency (stable for small and big crafts alike).
#include <math.h>
#include "collide.h"
#include "bodies.h"
#include "terrain.h"
#include "simint.h"

#define HARD_W 30.0      // rad/s natural frequency of a hard contact point
#define HARD_ZETA 0.5
#define FOOT_W 45.0      // stiff feet: at rest they sink < 2 cm on every body (W=10 sank 10 cm on Earth)
#define FOOT_ZETA 2.0    // overdamped: legs soak up a touchdown without hopping
#define FRIC_RATE 100.0  // 1/s viscous friction rate (capped by mu * Fn)
#define FRIC_MU 0.8
#define BREAK_FLAT 0.3   // m: a corner this close to the ground strikes together with the touching one
#define CRASH_TANG 0.25  // a skid along the ground counts this much of its speed as impact

double collide_rest_sink(int npoints) {
    if (npoints < 1) npoints = 1;
    return 9.81 / ((double)npoints * HARD_W * HARD_W);
}

double collide_altitude(int body, Vec2d r) {
    double ang = atan2(r.y, r.x);
    return v2d_len(r) - (g_bodies[body].radius + terrain_surface(body, ang));
}

typedef struct {
    World *w;
    int ci;
    Craft *c;
    int body;
    Vec2d r, v;
    double cs, sn, angv, gRef; // gRef: ground radius under the com
    int checkImpacts;
    ContactOut *out;
} CCtx;

// Ground penetration (m) of craft point lp, its arm d from the com, place q and the ground normal n.
static double point_pen(const CCtx *x, Vec2f lp, Vec2d *d, Vec2d *q, Vec2d *n) {
    double lx = (double)lp.x - (double)x->c->com.x, ly = (double)lp.y - (double)x->c->com.y, R, G, slope;
    Vec2d e, t;
    *d = v2d(lx * x->cs - ly * x->sn, lx * x->sn + ly * x->cs);
    *q = v2d_add(x->r, *d);
    R = v2d_len(*q);
    e = v2d_scale(*q, 1.0 / R);
    t = v2d_perp(e);
    *n = e;
    if (R - x->gRef > fabs(v2d_dot(*d, t)) + 1.0) return -1e9; // cannot reach the ground
    G = g_bodies[x->body].radius + terrain_height_slope(x->body, atan2(q->y, q->x), &slope);
    *n = v2d_norm(v2d_sub(e, v2d_scale(t, slope / G)));
    return G - R;
}

// The spot where part p, broken at corner lp, struck: the middle of its side when the corner next
// to it is as low (else a flat hit would spin the craft).
static Vec2f strike_point(const CCtx *x, const Part *p, Vec2f lp) {
    float cx, cy, w, h;
    Vec2f m = lp;
    double best = -BREAK_FLAT;
    int k;
    part_rect(p, &cx, &cy, &w, &h);
    for (k = 0; k < 4; k++) {
        Vec2f o = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * w, cy + ((k & 2) ? 0.5f : -0.5f) * h);
        Vec2d d, q, n;
        double pen;
        if (fabsf(o.x - lp.x) + fabsf(o.y - lp.y) < 1e-3f) continue;
        pen = point_pen(x, o, &d, &q, &n);
        if (pen > best) { best = pen; m = o; }
    }
    return v2f(0.5f * (lp.x + m.x), 0.5f * (lp.y + m.y));
}

// A part that broke on a hit of speed vin took the energy of a hit at its tolerance (vin^2 - tol^2
// is left), so a crash eats a craft from the bottom up instead of all at once.
static void break_impulse(CCtx *x, Vec2d d, Vec2d n, double vin, double vt, double tol) {
    Vec2d s = v2d_perp(n), J;
    double left = vin > tol ? sqrt(vin * vin - tol * tol) : 0.0, im = 1.0 / (double)x->c->mass;
    double ii = 1.0 / (double)x->c->inertia, rn = v2d_cross(d, n), rt = v2d_cross(d, s);
    double jn = (vin - left) / (im + rn * rn * ii);
    double jt = clampd(-vt / (im + rt * rt * ii), -FRIC_MU * jn, FRIC_MU * jn);
    J = v2d_add(v2d_scale(n, jn), v2d_scale(s, jt));
    x->out->imp = v2d_add(x->out->imp, J);
    x->out->impT += v2d_cross(d, J);
}

// One contact point. Returns 1 if the part was destroyed by impact.
static int contact_point(CCtx *x, int pi, Vec2f lp, int foot) {
    Part *p = &x->c->parts[pi];
    Vec2d d, q, n, vp, f;
    double pen = point_pen(x, lp, &d, &q, &n), vn, vt, rn, meff, W, Z, fn, ft, flim, vin, tol, s;
    if (pen <= 0.0) return 0;
    vp = v2d(x->v.x - x->angv * d.y, x->v.y + x->angv * d.x);
    vn = v2d_dot(vp, n);
    vt = v2d_dot(vp, v2d_perp(n));
    vin = vn < 0.0 ? -vn : 0.0;
    tol = (double)g_parts[p->def].crashTol;
    if (x->checkImpacts && vin * vin + CRASH_TANG * CRASH_TANG * vt * vt > tol * tol) {
        p->state |= PS_DESTROYED;
        x->c->needSplit = 1;
        world_push_event(x->w, EV_EXPLODE, v2d_add(body_pos(x->body, x->w->time), q), x->c->vel,
                         part_w(p) > part_h(p) ? part_w(p) : part_h(p),
                         x->ci, p->def);
        if (!foot) point_pen(x, strike_point(x, p, lp), &d, &q, &vp);
        break_impulse(x, d, n, vin, vt, tol);
        return 1;
    }
    rn = v2d_cross(d, n);
    meff = 1.0 / (1.0 / (double)x->c->mass + rn * rn / (double)x->c->inertia);
    W = foot ? FOOT_W : HARD_W;
    Z = foot ? FOOT_ZETA : HARD_ZETA;
    fn = meff * (W * W * pen - 2.0 * Z * W * vn);
    if (fn < 0.0) fn = 0.0;
    flim = FRIC_MU * fn;
    if (x->c->kind == CRAFT_ASTRONAUT && x->c->evaWalkDir != 0) flim = 0.0;
    {   // friction acts along the tangent: its own effective mass (lever differs from the normal's)
        double rt = v2d_cross(d, v2d_perp(n));
        double mt = 1.0 / (1.0 / (double)x->c->mass + rt * rt / (double)x->c->inertia);
        ft = clampd(-mt * FRIC_RATE * vt, -flim, flim);
    }
    f = v2d_add(v2d_scale(n, fn), v2d_scale(v2d_perp(n), ft));
    x->out->force = v2d_add(x->out->force, f);
    x->out->torque += v2d_cross(d, f);
    x->out->contacts++;
    if (!foot) x->out->hard++;
    s = v2d_cross(v2d_norm(q), d);
    if (s < x->out->lo) x->out->lo = s;
    if (s > x->out->hi) x->out->hi = s;
    x->out->nsum = v2d_add(x->out->nsum, n);
    return 0;
}

void collide_contacts(World *w, int ci, Vec2d r, Vec2d v, double rot, double angv,
                      int checkImpacts, double gRef, ContactOut *out) {
    CCtx x;
    Craft *c = &w->crafts[ci];
    int i, k;
    out->force = v2d(0.0, 0.0);
    out->torque = 0.0;
    out->contacts = 0;
    out->nsum = v2d(0.0, 0.0);
    out->wet = 0;
    out->hard = 0;
    out->lo = 1e9;
    out->hi = -1e9;
    out->imp = v2d(0.0, 0.0);
    out->impT = 0.0;
    if (c->mass <= 0.0f || !g_bodies[c->soi].hasSurface) return;
    x.w = w;
    x.ci = ci;
    x.c = c;
    x.body = c->soi;
    x.r = r;
    x.v = v;
    x.cs = cos(rot);
    x.sn = sin(rot);
    x.angv = angv;
    x.gRef = gRef;
    x.checkImpacts = checkImpacts;
    x.out = out;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        float cx, cy, pw, ph;
        if (!part_alive(p)) continue;
        part_rect(p, &cx, &cy, &pw, &ph);
        for (k = 0; k < 4; k++) {
            Vec2f lp = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * pw, cy + ((k & 2) ? 0.5f : -0.5f) * ph);
            if (contact_point(&x, i, lp, 0)) break;
        }
        if (!part_alive(p)) continue;
        if (g_parts[p->def].kind == PK_LEGS && p->anim > 0.01f) contact_point(&x, i, part_leg_foot(p), 1);
    }
    {   // parts that broke together never push the craft back up
        double k = v2d_len(out->imp), lim = (double)c->mass * v2d_len(v);
        if (k > lim) {
            out->imp = v2d_scale(out->imp, lim / k);
            out->impT *= lim / k;
        }
    }
    collide_water(w, ci, r, v, rot, angv, checkImpacts, out);
}
