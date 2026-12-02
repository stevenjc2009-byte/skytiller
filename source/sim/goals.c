// goals.c - goal list detection (see goals.h).
#include <math.h>
#include "goals.h"
#include "bodies.h"

unsigned goals_possible(int body) {
    if (body < 0 || body >= BODY_COUNT) return 0;
    unsigned m = 1u << GOAL_ORBIT;
    if (g_bodies[body].hasSurface) m |= (1u << GOAL_LAND) | (1u << GOAL_FLAG);
    return m;
}

int goals_done(const World *w, int body, GoalKind kind) {
    if (body < 0 || body >= BODY_COUNT || (unsigned)kind >= GOAL_KINDS) return 0;
    if ((w->goals[body] >> kind) & 1) return 1;
    if (kind == GOAL_FLAG)   // a flag planted before goals existed (files older than v4) counts
        for (int i = 0; i < w->nflags && i < WORLD_MAX_FLAGS; i++)
            if (w->flags[i].body == body) return 1;
    return 0;
}

int goals_mark(World *w, int body, GoalKind kind, int craftIdx) {
    if (!(goals_possible(body) & (1u << kind)) || ((w->goals[body] >> kind) & 1)) return 0;
    w->goals[body] = (uint8_t)(w->goals[body] | (1u << kind));
    world_push_event(w, EV_GOAL, v2d(0.0, 0.0), v2d(0.0, 0.0), (float)kind, craftIdx, body);
    return 1;
}

void goals_check_orbit(World *w) {
    const Craft *c;
    int body;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return;
    c = &w->crafts[w->active];
    if (!c->alive || c->kind != CRAFT_ROCKET || c->grounded || c->destroyedFlag) return;
    body = c->soi;
    if (body < 0 || body >= BODY_COUNT || goals_done(w, body, GOAL_ORBIT)) return;
    // Closed orbit round this body whose lowest point clears the air and the hills.
    if (c->orbit.body != body || !(c->orbit.e >= 0.0 && c->orbit.e < 1.0)) return;
    if (!isfinite(c->orbit.rp) || !isfinite(c->orbit.ra)) return;
    if (c->orbit.rp > world_safe_radius(body)) goals_mark(w, body, GOAL_ORBIT, w->active);
}

void goals_count(const World *w, int *done, int *total) {
    int b, k, d = 0, t = 0;
    for (b = 0; b < BODY_COUNT; b++)
        for (k = 0; k < GOAL_KINDS; k++)
            if (goals_possible(b) & (1u << k)) { t++; d += goals_done(w, b, (GoalKind)k); }
    if (done) *done = d;
    if (total) *total = t;
}

const char *goals_kind_name(GoalKind kind) {
    static const char *const n[GOAL_KINDS] = { "ORBIT", "LAND", "FLAG" };
    return (unsigned)kind < GOAL_KINDS ? n[kind] : "?";
}
