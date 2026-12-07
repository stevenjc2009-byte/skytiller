// debugmenu_net.c - see debugmenu_net.h.
#include "debugmenu_net.h"
#include <math.h>
#include "../sim/launchsite.h"
#include "../sim/terrain.h"

#define PAD_BEFORE_M 1500.0   // runway (1200 m) + its 200 m blend + a little, on the -angle side of pad 0
#define PAD_AFTER_M 300.0     // the last pad's half width (40 m) + 200 m blend + a little

int dbg_own_craft(const World *w, int slot) {
    return slot >= 0 && slot < WORLD_MAX_CRAFTS && w->crafts[slot].alive && !w->crafts[slot].remote;
}

// At rest on Earth's launch pads or runway (the zone dbg_pad_zone knows).
int dbg_on_pad(const World *w, const Craft *c) {
    Vec2d r;
    if (c->soi != BODY_EARTH || !(c->grounded || c->parked)) return 0;
    r = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(BODY_EARTH, w->time));
    return dbg_pad_zone(BODY_EARTH, atan2(r.y, r.x));
}

DebrisWhy dbg_debris_why(const World *w, int slot) {
    if (slot < 0 || slot >= WORLD_MAX_CRAFTS) return DC_NOT_A_CRAFT;
    return debris_classify_slot(w, slot, dbg_on_pad(w, &w->crafts[slot]));
}

// CLEAR ALL DEBRIS takes what debris_classify says is debris (debris_class.h), of my own crafts only.
int dbg_may_clear(const World *w, int slot) {
    return dbg_own_craft(w, slot) && debris_is_junk(dbg_debris_why(w, slot));
}

int dbg_debris_tally(const World *w, int tally[DC_COUNT]) {
    int i, n = 0;
    for (i = 0; i < DC_COUNT; i++) tally[i] = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        DebrisWhy y = dbg_debris_why(w, i);
        tally[y]++;
        if (debris_is_junk(y) && dbg_own_craft(w, i)) n++;
    }
    return n;
}

int dbg_foreign_parts(const World *w, const Craft *c) {
    int k;
    if (!w->net.player) return 0;
    for (k = 0; k < c->nparts; k++)
        if (c->parts[k].owner && c->parts[k].owner != w->net.player) return 1;
    return 0;
}

const char *dbg_refusal(const World *w, int cmd, int turningOn, const DbgNet *n) {
    if (!n || !n->online) return NULL;
    switch (cmd) {
    case DBGC_TELEPORT:
        if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) return "NO ACTIVE CRAFT";
        if (w->crafts[w->active].remote) return "NOT YOUR CRAFT";
        if (dbg_foreign_parts(w, &w->crafts[w->active])) return "ANOTHER PLAYER'S PARTS ON BOARD";
        if (n->railsLocked) return "STOP TIME WARP FIRST";
        if (n->raceMine) return "NOT DURING YOUR RACE";
        return NULL;
    case DBGC_FUEL:
    case DBGC_HEAT:
        return turningOn && n->raceMine ? "NOT DURING YOUR RACE" : NULL;
    default:   // CLEAR ALL DEBRIS only ever takes my own (dbg_may_clear); AUTOPILOT is only my own offer on the map
        return NULL;
    }
}

int dbg_remote_near(const World *w, Vec2d p, double dist) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        if (o->alive && o->remote && v2d_len(v2d_sub(o->pos, p)) < dist + (double)o->halfExtent) return 1;
    }
    return 0;
}

int dbg_pad_zone(int body, double ang) {
    double lo, hi, a, R;
    if (body != BODY_EARTH) return 0;
    R = g_bodies[BODY_EARTH].radius;
    lo = TERRAIN_PAD_ANGLE - PAD_BEFORE_M / R;
    // The last pad: pad 3 on the old ground, berth 4 (the joint pad's second space, 100 m on) on the sites ground.
    // terrain_pad_angle() stops at the last one of whichever ground is set, so asking for the last berth serves both.
    hi = terrain_pad_angle(LAUNCHSITE_BERTHS - 1) + PAD_AFTER_M / R;
    a = ang - TERRAIN_PAD_ANGLE;
    while (a > 3.14159265358979323846) a -= 2.0 * 3.14159265358979323846;
    while (a < -3.14159265358979323846) a += 2.0 * 3.14159265358979323846;
    a += TERRAIN_PAD_ANGLE;
    return a >= lo && a <= hi;
}

int dbg_clear_debris(World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (dbg_may_clear(w, i)) { w->crafts[i].alive = 0; n++; }
    return n;
}
