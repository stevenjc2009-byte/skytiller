// mapview_orbit.c - orbit lookup, cached sample points, encounter prediction.
#include <math.h>
#include <string.h>
#include "mapview_int.h"
#include "../sim/bodies.h"

static OrbitCache s_cache[WORLD_MAX_CRAFTS];
static Encounter s_enc;
static int s_frame;

void mv_orbit_reset(void) {
    memset(s_cache, 0, sizeof s_cache);
    memset(&s_enc, 0, sizeof s_enc);
}

int mv_orbit_of(const World *w, int i, Orbit *o) {
    const Craft *c = &w->crafts[i];
    int b = c->soi;
    Vec2d r, v;
    if (!mv_craft_ok(w, i) || c->grounded || c->parked) return 0;
    if (c->onRails && c->orbit.rp > 0.0) { *o = c->orbit; return 1; }
    r = v2d_sub(c->pos, body_pos(b, w->time));
    v = v2d_sub(c->vel, body_vel(b, w->time));
    return orbit_from_state(o, b, g_bodies[b].gm, r, v, w->time) == 0 && o->rp > 0.0;
}

static int same_orbit(const Orbit *a, const Orbit *b) {
    return a->body == b->body && a->dir == b->dir &&
           (isinf(a->a) ? isinf(b->a) : fabs(a->a - b->a) <= 1e-6 * fabs(a->a)) &&
           fabs(a->e - b->e) <= 1e-6 &&
           fabs(wrap_angle(a->argp - b->argp)) <= 1e-5;
}

int mv_orbit_pts(int i, int uid, const Orbit *o, const Vec2f **pts) {
    OrbitCache *oc = &s_cache[i];
    if (!oc->valid || oc->uid != uid || !same_orbit(&oc->key, o)) {
        Vec2d tmp[MV_ORB_N];
        double soi = g_bodies[o->body].soi, maxR = soi < 1e299 ? soi : 2.0e11;
        int n = orbit_sample(o, tmp, MV_ORB_N, maxR), k;
        for (k = 0; k < n; k++) oc->pts[k] = v2f((float)tmp[k].x, (float)tmp[k].y);
        oc->n = n; oc->valid = 1; oc->uid = uid; oc->key = *o;
    }
    *pts = oc->pts;
    return oc->n;
}

static void find_encounter(const World *w, const Orbit *o, Encounter *e) {
    double t0 = w->time, tMax;
    int child = -1;
    e->has = 0;
    e->nextCheck = t0 + (isfinite(o->period) ? o->period / 16.0 : 3600.0);
    tMax = orbit_encounter_horizon(o, t0);
    if (!orbit_find_encounter(o, t0, tMax, &child, &e->tEnter) || child <= 0) return;
    {
        Vec2d r, v, cp, cv;
        Orbit in;
        double soi = g_bodies[child].soi;
        orbit_state_at(o, e->tEnter, &r, &v);
        cp = v2d_sub(body_pos(child, e->tEnter), body_pos(o->body, e->tEnter));
        cv = v2d_sub(body_vel(child, e->tEnter), body_vel(o->body, e->tEnter));
        e->has = 1; e->child = child; e->craftRel = r; e->childRel = cp;
        e->nInner = 0; e->peAlt = 0.0;
        if (orbit_from_state(&in, child, g_bodies[child].gm, v2d_sub(r, cp), v2d_sub(v, cv),
                             e->tEnter) == 0) {
            Vec2d tmp[MV_INNER_N];
            int n = orbit_sample(&in, tmp, MV_INNER_N, soi), k;
            for (k = 0; k < n; k++) e->inner[k] = v2f((float)tmp[k].x, (float)tmp[k].y);
            e->nInner = n;
            e->peAlt = in.rp - g_bodies[child].radius;
        }
    }
}

const Encounter *mv_encounter(const World *w, int i, const Orbit *o) {
    const Craft *c = &w->crafts[i];
    s_frame++;
    // Orbit changing every step (thrust, drag) re-searches at most every few calls:
    // the search walks up to 3 periods and is too slow to run 3x a frame on Old 3DS.
    if (s_enc.uid != c->uid ||
        (!same_orbit(&s_enc.key, o) && s_frame - s_enc.lastFrame > 6) ||
        ((w->time >= s_enc.nextCheck || (s_enc.has && w->time > s_enc.tEnter)) &&
         s_frame - s_enc.lastFrame > 20)) {
        s_enc.uid = c->uid; s_enc.key = *o; s_enc.lastFrame = s_frame;
        find_encounter(w, o, &s_enc);
    }
    return s_enc.has ? &s_enc : NULL;
}
