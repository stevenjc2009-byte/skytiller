// maneuver.c - maneuver node maths (see maneuver.h).
#include <math.h>
#include <string.h>
#include "maneuver.h"
#include "bodies.h"

void mnv_dirs(const Orbit *o, double t, Vec2d *pro, Vec2d *rad) {
    Vec2d r, v, u, n;
    orbit_state_at(o, t, &r, &v);
    u = v2d_len2(v) > 0.0 ? v2d_norm(v) : v2d_norm(r);
    n = v2d_perp(u);
    if (v2d_dot(n, r) < 0.0) n = v2d_scale(n, -1.0);   // the side away from the body
    if (pro) *pro = u;
    if (rad) *rad = n;
}

Vec2d mnv_dv_vec(const Orbit *o, double t, double pro, double rad) {
    Vec2d u, n;
    mnv_dirs(o, t, &u, &n);
    return v2d_add(v2d_scale(u, pro), v2d_scale(n, rad));
}

int mnv_after(const Orbit *o, double t, double pro, double rad, Orbit *o1) {
    Vec2d r, v;
    orbit_state_at(o, t, &r, &v);
    return orbit_from_state(o1, o->body, o->gm, r, v2d_add(v, mnv_dv_vec(o, t, pro, rad)), t) == 0;
}

int mnv_predict(const Orbit *o, double t, double pro, double rad, MnvPredict *p) {
    const Body *b = &g_bodies[o->body];
    int child = -1;
    double te, tx, ti;
    memset(p, 0, sizeof *p);
    orbit_state_at(o, t, &p->r, &p->v);
    p->dvVec = mnv_dv_vec(o, t, pro, rad);
    p->dv = v2d_len(p->dvVec);
    if (orbit_from_state(&p->after, o->body, o->gm, p->r, v2d_add(p->v, p->dvVec), t) != 0) return 0;
    p->ok = 1;
    p->tEnd = isfinite(p->after.period) ? t + p->after.period : (double)INFINITY;
    if (p->after.rp < b->radius) {
        ti = orbit_time_to_radius(&p->after, t, b->radius, 0);
        if (ti >= 0.0 && ti < p->tEnd) { p->tEnd = ti; p->impact = 1; }
    }
    if (o->body != BODY_SUN && b->soi < 1e299) {
        tx = orbit_time_to_radius(&p->after, t, b->soi, 1);
        if (tx >= 0.0 && tx < p->tEnd) { p->tEnd = tx; p->impact = 0; p->exits = 1; }
    }
    // the search itself stops at the SOI exit and at the ground
    if (orbit_find_encounter(&p->after, t, orbit_encounter_horizon(&p->after, t), &child, &te) &&
        child > 0 && te <= p->tEnd + 1.0) {
        Vec2d r, v, cv;
        p->enc = 1;
        p->impact = p->exits = 0;
        p->child = child;
        p->tEnd = te;
        orbit_state_at(&p->after, te, &r, &v);
        p->childRel = v2d_sub(body_pos(child, te), body_pos(o->body, te));
        cv = v2d_sub(body_vel(child, te), body_vel(o->body, te));
        p->innerOk = orbit_from_state(&p->inner, child, g_bodies[child].gm, v2d_sub(r, p->childRel),
                                      v2d_sub(v, cv), te) == 0;
        if (p->innerOk) p->peAlt = p->inner.rp - g_bodies[child].radius;
    } else if (p->exits) {
        int par = b->parent;
        Vec2d r, v;
        orbit_state_at(&p->after, p->tEnd, &r, &v);
        r = v2d_add(r, v2d_sub(body_pos(o->body, p->tEnd), body_pos(par, p->tEnd)));
        v = v2d_add(v, v2d_sub(body_vel(o->body, p->tEnd), body_vel(par, p->tEnd)));
        p->outerOk = orbit_from_state(&p->outer, par, g_bodies[par].gm, r, v, p->tEnd) == 0;
    }
    return 1;
}

// Evenly in time (radial paths, where the true anomaly says nothing).
static int path_by_time(const Orbit *o, double t0, double t1, Vec2d *out, int n) {
    int i;
    if (!isfinite(t1) || !(t1 > t0) || n < 2) return 0;
    for (i = 0; i < n; i++) orbit_state_at(o, t0 + (t1 - t0) * (double)i / (double)(n - 1), &out[i], NULL);
    return n;
}

int mnv_path(const Orbit *o, double t0, double t1, double maxR, Vec2d *out, int n) {
    double nu0, nu1;
    int closed = isfinite(o->period) && o->p > 0.0, i;
    if (n < 2) return 0;
    if (!(o->p > 0.0)) {   // radial
        if (!isfinite(t1)) {
            t1 = isfinite(o->period) ? t0 + o->period : orbit_time_to_radius(o, t0, maxR, 1);
            if (t1 < 0.0) return 0;
        }
        return path_by_time(o, t0, t1, out, n);
    }
    nu0 = orbit_true_at(o, t0);
    if (closed && (!isfinite(t1) || t1 - t0 >= o->period)) {
        nu1 = nu0 + SKY_TAU;
    } else if (isfinite(t1)) {
        nu1 = orbit_true_at(o, t1);
        if (closed) while (nu1 <= nu0) nu1 += SKY_TAU;
    } else {   // open, to the SOI radius going out
        double c = o->e > 0.0 ? (o->p / maxR - 1.0) / o->e : -2.0;
        if (c < -1.0 || c > 1.0) return 0;
        nu1 = acos(c);
    }
    if (!(nu1 > nu0)) return 0;
    for (i = 0; i < n; i++) out[i] = orbit_pos_at_true(o, nu0 + (nu1 - nu0) * (double)i / (double)(n - 1));
    return n;
}

double mnv_slide_dt(const Orbit *o, double frac, double span) {
    return isfinite(o->period) ? frac * o->period : frac * span;
}

Vec2d mnv_left(const Orbit *base, Vec2d dvVec, double tNow, Vec2d vNow) {
    Vec2d vb;
    orbit_state_at(base, tNow, NULL, &vb);
    return v2d_sub(dvVec, v2d_sub(vNow, vb));
}
