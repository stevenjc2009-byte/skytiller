// worldsave_io.c - save payload, version 2+: every field written one by one, little
// endian, fixed width, so the file never depends on struct layout or padding.
// One function per struct does both directions (s->rd), so writer and reader can
// never disagree on the order.
//
// ADDING A FIELD: bump WSFMT_VERSION (worldsave_fmt.h) to N, then append at the END
// of the struct's io function:
//     if (s->ver >= N) io_f32(s, &c->newField); else if (s->rd) c->newField = DEFAULT;
// Older files then load with the default (structs start zeroed, so a 0 default needs
// no else). Never reorder or remove existing lines.
#include <string.h>
#include "worldsave_int.h"
#include "../sim/goals.h"
#include "../sim/fairing.h"
#include "../sim/part_flip.h"
#include "../sim/blueprint.h"
#include "../sim/runway.h"
#include "../sim/legs.h"
#include "../sim/terrain.h"
#include "../sim/launchsite.h"

void ws_put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}
uint32_t ws_get32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// k bytes at the stream position, or NULL (counting, or past the end: err set).
static unsigned char *at(WsIo *s, size_t k) {
    unsigned char *q;
    if (s->err) return NULL;
    if (k > s->cap - s->n) { s->err = WSF_SHORT; return NULL; }
    q = s->p ? s->p + s->n : NULL;
    s->n += k;
    return q;
}

static void io_u32(WsIo *s, uint32_t *v) {
    unsigned char *q = at(s, 4);
    if (!q) return;
    if (s->rd) *v = ws_get32(q); else ws_put32(q, *v);
}
static void io_int(WsIo *s, int *v) {
    uint32_t u = (uint32_t)*v;
    io_u32(s, &u);
    if (s->rd) *v = (int)(int32_t)u;
}
static void io_u8(WsIo *s, uint8_t *v) {
    unsigned char *q = at(s, 1);
    if (!q) return;
    if (s->rd) *v = q[0]; else q[0] = *v;
}
static void io_i8(WsIo *s, int8_t *v) {
    uint8_t u = (uint8_t)*v;
    io_u8(s, &u);
    if (s->rd) *v = (int8_t)u;
}
static void io_f32(WsIo *s, float *v) {
    uint32_t u;
    memcpy(&u, v, 4);
    io_u32(s, &u);
    if (s->rd) memcpy(v, &u, 4);
}
static void io_f64(WsIo *s, double *v) {
    uint64_t u;
    uint32_t lo, hi;
    memcpy(&u, v, 8);
    lo = (uint32_t)u; hi = (uint32_t)(u >> 32);
    io_u32(s, &lo);
    io_u32(s, &hi);
    if (s->rd) { u = (uint64_t)lo | ((uint64_t)hi << 32); memcpy(v, &u, 8); }
}
static void io_v2d(WsIo *s, Vec2d *v) { io_f64(s, &v->x); io_f64(s, &v->y); }
static void io_v2f(WsIo *s, Vec2f *v) { io_f32(s, &v->x); io_f32(s, &v->y); }

// String: length byte + bytes; a longer stored string is cut to fit.
static void io_str(WsIo *s, char *str, size_t size) {
    uint8_t len = 0;
    if (!s->rd) while (len < size - 1 && len < 255 && str[len]) len++;
    io_u8(s, &len);
    for (unsigned i = 0; i < len; i++) {
        uint8_t ch = (uint8_t)(i < size - 1 ? str[i] : 0);
        io_u8(s, &ch);
        if (s->rd && i < size - 1) str[i] = (char)ch;
    }
}

// Element count of an array: refuses a stored count above what this build holds.
static int io_count(WsIo *s, int n, int max) {
    io_int(s, &n);
    if (!s->err && (n < 0 || n > max)) s->err = WSF_RANGE;
    return s->err ? 0 : n;
}

static void io_part(WsIo *s, Part *p) {
    io_u8(s, &p->def); io_i8(s, &p->parent); io_u8(s, &p->attach); io_u8(s, &p->flip);
    io_f32(s, &p->x); io_f32(s, &p->y);
    io_i8(s, &p->stage); io_u8(s, &p->state);
    io_f32(s, &p->fuel); io_f32(s, &p->temp); io_f32(s, &p->anim); io_f32(s, &p->aux);
    io_f32(s, &p->exposed); io_f32(s, &p->heatFlux); io_f32(s, &p->attOff);
    // v4 (2026-12-02): resized tanks / fairing shell halves and the tank start fill
    if (s->ver >= WSFMT_V_SIZES) { io_f32(s, &p->sizeW); io_f32(s, &p->sizeH); io_f32(s, &p->emptyFrac); }
    // v6: docking (GAME-3): turned part, docked partner port, crew in this pod (older: 0 = none)
    if (s->ver >= WSFMT_V_DOCK) { io_u8(s, &p->inv); io_u8(s, &p->dockWith); io_u8(s, &p->seated); }
    // v7: which docked ship it belongs to (older: wsio_upgrade)
    if (s->ver >= WSFMT_V_GOALS2) io_u8(s, &p->ship);
    // v8: rocket paint (older: unpainted)
    if (s->ver >= WSFMT_V_PAINT) io_u8(s, &p->paint);
    if (s->rd) part_size_normalise(p);   // a tank resized before 12-06 goes back to its catalogue size
    // before v10 a stack flip was a left-right mirror; a flying half of a pre-v4 fairing (PS_HALF, still the base def
    // here: wsio_upgrade makes it a shell part later) keeps its flip, that is the side it sits on
    if (s->rd && !(p->state & PS_HALF) && flip_legacy_clear(FLIPSRC_WORLD, s->ver)) flip_clear_part(p);
}

static void io_orbit(WsIo *s, Orbit *o) {
    io_int(s, &o->body); io_f64(s, &o->gm); io_f64(s, &o->a); io_f64(s, &o->e);
    io_f64(s, &o->argp); io_int(s, &o->dir); io_f64(s, &o->epoch); io_f64(s, &o->meanAnom0);
    io_f64(s, &o->p); io_f64(s, &o->rp); io_f64(s, &o->ra); io_f64(s, &o->period);
}

static void io_rec(WsIo *s, FlightRec *r) {
    io_int(s, &r->flown); io_int(s, &r->flying); io_int(s, &r->body); io_f64(s, &r->ang);
    io_f64(s, &r->t0); io_f64(s, &r->topAlt); io_f64(s, &r->topSpeed); io_f64(s, &r->longest);
    io_f64(s, &r->farLand); io_int(s, &r->by);
}

// The ships docked on a craft, as many as its parts use.
static void io_ships(WsIo *s, Craft *c) {
    int n = 0;
    if (!s->rd)   // a craft with a bad part count is refused by io_count, but must not be walked past parts[] on the way
        for (int i = 0; i < c->nparts && i < CRAFT_MAX_PARTS; i++)
            if (c->parts[i].ship > n) n = c->parts[i].ship;
    n = io_count(s, n, CRAFT_SHIPS);
    for (int i = 0; i < n; i++) {
        DockShip *d = &c->ships[i];
        io_str(s, d->name, sizeof d->name); io_u32(s, &d->been); io_rec(s, &d->rec);
    }
}

static void io_craft(WsIo *s, Craft *c) {
    int kind = (int)c->kind;
    io_int(s, &c->alive);
    io_int(s, &kind);
    if (s->rd) c->kind = (CraftKind)kind;
    io_int(s, &c->uid);
    io_str(s, c->name, sizeof c->name);
    int np = io_count(s, c->nparts, CRAFT_MAX_PARTS);
    if (s->rd) c->nparts = np;   // writing never touches the structs
    for (int i = 0; i < np; i++) io_part(s, &c->parts[i]);
    io_v2d(s, &c->pos); io_v2d(s, &c->vel); io_f64(s, &c->rot); io_f64(s, &c->angv);
    io_f32(s, &c->mass); io_f32(s, &c->inertia); io_v2f(s, &c->com); io_f32(s, &c->halfExtent);
    io_int(s, &c->soi); io_int(s, &c->onRails); io_orbit(s, &c->orbit); io_int(s, &c->grounded);
    io_f32(s, &c->throttle); io_int(s, &c->sas); io_f32(s, &c->rotInput);
    io_int(s, &c->nextStage); io_int(s, &c->crew); io_f32(s, &c->evaFuel);
    io_int(s, &c->evaWalkDir); io_f32(s, &c->maxG); io_int(s, &c->destroyedFlag);
    io_int(s, &c->parked); io_v2d(s, &c->parkRel); io_int(s, &c->needSplit);
    io_int(s, &c->restFrames); io_f32(s, &c->thrustNow); io_f32(s, &c->altitude);
    // v3: power / RCS / SAS hold (older files: zero = SAS_HOLD, RCS off, no flow)
    if (s->ver >= 3) {
        io_int(s, &c->sasMode); io_int(s, &c->rcsOn); io_f32(s, &c->rcsX); io_f32(s, &c->rcsY);
        io_f32(s, &c->ecIn); io_f32(s, &c->ecOut); io_int(s, &c->resWhy);
    }
    // v6 only: the docked-on craft's name (one slot; v7 keeps one per ship, see wsio_upgrade)
    if (s->ver == WSFMT_V_DOCK) io_str(s, c->ships[0].name, sizeof c->ships[0].name);
    // v7 (goals): bodies visited, the flight records and the docked ships (older files: none yet)
    if (s->ver >= WSFMT_V_GOALS2) { io_u32(s, &c->been); io_rec(s, &c->rec); io_ships(s, c); }
    // v8: moved by the debug menu (older files: no craft was marked)
    if (s->ver >= WSFMT_V_TELEPORT) io_int(s, &c->teleported); else if (s->rd) c->teleported = 0;
    // v8 (NEW-8): metres driven on one body for its DRIVE goal (older files: none yet)
    if (s->ver >= WSFMT_V_DRIVE) { io_f32(s, &c->driveM); io_int(s, &c->driveBody); }
    // v9: the KEEP mark, stored as 0 / 1 (older files: not marked)
    if (s->ver >= WSFMT_V_KEEP) {
        int keep = c->keepUid != 0 && c->keepUid == c->uid;
        io_int(s, &keep);
        if (s->rd) c->keepUid = keep ? c->uid : 0;
    } else if (s->rd) c->keepUid = 0;
}

// Files before v3 kept no charge, monopropellant or ore in Part.fuel (those parts held 0):
// command parts and batteries start full of charge, mono tanks full, ore bins empty.
static void upgrade_craft(Craft *c) {
    int i;
    if (c->nparts < 0 || c->nparts > CRAFT_MAX_PARTS) return;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        PartContent pc = part_content(p->def);
        if (pc == PC_EC || pc == PC_MONO || pc == PC_ORE) p->fuel = part_start_fill(p->def);
    }
}

// Files before v4: a fairing part carried its own shell (Part.aux = height, PS_HALF = a flying
// half). It becomes a base plus two shell halves of that height (fairing.c); the craft's mass
// centre moves a little, so it is recomputed (a parked craft keeps its place on the ground).
static void upgrade_fairings(Craft *c, int design) {
    Vec2d p0 = c->pos;
    if (c->nparts < 0 || c->nparts > CRAFT_MAX_PARTS || !fairing_upgrade(c, design)) return;
    if (design) { blueprint_layout(c); return; }
    if (!c->alive) return;
    craft_recompute(c);
    if (c->parked) c->parkRel = v2d_add(c->parkRel, v2d_sub(c->pos, p0));
}

// v6 kept the name of the last craft docked on: the half of the last part (dock_merge puts it last) is that ship.
static void upgrade_ships(Craft *c) {
    int i, k, moved, last = c->nparts - 1;
    if (!c->ships[0].name[0]) return;
    if (last >= 0) c->parts[last].ship = 1;
    do {
        moved = 0;
        for (i = 0; i < c->nparts; i++) {
            k = c->parts[i].parent;
            if (k < 0 || k >= c->nparts || c->parts[i].ship == c->parts[k].ship) continue;
            c->parts[i].ship = c->parts[k].ship = 1;
            moved = 1;
        }
    } while (moved);
    if (c->parts[0].ship || last < 0) {   // one tree: nothing is docked any more
        for (i = 0; i < c->nparts; i++) c->parts[i].ship = 0;
        memset(&c->ships[0], 0, sizeof c->ships[0]);
    }
}

// v1 files come through the raw-struct decoder (worldsave_v1.c), which cannot clear the old left-right stack flips the
// way io_part does for v2..v9. Same rule: a flying fairing half (PS_HALF) keeps its flip. Runs before upgrade_fairings
// turns those halves into shell parts.
static void v1_clear_flips(Craft *c) {
    int i;
    for (i = 0; i < c->nparts && i < CRAFT_MAX_PARTS; i++)
        if (!(c->parts[i].state & PS_HALF)) flip_clear_part(&c->parts[i]);
}

void wsio_upgrade(Craft *bp, World *w, int ver) {
    int i;
    if (ver == 1 && flip_legacy_clear(FLIPSRC_WORLD, ver)) {
        v1_clear_flips(bp);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) v1_clear_flips(&w->crafts[i]);
    }
    if (ver < 3) {
        upgrade_craft(bp);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) upgrade_craft(&w->crafts[i]);
    }
    if (ver < WSFMT_V_SIZES) {
        upgrade_fairings(bp, 1);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) upgrade_fairings(&w->crafts[i], 0);
    }
    if (ver == WSFMT_V_DOCK) {
        upgrade_ships(bp);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) upgrade_ships(&w->crafts[i]);
    }
    {   // seat the ships on the ground of the save's own pads, then give back the ones in play
        int live = terrain_pads(), liveSites = terrain_sites();
        launchsite_set_ground(w, 0);                    // sites ground when it has a site
        if (ver < WSFMT_V_DRIVE) runway_reseat_old(w);   // v8: the runway changed the ground beside the pad
        // legs reach further since 2026-12-03 (no new field, so every version): no feet left in the ground
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) legs_unbury(&w->crafts[i], w->time);
        if (liveSites) terrain_set_sites(1); else terrain_set_pads(live);
    }
}

static void io_flag(WsIo *s, Flag *f) {
    io_int(s, &f->body); io_f64(s, &f->ang); io_str(s, f->label, sizeof f->label);
    // v8: planted by a debug-moved astronaut (older files: an ordinary flag)
    if (s->ver >= WSFMT_V_TELEPORT) io_u8(s, &f->noGoal); else if (s->rd) f->noGoal = 0;
}

// Events are per-frame and never saved (a loaded world starts with none).
static void io_world(WsIo *s, World *w) {
    int n;
    io_f64(s, &w->time);
    n = io_count(s, WORLD_MAX_CRAFTS, WORLD_MAX_CRAFTS);
    for (int i = 0; i < n; i++) io_craft(s, &w->crafts[i]);
    io_int(s, &w->active);
    n = io_count(s, w->nflags, WORLD_MAX_FLAGS);
    if (s->rd) w->nflags = n;
    for (int i = 0; i < n; i++) io_flag(s, &w->flags[i]);
    io_int(s, &w->warpIndex);
    io_int(s, &w->nextUid);
    // v4: goal list progress, one byte per body (older files: nothing done yet)
    if (s->ver >= 4) {
        n = io_count(s, BODY_COUNT, BODY_COUNT);
        for (int i = 0; i < n; i++) {
            uint8_t lo = (uint8_t)w->goals[i];   // the first 8 kinds
            io_u8(s, &lo);
            if (s->rd) w->goals[i] = (uint16_t)(lo & goals_possible(i));   // junk bits never count
            if (s->rd && s->ver < WSFMT_V_GOALS2) w->goals[i] &= GOALS_V4_MASK;   // kinds that did not exist yet
        }
    }
    // v8 (NEW-8): the goal kinds past the first 8 (DRIVE), one more byte per body (older files: not done)
    if (s->ver >= WSFMT_V_DRIVE) {
        n = io_count(s, BODY_COUNT, BODY_COUNT);
        for (int i = 0; i < n; i++) {
            uint8_t hi = (uint8_t)(w->goals[i] >> 8);
            io_u8(s, &hi);
            if (s->rd) w->goals[i] = (uint16_t)((w->goals[i] | (unsigned)hi << 8) & goals_possible(i));
        }
    }
    // v8: the player's own name for this flight in the saves list (older files: none)
    if (s->ver >= 8) io_str(s, w->saveName, sizeof w->saveName);
    // v8: the launch pad (older files: 0 = flown with the one pad, ground as it was)
    if (s->ver >= WSFMT_V_PAD) {
        io_u8(s, &w->pad);
        if (s->rd && w->pad > TERRAIN_MAX_PADS) w->pad = 0;
    }
    // v11: the launch site and slot (launchsite.h). Older files: 0 = before sites, ground as it was (by pad)
    if (s->ver >= WSFMT_V_SITE) {
        io_u8(s, &w->site);
        io_u8(s, &w->slot);
        if (s->rd && (!launchsite_valid(w->site) || !launchsite_slot_valid(w->site, w->slot))) w->site = w->slot = 0;
    }
}

void wsio_payload(WsIo *s, Craft *bp, World *w) {
    io_craft(s, bp);
    io_world(s, w);
}
