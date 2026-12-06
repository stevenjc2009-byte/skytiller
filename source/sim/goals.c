// goals.c - goal list detection (see goals.h).
#include <math.h>
#include "goals.h"
#include "bodies.h"
#include "dock_ships.h"
#include "resources.h"

unsigned goals_possible(int body) {
    if (body < 0 || body >= BODY_COUNT) return 0;
    unsigned m = (1u << GOAL_ORBIT) | (1u << GOAL_TRANSMIT) | (1u << GOAL_DOCK);
    if (g_bodies[body].hasSurface) m |= (1u << GOAL_LAND) | (1u << GOAL_FLAG) | (1u << GOAL_DRIVE);
    if (body == BODY_EARTH) m |= (1u << GOAL_SPLASH) | (1u << GOAL_ALT);
    else m |= 1u << GOAL_RETURN;   // Earth is home
    return m;
}

int goals_done(const World *w, int body, GoalKind kind) {
    if (body < 0 || body >= BODY_COUNT || (unsigned)kind >= GOAL_KINDS) return 0;
    if ((w->goals[body] >> kind) & 1) return 1;
    if (kind == GOAL_FLAG)   // a flag planted before goals existed (files older than v4) counts
        for (int i = 0; i < w->nflags && i < WORLD_MAX_FLAGS; i++)
            if (w->flags[i].body == body && !w->flags[i].noGoal) return 1;
    return 0;
}

int goals_mark(World *w, int body, GoalKind kind, int craftIdx) {
    // a craft moved by the debug menu ticks nothing
    if (craftIdx >= 0 && craftIdx < WORLD_MAX_CRAFTS && w->crafts[craftIdx].teleported) return 0;
    if (!(goals_possible(body) & (1u << kind)) || ((w->goals[body] >> kind) & 1)) return 0;
    w->goals[body] = (uint16_t)(w->goals[body] | (1u << kind));
    world_push_event(w, EV_GOAL, v2d(0.0, 0.0), v2d(0.0, 0.0), (float)kind, craftIdx, body);
    return 1;
}

// Closed orbit round its body whose lowest point clears the air and the hills.
static int stable_orbit(const Craft *c) {
    int body = c->soi;
    if (c->grounded || c->parked || body < 0 || body >= BODY_COUNT) return 0;
    if (c->orbit.body != body || !(c->orbit.e >= 0.0 && c->orbit.e < 1.0)) return 0;
    if (!isfinite(c->orbit.rp) || !isfinite(c->orbit.ra)) return 0;
    return c->orbit.rp > world_safe_radius(body);
}

// An antenna that is fully open, on a craft with charge and nobody aboard.
static int transmitting(const Craft *c) {
    int i;
    if (c->crew > 0 || !res_powered(c)) return 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (g_parts[p->def].kind == PK_ANTENNA && !(p->state & PS_DESTROYED) &&
            (p->state & PS_DEPLOYED) && p->anim >= 1.0f) return 1;
    }
    return 0;
}

static int own_rocket(const Craft *c) {
    return c->alive && !c->remote && c->kind == CRAFT_ROCKET && !c->destroyedFlag && !c->teleported;
}

void goals_check_orbit(World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        // only the active craft and crafts on rails keep their orbit up to date
        if (!own_rocket(c)) continue;
        if (c->soi == BODY_EARTH && !((w->goals[BODY_EARTH] >> GOAL_ALT) & 1) &&
            v2d_len(v2d_sub(c->pos, body_pos(BODY_EARTH, w->time))) >
                g_bodies[BODY_EARTH].radius + (double)g_bodies[BODY_EARTH].atmoHeight)
            goals_mark(w, BODY_EARTH, GOAL_ALT, i);
        if ((i != w->active && !c->onRails) || !stable_orbit(c)) continue;
        dock_ships_mark(c, 1u << c->soi);
        if (i == w->active) goals_mark(w, c->soi, GOAL_ORBIT, i);
        if (!goals_done(w, c->soi, GOAL_TRANSMIT) && transmitting(c)) goals_mark(w, c->soi, GOAL_TRANSMIT, i);
    }
}

void goals_landed(World *w, int ci, int afloat) {
    Craft *c = &w->crafts[ci];
    uint32_t been;
    int b;
    if (!own_rocket(c)) return;
    dock_ships_mark(c, 1u << c->soi);   // a sea counts too
    goals_mark(w, c->soi, afloat ? GOAL_SPLASH : GOAL_LAND, ci);
    if (c->soi != BODY_EARTH) return;
    been = dock_ships_been(c, w->net.player);
    for (b = 0; b < BODY_COUNT; b++)
        if ((been >> b) & 1) goals_mark(w, b, GOAL_RETURN, ci);   // not possible for Earth: no tick
}

int goals_ride_docked(World *w, int ci, int player) {
    const Craft *c = &w->crafts[ci];
    int i, q;
    if (c->teleported) return 0;   // moved by the debug menu: counts for nothing
    for (i = 0; i < c->nparts; i++) {
        q = c->parts[i].dockWith - 1;
        if (q < 0 || q >= c->nparts || c->parts[i].owner != player || c->parts[q].owner == player) continue;
        return goals_mark(w, c->soi, GOAL_DOCK, -1);
    }
    return 0;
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
    static const char *const n[GOAL_KINDS] = { "ORBIT", "LAND", "FLAG", "SEND", "HOME", "SPLASH", "DOCK", "SPACE", "DRIVE" };
    return (unsigned)kind < GOAL_KINDS ? n[kind] : "?";
}
