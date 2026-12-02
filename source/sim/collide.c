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

// One contact point. Returns 1 if the part was destroyed by impact.
static int contact_point(CCtx *x, int pi, Vec2f lp, int foot) {
    const Body *b = &g_bodies[x->body];
    Part *p = &x->c->parts[pi];
    double lx = (double)lp.x - (double)x->c->com.x, ly = (double)lp.y - (double)x->c->com.y;
    Vec2d d = v2d(lx * x->cs - ly * x->sn, lx * x->sn + ly * x->cs);
    Vec2d q = v2d_add(x->r, d), e, t, n, vp, f;
    double R = v2d_len(q), ang, slope, hgt, G, pen, vn, vt, rn, meff, W, Z, fn, ft, flim;
    double tang, vin, tol;
    e = v2d_scale(q, 1.0 / R);
    t = v2d_perp(e);
    tang = fabs(v2d_dot(d, t));
    if (R - x->gRef > tang + 1.0) return 0; // cannot reach the ground
    ang = atan2(q.y, q.x);
    hgt = terrain_height_slope(x->body, ang, &slope);
    G = b->radius + hgt;
    pen = G - R;
    if (pen <= 0.0) return 0;
    n = v2d_norm(v2d_sub(e, v2d_scale(t, slope / G)));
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
    x->out->nsum = v2d_add(x->out->nsum, n);
    if (foot) {
        float ext = part_leg_drop(p) - (float)pen;
        p->aux = ext > 0.0f ? ext : 0.0f;
    }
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
        if (g_parts[p->def].kind == PK_LEGS) {
            p->aux = part_leg_drop(p);
            if (p->anim > 0.01f) contact_point(&x, i, part_leg_foot(p), 1);
        }
    }
    collide_water(w, ci, r, v, rot, angv, checkImpacts, out);
}
