// transfer_math.c - the orbit maths behind the planner: impulses, SOI exits, the signed
// periapsis at a target, and the delta-v solve. All through orbit.h (the rails maths).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "transfer_int.h"
#include "bodies.h"

#define TR_NS 40          // coarse samples for the closest approach
#define TR_GOLD 30        // golden-section steps
#define TR_BISECT 32      // SOI entry bisection steps
#define TR_DV_STEPS 34    // dv bisection steps

static const double kGold = 0.61803398874989485;

double transfer_safe_radius(int body) {
    const Body *b = &g_bodies[body];
    double hills = b->hasSurface ? b->terrainAmp * 1.2 + 500.0 : 0.0;
    return b->radius + (b->atmoHeight > hills ? b->atmoHeight : hills);
}

double transfer_rp_goal(int body) {
    const Body *b = &g_bodies[body];
    double safe = transfer_safe_radius(body);
    double m = 0.05 * b->radius, room;
    if (m < 1000.0) m = 1000.0;
    if (b->parent >= 0) {
        room = 0.25 * (b->soi - safe);
        if (room > 0.0 && m > room) m = room;
    }
    return safe + m;
}

void tr_leg_setup(TrLeg *L, int kind, int src, int tgt, const Orbit *o0) {
    double gm = g_bodies[src].gm, r0 = o0->a > 0.0 ? o0->a : o0->rp, vc = sqrt(gm / r0);
    memset(L, 0, sizeof *L);
    L->kind = kind;
    L->src = src;
    L->tgt = tgt;
    L->par = (kind == LEG_SIBLING || kind == LEG_PARENT) ? g_bodies[src].parent : src;
    L->dirSign = 1;
    L->outward = 1;
    L->rpGoal = transfer_rp_goal(tgt);
    if (kind == LEG_CHILD) {
        double vh;
        L->rT = g_bodies[tgt].orbitRadius;
        L->outward = L->rT > r0;
        L->dirSign = L->outward ? 1 : -1;
        vh = vc * fabs(sqrt(2.0 * L->rT / (r0 + L->rT)) - 1.0);
        L->dvMax = 2.5 * vh + 300.0;
    } else if (kind == LEG_SIBLING) {
        double gmP = g_bodies[L->par].gm, rS = g_bodies[src].orbitRadius, vinf, dej;
        L->rT = g_bodies[tgt].orbitRadius;
        L->outward = L->rT > rS;
        vinf = sqrt(gmP / rS) * fabs(sqrt(2.0 * L->rT / (rS + L->rT)) - 1.0);
        dej = sqrt(vinf * vinf + 2.0 * gm / r0) - vc;
        L->dvMax = 2.5 * dej + 500.0;
    } else if (kind == LEG_PARENT) {
        double vS = sqrt(g_bodies[L->par].gm / g_bodies[src].orbitRadius);
        L->outward = 0;
        L->rpGoal = transfer_rp_goal(L->par);
        // v_inf up to the parent-frame orbital speed (periapsis 0 for a retrograde exit);
        // beyond it the parent-frame orbit reverses and its periapsis climbs again
        L->dvMax = sqrt(vS * vS + 2.0 * gm / r0) - vc;
    }
}

int tr_after_burn(const Orbit *o0, double t, Vec2d dv, Orbit *o1) {
    Vec2d r, v;
    orbit_state_at(o0, t, &r, &v);
    return orbit_from_state(o1, o0->body, o0->gm, r, v2d_add(v, dv), t) == 0;
}

int tr_exit(const Orbit *o1, double t1, Orbit *o2, double *te) {
    int b = o1->body, p;
    Vec2d r, v;
    double t;
    if (b == BODY_SUN) return 0;
    p = g_bodies[b].parent;
    t = orbit_time_to_radius(o1, t1, g_bodies[b].soi, 1);
    if (t < 0.0) return 0;
    orbit_state_at(o1, t, &r, &v);
    r = v2d_add(r, v2d_sub(body_pos(b, t), body_pos(p, t)));
    v = v2d_add(v, v2d_sub(body_vel(b, t), body_vel(p, t)));
    *te = t;
    return orbit_from_state(o2, p, g_bodies[p].gm, r, v, t) == 0;
}

// Craft minus target (child T of o->body) at time t.
static double tr_sep(const Orbit *o, int T, double t, Vec2d *dr, Vec2d *dv) {
    Vec2d r, v;
    int P = o->body;
    orbit_state_at(o, t, &r, &v);
    *dr = v2d_sub(r, v2d_sub(body_pos(T, t), body_pos(P, t)));
    if (dv) *dv = v2d_sub(v, v2d_sub(body_vel(T, t), body_vel(P, t)));
    return v2d_len(*dr);
}

// Closest approach / SOI entry to child T of o->body, starting at t1.
static void tr_closest(const Orbit *o, int T, double rT, int outward, double t1, TrPredict *pr) {
    double tc, span, ta, tb, step, best = INFINITY, soi = g_bodies[T].soi, d, tm, dm;
    double a, b, c, e, fc, fe, lo, hi;
    int i, k = 0, fi = -1;
    Vec2d dr, dvv, rc, vc;
    tc = orbit_time_to_radius(o, t1, rT, outward);
    if (tc < 0.0) tc = outward ? orbit_next_apoapsis(o, t1) : orbit_next_periapsis(o, t1);
    if (tc <= t1) { pr->valid = 0; return; }
    span = tc - t1;
    ta = t1 + 0.02 * span;
    tb = tc + 0.6 * span;
    if (o->e < 1.0 && tb > t1 + 0.95 * o->period) tb = t1 + 0.95 * o->period;
    step = (tb - ta) / (TR_NS - 1);
    for (i = 0; i < TR_NS; i++) {
        d = tr_sep(o, T, ta + step * i, &dr, NULL);
        if (d < soi && fi < 0) fi = i;
        if (d < best) { best = d; k = i; }
    }
    a = ta + step * (k > 0 ? k - 1 : 0);
    b = ta + step * (k < TR_NS - 1 ? k + 1 : TR_NS - 1);
    c = b - kGold * (b - a);
    e = a + kGold * (b - a);
    fc = tr_sep(o, T, c, &dr, NULL);
    fe = tr_sep(o, T, e, &dr, NULL);
    for (i = 0; i < TR_GOLD; i++) {
        if (fc < fe) { b = e; e = c; fe = fc; c = b - kGold * (b - a); fc = tr_sep(o, T, c, &dr, NULL); }
        else { a = c; c = e; fc = fe; e = a + kGold * (b - a); fe = tr_sep(o, T, e, &dr, NULL); }
    }
    tm = 0.5 * (a + b);
    dm = tr_sep(o, T, tm, &dr, &dvv);
    pr->valid = 1;
    pr->tArr = tc;
    orbit_state_at(o, tc, &rc, &vc);
    {
        Vec2d rt = v2d_sub(body_pos(T, tc), body_pos(o->body, tc));
        pr->dtheta = wrap_angle(atan2(rt.y, rt.x) - atan2(rc.y, rc.x));
    }
    if (fi >= 0 || dm < soi) {
        Orbit oT;
        if (fi > 0) { lo = ta + step * (fi - 1); hi = ta + step * fi; }
        else if (fi == 0) { lo = hi = ta; }
        else { lo = ta + step * (k > 0 ? k - 1 : 0); hi = tm; }
        if (lo > hi) lo = hi;
        for (i = 0; i < TR_BISECT && hi - lo > 1e-4; i++) {
            double mid = 0.5 * (lo + hi);
            if (tr_sep(o, T, mid, &dr, NULL) < soi) hi = mid; else lo = mid;
        }
        tr_sep(o, T, hi, &dr, &dvv);
        if (orbit_from_state(&oT, T, g_bodies[T].gm, dr, dvv, hi) != 0) { pr->valid = 0; return; }
        pr->inside = 1;
        pr->tEnter = hi;
        pr->rp = oT.rp;
        pr->s = (double)oT.dir * oT.rp;
        pr->tPeri = orbit_next_periapsis(&oT, hi);
        pr->vEnter = v2d_len(dvv);
    } else {
        pr->inside = 0;
        pr->tEnter = -1.0;
        pr->rp = dm;
        pr->s = (v2d_cross(dr, dvv) >= 0.0 ? 1.0 : -1.0) * dm;
        pr->tPeri = tm;
        pr->vEnter = v2d_len(dvv);
    }
}

void tr_predict(const TrLeg *L, const Orbit *o1, double t1, TrPredict *pr) {
    Orbit o2;
    double te;
    memset(pr, 0, sizeof *pr);
    if (L->kind == LEG_CHILD) {
        tr_closest(o1, L->tgt, L->rT, L->outward, t1, pr);
        return;
    }
    if (!tr_exit(o1, t1, &o2, &te)) return;
    if (L->kind == LEG_SIBLING) {
        tr_closest(&o2, L->tgt, L->rT, L->outward, te, pr);
        return;
    }
    if (L->kind == LEG_PARENT) {
        Vec2d r, v;
        orbit_state_at(&o2, te, &r, &v);
        pr->valid = 1;
        pr->inside = 1;
        pr->s = o2.rp;
        pr->rp = o2.rp;
        pr->tEnter = te;
        pr->tPeri = orbit_next_periapsis(&o2, te);
        pr->vEnter = v2d_len(v);
        pr->tArr = pr->tPeri;
    }
}

// Does o1 reach the leg goal (target orbit radius / parent periapsis)?
static int tr_reached(const TrLeg *L, const Orbit *o1, double t1) {
    Orbit o2;
    double te;
    if (L->kind == LEG_CHILD) return L->outward ? o1->ra >= L->rT : o1->rp <= L->rT;
    if (!tr_exit(o1, t1, &o2, &te)) return 0;
    if (L->kind == LEG_SIBLING) return L->outward ? o2.ra >= L->rT : o2.rp <= L->rT;
    return o2.rp <= L->rpGoal;
}

double tr_solve_dv(const TrLeg *L, const Orbit *o0, double tb, Orbit *o1) {
    Vec2d r, v, u;
    double lo = 0.0, hi = L->dvMax;
    int i;
    orbit_state_at(o0, tb, &r, &v);
    u = v2d_scale(v2d_norm(v), (double)L->dirSign);
    if (orbit_from_state(o1, o0->body, o0->gm, r, v2d_add(v, v2d_scale(u, hi)), tb) != 0 ||
        !tr_reached(L, o1, tb))
        return -1.0;
    for (i = 0; i < TR_DV_STEPS; i++) {
        double mid = 0.5 * (lo + hi);
        if (orbit_from_state(o1, o0->body, o0->gm, r, v2d_add(v, v2d_scale(u, mid)), tb) == 0 &&
            tr_reached(L, o1, tb))
            hi = mid;
        else
            lo = mid;
    }
    orbit_from_state(o1, o0->body, o0->gm, r, v2d_add(v, v2d_scale(u, hi)), tb);
    return hi;
}

Vec2d tr_burn_dir(const Orbit *o, double t, int dirSign, double *heading) {
    Vec2d r, v, u;
    orbit_state_at(o, t, &r, &v);
    u = v2d_scale(v2d_norm(v), (double)dirSign);
    if (heading) *heading = atan2(-u.x, u.y);
    return u;
}

double tr_capture_dv(int body, double rp, double vEnter, double rEnter) {
    double gm = g_bodies[body].gm;
    double eps = 0.5 * vEnter * vEnter - gm / rEnter, vp2 = 2.0 * (eps + gm / rp);
    return (vp2 > 0.0 ? sqrt(vp2) : 0.0) - sqrt(gm / rp);
}

void tr_fmt_time(char *out, int len, double sec) {
    long s = sec > 0.0 ? (long)(sec + 0.5) : 0L;
    if (s >= 86400L) snprintf(out, (size_t)len, "%ldD %ldH", s / 86400L, (s % 86400L) / 3600L);
    else if (s >= 3600L) snprintf(out, (size_t)len, "%ldH %02ldM", s / 3600L, (s % 3600L) / 60L);
    else snprintf(out, (size_t)len, "%ldM %02ldS", s / 60L, s % 60L);
}
