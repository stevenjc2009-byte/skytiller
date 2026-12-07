// world.c - the flight world: crafts, events, time warp (physics / rails), SOI changes,
// parking of landed crafts, staging and control switching.
#include <string.h>
#include <math.h>
#include "world.h"
#include "physics.h"
#include "staging.h"
#include "bodies.h"
#include "heat.h"
#include "simint.h"
#include "resources.h"
#include "eva.h"
#include "goals.h"
#include "flightlog.h"
#include "dock.h"
#include "debris.h"
#include "collide_craft.h"
#include "remote.h"
#include "world_int.h"
#include "legs.h"
#include "abort.h"

const float world_warp_levels[] = { 1, 2, 3, 4, 10, 50, 100, 500, 1000, 10000, 100000 };
const int world_warp_count = (int)(sizeof world_warp_levels / sizeof world_warp_levels[0]);

#define PARK_FRAMES 30
#define NEAR_M 3000.0   // physics warp: crafts farther than this from the active one are "far"

int g_worldFreezeFar = 1;

int world_new_serial(void) {
    static int serial;
    return ++serial;
}

void world_init(World *w) {
    bodies_init();
    memset(w, 0, sizeof *w);
    w->active = -1;
    w->nextUid = 1;
    w->serial = world_new_serial();
}

void world_push_event(World *w, EventType t, Vec2d pos, Vec2d vel, float size, int craft,
                      int part) {
    WorldEvent *e;
    if (w->nevents >= WORLD_MAX_EVENTS) return;
    // A big crash can destroy dozens of parts in one frame: keep the last slots for
    // the events the player must see (landed, chute torn, SOI change...).
    if ((t == EV_EXPLODE || t == EV_BURNUP) && w->nevents >= WORLD_MAX_EVENTS - 8) return;
    e = &w->events[w->nevents++];
    e->type = t;
    e->pos = pos;
    e->vel = vel;
    e->t = w->time;
    e->size = size;
    e->craft = craft;
    e->part = part;
}

// Radius above which a craft can safely be on rails (no air, clear of the hills).
double world_safe_radius(int body) {
    const Body *b = &g_bodies[body];
    double hills = b->hasSurface ? b->terrainAmp * 1.2 + 500.0 : 0.0;
    return b->radius + (b->atmoHeight > hills ? b->atmoHeight : hills);
}

int world_rails_ok(const World *w, const Craft *c) {
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    return c->thrustNow <= 0.0f && !c->grounded && v2d_len(r) > world_safe_radius(c->soi);
}

int world_put_on_rails(World *w, Craft *c) {
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    Vec2d v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    if (orbit_from_state(&c->orbit, c->soi, g_bodies[c->soi].gm, r, v, w->time) == 0)
        c->onRails = 1;
    return c->onRails;
}

// Tell the player why rails warp just dropped to 1x (active craft only).
static void warp_stopped(World *w, int why) {
    const Craft *a = &w->crafts[w->active];
    world_push_event(w, EV_WARP_STOP, a->pos, a->vel, 0.0f, w->active, why);
}

int world_clamp_warp(const World *w, int level) {
    const Craft *a = NULL;
    int i;
    if (level <= 0) return 0;
    if (level >= world_warp_count) level = world_warp_count - 1;
    if (level <= WORLD_PHYS_WARP_MAX) return level;
    if (w->active >= 0 && w->crafts[w->active].alive) a = &w->crafts[w->active];
    if (!a && !w->net.player) return WORLD_PHYS_WARP_MAX;   // multiplayer: riding / building may warp too
    if (a && !a->onRails && !world_rails_ok(w, a)) return WORLD_PHYS_WARP_MAX;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (i == w->active || !c->alive || c->remote || c->onRails || c->parked) continue;
        if (!world_rails_ok(w, c)) return WORLD_PHYS_WARP_MAX;
    }
    return level;
}

// SOI check after moving: switch the central body (orbit rebuilt if on rails).
static void check_soi(World *w, int i) {
    Craft *c = &w->crafts[i];
    int s = body_soi_at(c->pos, w->time);
    if (s == c->soi) return;
    c->soi = s;
    if (c->onRails) world_put_on_rails(w, c);
    if (i == w->active) world_push_event(w, EV_SOI_CHANGE, c->pos, c->vel, 0.0f, i, s);
}

void world_move_parked(World *w, int i, double dt) {
    Craft *c = &w->crafts[i];
    if (!c->remote) heat_cool_rails(w, i, dt);   // a parked craft cools too (space ambient, as on rails)
    if (dt > 0.0 && !c->remote) {              // power, drills, refinery; a com shift (ore) moves the anchor
        Vec2d p0 = c->pos;
        res_idle_step(w, i, dt);
        c->parkRel = v2d_add(c->parkRel, v2d_sub(c->pos, p0));
    }
    c->pos = v2d_add(body_pos(c->soi, w->time), c->parkRel);
    c->vel = body_vel(c->soi, w->time);
}

// A non-active craft crossing a SOI edge inside one long warp step: walk it to each
// crossing (exit or child encounter, whichever is first and before any dip into the
// air) and switch its SOI there, so it follows the real path. Returns the new start time.
static double rails_cross_soi(World *w, int i, double t0) {
    Craft *c = &w->crafts[i];
    double tEnd = w->time;
    int n;
    for (n = 0; n < 6 && c->alive && c->onRails && tEnd - t0 > 0.5; n++) {
        double ts = -1.0, te, tdip, tev;
        int child, soi0 = c->soi;
        Vec2d r, v;
        tdip = orbit_time_to_radius(&c->orbit, t0, world_safe_radius(c->soi), 0);
        if (c->soi != BODY_SUN) {
            te = orbit_time_to_radius(&c->orbit, t0, g_bodies[c->soi].soi, 1);
            if (te >= t0) ts = te + 0.01;
        }
        if (orbit_find_encounter(&c->orbit, t0, tEnd, &child, &tev) && (ts < 0.0 || tev + 0.01 < ts))
            ts = tev + 0.01;
        if (ts < 0.0 || ts >= tEnd || (tdip >= t0 && tdip < ts)) break;
        w->time = ts;
        orbit_state_at(&c->orbit, ts, &r, &v);
        c->pos = v2d_add(body_pos(c->soi, ts), r);
        c->vel = v2d_add(body_vel(c->soi, ts), v);
        if (!c->remote) heat_cool_rails(w, i, ts - t0);   // after the move: pos and body_pos are both at ts
        check_soi(w, i);   // rebuilds the orbit around the new body, epoch ts
        w->time = tEnd;
        t0 = ts;
        if (c->soi == soi0) break;
    }
    w->time = tEnd;
    return t0;
}

// t0 = world time before this move. A non-active craft that dips into the air or
// hills during a long warp step is left at the entry point (not deep underground).
void world_move_rails(World *w, int i, double t0) {
    Craft *c = &w->crafts[i];
    Vec2d r, v;
    double tq = w->time;
    int dipped = 0;
    if (i != w->active && c->soi >= 0 && tq - t0 > 0.5) {   // long warp step only
        double te;
        t0 = rails_cross_soi(w, i, t0);
        te = orbit_time_to_radius(&c->orbit, t0, world_safe_radius(c->soi), 0);
        if (te >= t0 && te < tq) { tq = te; dipped = 1; }
    }
    orbit_state_at(&c->orbit, tq, &r, &v);
    c->pos = v2d_add(body_pos(c->soi, w->time), r);
    c->vel = v2d_add(body_vel(c->soi, w->time), v);
    if (!c->remote) heat_cool_rails(w, i, tq - t0);   // after the move: pos and body_pos are both at w->time
    if (!c->remote) res_idle_span(w, i, t0, tq);    // power, refinery, fuel cells over the warp step
    if (c->needSplit) {   // the Sun's heat burned parts off on the way: warp ends for the flown craft
        c->onRails = 0;
        if (i == w->active) w->warpIndex = 0;
        world_split(w, i, NULL);
        if (!c->alive) return;
    }
    check_soi(w, i);
    if (c->alive && c->onRails && i != w->active && (dipped || v2d_len(r) < world_safe_radius(c->soi)))
        c->onRails = 0; // non-active craft entering air / hills: back to physics
}

// Physics warp (2x-4x): crafts far from the active one that are landed or in a safe orbit
// are frozen (parked) / put on rails now, and an already parked / railed far craft is moved
// once per frame over the whole span instead of once per sub-step. defer[] holds the
// craft uid for those (0 = move every sub-step). The active craft is never touched.
static void freeze_far(World *w, int *defer) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    int k;
    for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
        Craft *c = &w->crafts[k];
        defer[k] = 0;
        if (!a || k == w->active || !c->alive || c->remote || !g_worldFreezeFar) continue;
        if (v2d_len(v2d_sub(c->pos, a->pos)) <= NEAR_M) continue;
        if (!c->parked && !c->onRails) {
            if (c->grounded && c->kind != CRAFT_ASTRONAUT && fabs(c->angv) < 0.05 &&
                v2d_len(v2d_sub(c->vel, body_vel(c->soi, w->time))) < 0.5) {
                c->parked = 1;   // landed and still, far away: freeze it
                c->parkRel = v2d_sub(c->pos, body_pos(c->soi, w->time));
                world_move_parked(w, k, 0.0);
            } else if (world_rails_ok(w, c)) {
                world_put_on_rails(w, c);
            }
        }
        if (c->parked || c->onRails) defer[k] = c->uid;
    }
}

// span = seconds a deferred craft moves when it finally does (last sub-step: all of them).
static void phys_tick(World *w, double dt, const int *defer, int last, double span) {
    int list[WORLD_MAX_CRAFTS], n = 0, k;
    double t = w->time;
    for (k = 0; k < WORLD_MAX_CRAFTS; k++)
        if (w->crafts[k].alive) list[n++] = k;
    for (k = 0; k < n; k++) {
        Craft *c = &w->crafts[list[k]];
        if (!c->alive) continue;
        if (list[k] == w->active) {
            c->parked = 0;
            c->onRails = 0;
        }
        if (c->parked || c->onRails) continue;
        if (c->remote) remote_step(w, list[k], t, dt);   // another player's: its owner runs the physics
        else physics_step(w, list[k], t, dt);
    }
    w->time = t + dt;
    debris_step(w, dt);        // the loose pieces of earlier steps; new ones below start at w->time
    for (k = 0; k < n; k++)
        if (w->crafts[list[k]].alive && w->crafts[list[k]].needSplit) world_split(w, list[k], NULL);
    for (k = 0; k < n; k++) abort_drop_spent(w, list[k]);
    for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
        Craft *c = &w->crafts[k];
        if (!c->alive) continue;
        if (c->dockLock > 0.0f) c->dockLock -= (float)dt;
        if (defer[k] && defer[k] == c->uid && (c->parked || c->onRails)) {
            if (!last) continue;
            if (c->parked) world_move_parked(w, k, span);
            else world_move_rails(w, k, w->time - span);
            continue;
        }
        if (c->parked) { world_move_parked(w, k, dt); continue; }
        if (c->onRails) {
            world_move_rails(w, k, t);
            if (dock_keep_physics(w, k) || collide_craft_keep_physics(w, k) || remote_near(w, k)) c->onRails = 0;   // near the active craft's port: physics from now
            continue;
        }
        check_soi(w, k);
        if (c->remote) continue;   // parking and rails are its owner's choice
        if (k == w->active) {
            Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
            Vec2d v = v2d_sub(c->vel, body_vel(c->soi, w->time));
            orbit_from_state(&c->orbit, c->soi, g_bodies[c->soi].gm, r, v, w->time);
        } else if (c->grounded && c->restFrames >= PARK_FRAMES && fabs(c->angv) < 0.005 &&
                   v2d_len(v2d_sub(c->vel, body_vel(c->soi, w->time))) < 0.05) {
            // restFrames stays high after a landing; park only while it is really still
            c->parked = 1;
            c->parkRel = v2d_sub(c->pos, body_pos(c->soi, w->time));
            world_move_parked(w, k, 0.0);
        } else if (world_rails_ok(w, c) && !dock_keep_physics(w, k) && !collide_craft_keep_physics(w, k) && !remote_near(w, k)) {
            world_put_on_rails(w, c);
        }
    }
    dock_check(w);             // two free ports meeting slowly join their crafts (dock.c)
    collide_craft_step(w, dt); // craft against craft: impulses, broken parts (collide_craft.c)
    eva_climb_update(w, dt);   // after every craft (and parked hosts) has moved
}

static void rails_tick(World *w, double span) {
    Craft *a = (w->active >= 0 && w->crafts[w->active].alive) ? &w->crafts[w->active] : NULL;   // NULL: multiplayer only
    double t = w->time, dropTo;
    int k, why = WARP_WHY_ATMOSPHERE;
    if (a && !a->onRails && !world_put_on_rails(w, a)) {
        w->warpIndex = 0;
        warp_stopped(w, WARP_WHY_ORBIT);
        return;
    }
    debris_clear(w);   // broken pieces do not survive time jumps
    for (k = 0; k < WORLD_MAX_CRAFTS; k++) {   // every free-flying craft joins the rails before time jumps
        Craft *c = &w->crafts[k];
        if (c->alive && !c->remote && !c->parked && !c->onRails && world_rails_ok(w, c)) world_put_on_rails(w, c);
    }
    dropTo = a ? world_next_stop(a, t, span, &why) : -1.0;   // atmosphere / hills, SOI exit, encounters
    if (dropTo >= 0.0) {
        span = dropTo - t;
        if (span < 0.0) span = 0.0;
        w->warpIndex = 0;
        warp_stopped(w, why);
    }
    w->time = t + span;
    for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
        Craft *c = &w->crafts[k];
        if (!c->alive) continue;
        if (c->parked) world_move_parked(w, k, span);
        else if (c->onRails) world_move_rails(w, k, t);
        else if (c->remote) remote_coast(w, k, t);
    }
    if (a && w->warpIndex == 0 && a->alive) a->onRails = 0;
}

void world_step(World *w, double dt) {
    int level = world_clamp_warp(w, w->warpIndex), i;
    w->warpIndex = level;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)   // debug toggles: my active craft only, never a partner's
        w->crafts[i].cheat = (i == w->active && !w->crafts[i].remote) ? w->dbgCheat : 0;
    if (level <= WORLD_PHYS_WARP_MAX) {
        int mult = (int)world_warp_levels[level];
        int defer[WORLD_MAX_CRAFTS];
        if (mult > 1) freeze_far(w, defer);
        else memset(defer, 0, sizeof defer);
        for (i = 0; i < mult; i++) phys_tick(w, dt, defer, i == mult - 1, dt * (double)mult);
    } else {
        rails_tick(w, dt * (double)world_warp_levels[level]);
    }
    world_cull(w);
    goals_check_orbit(w);
    flightrec_step(w);
}

void world_stage(World *w) {
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return;
    staging_fire(w, w->active);
}

void world_set_active(World *w, int idx) {
    Craft *c;
    if (idx < 0 || idx >= WORLD_MAX_CRAFTS || !w->crafts[idx].alive || w->crafts[idx].remote) return;
    if (idx != w->active) world_release_controls(w);
    c = &w->crafts[idx];
    w->active = idx;
    if (c->parked) {
        legs_unbury(c, w->time);   // parked by a game with shorter legs
        c->parked = 0;
        c->restFrames = 100000;
    }
}
