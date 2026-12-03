// mapview_orbit.c - orbit lookup, cached sample points, encounter prediction.
#include <math.h>
#include <string.h>
#include "mapview_int.h"
#include "../sim/bodies.h"

#define SUN_R 2.0e11          // open orbits round the Sun are drawn out to here (m)
#define SAME_TOL 1e-6         // a cached path stands for orbits this close to its own
#define PATH_SLACK 1e-5       // ... whose points are off by at most this much of their radius

// One craft orbit with its drawing samples (relative to the central body).
typedef struct {
    int valid, uid;
    MvPath path;
    Vec2d pts[MV_ORB_N];
} OrbitCache;

static OrbitCache s_cache[WORLD_MAX_CRAFTS];
static Encounter s_enc[2];    // the active craft's, another selected craft's
static int s_step;

void mv_orbit_reset(void) {
    memset(s_cache, 0, sizeof s_cache);
    memset(s_enc, 0, sizeof s_enc);
    s_enc[0].uid = s_enc[1].uid = -1;
}

void mv_orbit_tick(void) { s_step++; }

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
           (isinf(a->a) ? isinf(b->a) : fabs(a->a - b->a) <= SAME_TOL * fabs(a->a)) &&
           fabs(a->e - b->e) <= SAME_TOL &&
           fabs(wrap_angle(a->argp - b->argp)) <= 1e-5;
}

const MvPath *mv_orbit_path(int i, int uid, const Orbit *o, double *slack) {
    OrbitCache *oc = &s_cache[i];
    if (!oc->valid || oc->uid != uid || !same_orbit(&oc->path.o, o)) {
        double soi = g_bodies[o->body].soi;
        oc->valid = 1;
        oc->uid = uid;
        oc->path.o = *o;
        mvg_path_full(&oc->path, o, soi < 1e299 ? soi : SUN_R, oc->pts, MV_ORB_N);
    }
    *slack = memcmp(&oc->path.o, o, sizeof *o) == 0 ? 0.0 : PATH_SLACK;
    return oc->path.n > 1 ? &oc->path : NULL;
}

static void find_encounter(const World *w, const Orbit *o, Encounter *e) {
    double t0 = w->time, tMax, t1 = INFINITY;
    int child = -1;
    Vec2d r, v, cp, cv;
    e->has = 0;
    e->nextCheck = t0 + (isfinite(o->period) ? o->period / 16.0 : 3600.0);
    tMax = orbit_encounter_horizon(o, t0);
    if (!orbit_find_encounter(o, t0, tMax, &child, &e->tEnter) || child <= 0) return;
    orbit_state_at(o, e->tEnter, &r, &v);
    cp = v2d_sub(body_pos(child, e->tEnter), body_pos(o->body, e->tEnter));
    cv = v2d_sub(body_vel(child, e->tEnter), body_vel(o->body, e->tEnter));
    e->has = 1;
    e->child = child;
    e->craftRel = r;
    e->childRel = cp;
    e->path.n = 0;
    e->peAlt = 0.0;
    e->inOk = orbit_from_state(&e->in, child, g_bodies[child].gm, v2d_sub(r, cp), v2d_sub(v, cv), e->tEnter) == 0 &&
              e->in.rp > 0.0;
    if (!e->inOk) return;
    e->peAlt = e->in.rp - g_bodies[child].radius;
    if (e->peAlt < 0.0) {   // only as far as the ground
        t1 = orbit_time_to_radius(&e->in, e->tEnter, g_bodies[child].radius, 0);
        if (t1 < 0.0) t1 = INFINITY;
    }
    mvg_path_time(&e->path, &e->in, e->tEnter, t1, g_bodies[child].soi, e->pts, MV_INNER_N);
}

const Encounter *mv_encounter(const World *w, int i, const Orbit *o) {
    const Craft *c = &w->crafts[i];
    Encounter *e = &s_enc[i == w->active ? 0 : 1];
    // Orbit changing every step (thrust, drag) re-searches at most every few steps:
    // the search walks up to 3 periods and is too slow to run every frame on Old 3DS.
    if (e->uid != c->uid ||
        (!same_orbit(&e->key, o) && s_step - e->lastStep > 3) ||
        ((w->time >= e->nextCheck || (e->has && w->time > e->tEnter)) && s_step - e->lastStep > 8)) {
        e->uid = c->uid;
        e->key = *o;
        e->lastStep = s_step;
        find_encounter(w, o, e);
    }
    return e->has ? e : NULL;
}
