// collide.c - part corners / leg feet against the terrain of the SOI body.
// Each point uses its own effective mass m_eff = 1/(1/m + (r x n)^2 / I) so every
// contact has the same natural frequency (stable for small and big crafts alike).
#include <math.h>
#include "collide.h"
#include "bodies.h"
#include "terrain.h"
#include "simint.h"
#include "wheel.h"
#include "aero_pod.h"
#include "drive.h"

#define HARD_W 30.0      // rad/s natural frequency of a hard contact point
#define HARD_ZETA 0.5
#define FOOT_W 45.0      // stiff feet: at rest they sink < 2 cm on every body (W=10 sank 10 cm on Earth)
#define FOOT_ZETA 2.0    // overdamped: legs soak up a touchdown without hopping
// The foot / tyre damper is explicit: one foot changes the craft's speed into the ground by 2*Z*W*h of it
// per sub-step (h <= CONTACT_H), and every foot on the ground adds its own. Above 2 in all the speed comes
// back reversed and bigger (a bounce with e > 1), so the damper of each foot is scaled by how many feet the
// craft has: their sum never exceeds FOOT_GAIN (1.5), however many wheels and legs there are.
#define FOOT_GAIN 1.5
// Tyres on a tiny moon (below GRIP_G) hold on like feet do, and grip as if they carried this much gravity
// (m/s^2) when the real one is less: drive, brakes and the rolling limit follow the load, which is ~0 there.
#define TRACTION_G 0.5
// Feet on a tiny moon hold on to the ground: below GRIP_G (collide.h) a foot within GRIP_REACH resists
// being lifted, or the craft would tip over long before gravity could pull it back. Engines, RCS and the
// player's own wheel input let go.
#define GRIP_REACH 0.05  // m
#define GRIP_A 30.0      // m/s^2: the most one foot pulls, per kg it holds
#define GRIP_TURN 4.0    // 1/s: how fast it stops the craft turning up and over the foot
#define FRIC_RATE 100.0  // 1/s viscous friction rate (capped by mu * Fn)
#define FRIC_MU 0.8
#define BREAK_FLAT 0.3   // m: a corner this close to the ground strikes together with the touching one
#define CRASH_TANG 0.25  // a skid along the ground counts this much of its speed as impact
// One crash breaks only the parts that were hit hardest: CRASH_FEW plus one for every (v / CRASH_V)^2.
// The rest of the craft is stopped whole. A hit of CRASH_ALL or more breaks everything it reaches.
#define CRASH_FEW 1
#define CRASH_V 20.0     // m/s
#define CRASH_ALL 80.0   // m/s
// Every spring is sized to carry the whole craft by itself. With more than this many on the ground at
// once (a long ship lying flat) they share the push, or the ship would be flung back into the air.
#define CONTACT_MANY 8
#define STOP_PASSES 16
#define STOP_EVEN 0.001  // m/s: a pass that changes less than this is the last
#define STOP_SLOP 0.02   // m an over-hit part may stay in the ground ...
#define STOP_PUSH 0.5    // ... the share of the rest it is lifted out by each sub-step
#define STOP_WIDE 8      // up to this many over-hit parts, all their corners count (of more, the neighbours do)
#define CRASH_GAP 1.0    // s without a hard hit: the crash is over, the next hit is a new one

double collide_rest_sink(int npoints) {
    if (npoints < 1) npoints = 1;
    return 9.81 / ((double)npoints * HARD_W * HARD_W);
}

double collide_altitude(int body, Vec2d r) {
    double ang = atan2(r.y, r.x);
    return v2d_len(r) - (g_bodies[body].radius + terrain_surface(body, ang));
}

typedef struct { int part, k; float hit; } Hard;   // part over its tolerance at point k (0-3 corner, 4 foot, 5 tyre); hit 0 = broken

typedef struct {
    World *w;
    int ci;
    Craft *c;
    int body;
    Vec2d r, v;
    double cs, sn, angv, gRef; // gRef: ground radius under the com
    int checkImpacts, grip;
    int tiny;                  // the SOI body's gravity is under GRIP_G
    double dscale;             // damper scale of every foot / tyre (FOOT_GAIN)
    ContactOut *out;
    Hard hard[CRAFT_MAX_PARTS];
    int nhard;
    double vmax2;              // hardest hit of this step, squared: speed into the ground and its share of the skid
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

// Lowest point of wheel p's tyre: straight into the ground from its hub.
static Vec2f tyre_point(const CCtx *x, const Part *p) {
    Vec2f h = wheel_hub(p);
    float r = wheel_radius(p);
    Vec2d d, q, n;
    point_pen(x, h, &d, &q, &n);
    return v2f(h.x - r * (float)(n.x * x->cs + n.y * x->sn), h.y - r * (float)(n.y * x->cs - n.x * x->sn));
}

// One contact point (k: 0-3 corner, 4 leg foot, 5 tyre). Returns 1 if the part was hit over its
// tolerance (break_hardest deals with it).
static int contact_point(CCtx *x, int pi, Vec2f lp, int k) {
    const int foot = k >= 4, grip = foot && x->grip;
    const double skid = k == 5 ? 0.0 : CRASH_TANG;   // a tyre rolls: its speed along the ground is no hit
    Part *p = &x->c->parts[pi];
    Vec2d d, q, n, vp, f;
    double pen = point_pen(x, lp, &d, &q, &n), vn, vt, rn, meff, W, Z, fn, fnT, ft, flim, vin, tol, s;
    if (pen <= (grip ? -GRIP_REACH : 0.0)) return 0;
    vp = v2d(x->v.x - x->angv * d.y, x->v.y + x->angv * d.x);
    vn = v2d_dot(vp, n);
    vt = v2d_dot(vp, v2d_perp(n));
    vin = vn < 0.0 ? -vn : 0.0;
    tol = (double)g_parts[p->def].crashTol;
    s = vin * vin + skid * skid * vt * vt;
    if (pen > 0.0 && x->checkImpacts && s > tol * tol) {
        Hard *hp = &x->hard[x->nhard++];
        hp->part = pi;
        hp->k = k;
        hp->hit = (float)(s / (tol * tol));
        if (s > x->vmax2) x->vmax2 = s;
        return 1;
    }
    rn = v2d_cross(d, n);
    meff = 1.0 / (1.0 / (double)x->c->mass + rn * rn / (double)x->c->inertia);
    W = foot ? FOOT_W : HARD_W;
    Z = foot ? FOOT_ZETA : HARD_ZETA;
    if (foot) Z *= x->dscale;   // see FOOT_GAIN
    if (pen > 0.0) fn = meff * (W * W * pen - 2.0 * Z * W * vn);
    else fn = vn > 0.0 ? -2.0 * meff * Z * W * vn : 0.0;   // a lifting foot: only held back
    if (fn < 0.0) fn = grip ? (fn < -meff * GRIP_A ? -meff * GRIP_A : fn) : 0.0;
    fnT = fabs(fn);   // the load the tyre grips with
    if (k == 5 && x->tiny && pen > 0.0 && fnT < meff * TRACTION_G) fnT = meff * TRACTION_G;
    flim = (k == 5 ? wheel_mu(x->c, p, FRIC_MU, vt) : FRIC_MU) * fnT;
    if (x->c->kind == CRAFT_ASTRONAUT && x->c->evaWalkDir != 0) flim = 0.0;
    {   // friction acts along the tangent: its own effective mass (lever differs from the normal's)
        double rt = v2d_cross(d, v2d_perp(n));
        double mt = 1.0 / (1.0 / (double)x->c->mass + rt * rt / (double)x->c->inertia);
        ft = clampd(-mt * FRIC_RATE * vt, -flim, flim);
    }
    if (k == 5 && pen > 0.0 && drive_motor(p)) {   // a motor wheel pushes along the ground (drive.c)
        double push = drive_push(x->c, p, -vt);       // "right" of the ground is -perp(n)
        if (push != 0.0) ft = clampd(ft - clampd(push, -DRIVE_GRIP * fnT, DRIVE_GRIP * fnT),
                                     -FRIC_MU * fnT, FRIC_MU * fnT);
        x->c->driveTouch++;
    }
    f = v2d_add(v2d_scale(n, fn), v2d_scale(v2d_perp(n), ft));
    x->out->force = v2d_add(x->out->force, f);
    x->out->torque += v2d_cross(d, f);
    if (grip && x->angv * (d.y * n.x - d.x * n.y) > 0.0)
        x->out->torque -= GRIP_TURN * (double)x->c->inertia * x->angv;
    if (pen <= 0.0) return 0;
    x->out->contacts++;
    if (!foot) x->out->hard++;
    s = v2d_cross(v2d_norm(q), d);
    if (s < x->out->lo) x->out->lo = s;
    if (s > x->out->hi) x->out->hi = s;
    x->out->nsum = v2d_add(x->out->nsum, n);
    return 0;
}

static Vec2f hard_point(const CCtx *x, const Hard *h) {
    const Part *p = &x->c->parts[h->part];
    float cx, cy, w, ph;
    if (h->k == 4) return part_leg_foot(p);
    if (h->k == 5) return tyre_point(x, p);
    part_rect(p, &cx, &cy, &w, &ph);
    return v2f(cx + ((h->k & 1) ? 0.5f : -0.5f) * w, cy + ((h->k & 2) ? 0.5f : -0.5f) * ph);
}

static void break_part(CCtx *x, const Hard *h) {
    Part *p = &x->c->parts[h->part];
    Vec2f lp = hard_point(x, h);
    Vec2d d, q, n, vp, u;
    double vn, vt, av = x->angv + x->out->impT / (double)x->c->inertia;   // parts that broke before it took their share
    point_pen(x, lp, &d, &q, &n);
    vp = v2d_add(x->v, v2d_scale(x->out->imp, 1.0 / (double)x->c->mass));
    vp = v2d(vp.x - av * d.y, vp.y + av * d.x);
    vn = v2d_dot(vp, n);
    vt = v2d_dot(vp, v2d_perp(n));
    p->state |= PS_DESTROYED;
    x->c->needSplit = 1;
    world_push_event(x->w, EV_EXPLODE, v2d_add(body_pos(x->body, x->w->time), q), x->c->vel,
                     part_w(p) > part_h(p) ? part_w(p) : part_h(p),
                     x->ci, p->def);
    if (h->k < 4) point_pen(x, strike_point(x, p, lp), &d, &q, &u);
    break_impulse(x, d, n, vn < 0.0 ? -vn : 0.0, vt, (double)g_parts[p->def].crashTol);
}

int collide_crash_left(const World *w, Craft *c, double v, int nhard) {
    int left;
    if (fabs(w->time - c->crashT) > CRASH_GAP) { c->crashN = 0; c->crashV = 0.0f; }
    c->crashT = w->time;
    if ((float)v > c->crashV) c->crashV = (float)v;
    left = CRASH_FEW + (int)((double)(c->crashV * c->crashV) / (CRASH_V * CRASH_V)) - c->crashN;
    return (double)c->crashV >= CRASH_ALL || left > nhard ? nhard : left;
}

// One corner, foot or tyre of a part that was hit too hard but does not break.
typedef struct { Vec2d d, n, t; double jn, jt, mn, mt, mu; } Stop;

static void add_stop(CCtx *x, Stop *s, int *m, const Hard *h, double *deep) {
    const Part *p = &x->c->parts[h->part];
    double im = 1.0 / (double)x->c->mass, ii = 1.0 / (double)x->c->inertia, pen, rn, rt, vt;
    Vec2d q;
    s += *m;
    pen = point_pen(x, hard_point(x, h), &s->d, &q, &s->n);
    if (pen <= 0.0) return;
    if (pen > *deep) {
        *deep = pen;
        x->out->push = v2d_scale(s->n, STOP_PUSH * (pen > STOP_SLOP ? pen - STOP_SLOP : 0.0));
    }
    s->t = v2d_perp(s->n);
    vt = v2d_dot(v2d(x->v.x - x->angv * s->d.y, x->v.y + x->angv * s->d.x), s->t);
    rn = v2d_cross(s->d, s->n);
    rt = v2d_cross(s->d, s->t);
    s->mn = 1.0 / (im + rn * rn * ii);
    s->mt = 1.0 / (im + rt * rt * ii);
    s->mu = h->k == 5 ? wheel_mu(x->c, p, FRIC_MU, vt) : FRIC_MU;   // a tyre rolls on
    s->jn = s->jt = 0.0;
    (*m)++;
}

// Breaks the parts hit hardest, as many as this crash still may (Craft.crash*). The others are
// stopped whole, one after the other, so a long craft lying flat does not bounce off many corners:
// they rub along the ground and are lifted out of it.
static void break_hardest(CCtx *x) {
    Craft *c = x->c;
    double im = 1.0 / (double)c->mass, ii = 1.0 / (double)c->inertia, w, deep = 0.0;
    static Stop st[CRAFT_MAX_PARTS + 4 * STOP_WIDE];
    Vec2d v;
    int i, k, m, left, pass;
    for (left = collide_crash_left(x->w, c, sqrt(x->vmax2), x->nhard); left > 0; left--) {
        Hard *b = &x->hard[0];
        for (i = 1; i < x->nhard; i++)
            if (x->hard[i].hit > b->hit) b = &x->hard[i];
        break_part(x, b);
        b->hit = 0.0f;
        c->crashN++;
    }
    v = v2d_add(x->v, v2d_scale(x->out->imp, im));
    w = x->angv + x->out->impT * ii;
    for (i = m = 0; i < x->nhard; i++) {
        Hard h = x->hard[i];
        if (h.hit <= 0.0f) continue;
        add_stop(x, st, &m, &h, &deep);
        if (x->nhard <= STOP_WIDE)   // its corners after this one have not been looked at yet
            while (h.k < 3) {
                h.k++;
                add_stop(x, st, &m, &h, &deep);
            }
    }
    for (pass = 0; pass < STOP_PASSES; pass++) {   // one way along the craft, then back
        double most = 0.0;
        for (k = 0; k < m; k++) {
            Stop *s = &st[pass & 1 ? m - 1 - k : k];
            Vec2d u = v2d(v.x - w * s->d.y, v.y + w * s->d.x), J;
            double j0 = s->jn, t0 = s->jt, lim;
            s->jn -= v2d_dot(u, s->n) * s->mn;
            if (s->jn < 0.0) s->jn = 0.0;
            lim = s->mu * s->jn;
            s->jt = clampd(s->jt - v2d_dot(u, s->t) * s->mt, -lim, lim);
            J = v2d_add(v2d_scale(s->n, s->jn - j0), v2d_scale(s->t, s->jt - t0));
            v = v2d_add(v, v2d_scale(J, im));
            w += v2d_cross(s->d, J) * ii;
            x->out->imp = v2d_add(x->out->imp, J);
            x->out->impT += v2d_cross(s->d, J);
            j0 = fabs(s->jn - j0) + fabs(s->jt - t0);
            if (j0 > most) most = j0;
        }
        if (most * im < STOP_EVEN) break;
    }
    x->out->contacts += m;
    x->out->hard += m;
}

// ASK-A5: every pod of the craft breaks (aero_pod_hard_fall), a fall at down m/s.
static void break_pods(CCtx *x, double down) {
    Craft *c = x->c;
    int i;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].kind != PK_POD) continue;
        p->state |= PS_DESTROYED;
        c->needSplit = 1;
        collide_crash_left(x->w, c, down, 0);   // death_why: this was the ground
        world_push_event(x->w, EV_EXPLODE, v2d_add(body_pos(x->body, x->w->time), x->r), c->vel,
                         part_w(p) > part_h(p) ? part_w(p) : part_h(p), x->ci, p->def);
    }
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
    out->push = v2d(0.0, 0.0);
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
    {   // Over the sea gRef is the water surface: parts under it are far above the seabed, but the
        // cull in point_pen would never skip them. Cull against the seabed under the com instead
        // (the same test: the ground is nowhere steeper than ~0.4 m per m, so a part this far above
        // it cannot touch it). Only ever lowers gRef.
        double sea = terrain_sea_level(x.body);
        if (sea > TERRAIN_NO_SEA && gRef <= g_bodies[x.body].radius + sea + 1.0) {
            double bed = g_bodies[x.body].radius + terrain_height(x.body, atan2(r.y, r.x));
            if (bed < x.gRef) x.gRef = bed;
        }
    }
    if (c->kind == CRAFT_ASTRONAUT && w->time < c->evaGraceT) checkImpacts = 0;   // the hatch drop (eva.c)
    x.checkImpacts = checkImpacts;
    x.out = out;
    x.tiny = g_bodies[c->soi].gm / v2d_dot(r, r) < GRIP_G;
    x.grip = x.tiny && c->thrustNow <= 0.0f && !c->tipping;
    {   // feet and tyres that can touch: each one's damper is a share of FOOT_GAIN
        double one = 2.0 * FOOT_ZETA * FOOT_W * CONTACT_H;
        int nfoot = 0;
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            if (!part_alive(p)) continue;
            if (g_parts[p->def].kind == PK_WHEEL || (g_parts[p->def].kind == PK_LEGS && p->anim > 0.01f)) nfoot++;
        }
        x.dscale = (double)nfoot * one > FOOT_GAIN ? FOOT_GAIN / ((double)nfoot * one) : 1.0;
    }
    x.nhard = 0;
    x.vmax2 = 0.0;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        float cx, cy, pw, ph;
        if (!part_alive(p)) continue;
        if (g_parts[p->def].kind == PK_WHEEL) {   // round: no corners
            contact_point(&x, i, tyre_point(&x, p), 5);
            continue;
        }
        part_rect(p, &cx, &cy, &pw, &ph);
        for (k = 0; k < 4; k++) {
            Vec2f lp = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * pw, cy + ((k & 2) ? 0.5f : -0.5f) * ph);
            if (contact_point(&x, i, lp, k)) break;
        }
        if (k < 4) continue;
        if (g_parts[p->def].kind == PK_LEGS && p->anim > 0.01f) contact_point(&x, i, part_leg_foot(p), 4);
    }
    if (out->contacts > CONTACT_MANY) {
        double share = (double)CONTACT_MANY / (double)out->contacts;
        out->force = v2d_scale(out->force, share);
        out->torque *= share;
    }
    {   // asked before anything breaks: without its shield the craft is no capsule any more
        double down = -v2d_dot(v, r) / v2d_len(r);
        int fall = checkImpacts && (out->contacts || x.nhard) && aero_pod_hard_fall(c, down);
        if (x.nhard) break_hardest(&x);
        if (fall) break_pods(&x, down);
    }
    {   // parts that broke together never push the craft back up
        double k = v2d_len(out->imp), lim = (double)c->mass * v2d_len(v);
        if (k > lim) {
            out->imp = v2d_scale(out->imp, lim / k);
            out->impT *= lim / k;
        }
    }
    // the grace ends once he has landed and slowed down: the first touch is still a fast one (eva.c)
    if (c->kind == CRAFT_ASTRONAUT && out->contacts > 0 && v2d_len(v) < 2.0) c->evaGraceT = 0.0;
    collide_water(w, ci, r, v, rot, angv, checkImpacts, out);
}
