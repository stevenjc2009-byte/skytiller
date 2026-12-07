// net_craft.c - a whole craft / its pose as bytes (net_craft.h). Host-compilable, plain C99.
//
// Compact own codec (not the save format). Position and velocity go out relative to the SOI body at
// world time t; the reader puts them back on the body and REBUILDS what can be rebuilt:
//   rebuilt: mass, inertia, halfExtent, PS_SHIELDED (craft_recompute), orbit (orbit_from_state at t;
//   on rails it is the state, off rails a display copy), parkRel (= relative position), pos / vel
//   absolute, Part.exposed (1.0, the physics step sets it), alive (always 1).
//   needSplit = 0 (writer refuses a craft that still has one), PS_DESTROYED (writer refuses; the
//   world compacts them in the same step, so nothing real is lost).
// Left out, all transient and zeroed on read: rotInput, rcsX, rcsY, evaWalkDir (the owner's
//   controls: the next owner starts with the stick at rest), evaClimb / evaHost / evaPart / evaS /
//   evaLock (a ladder grip does not travel; saves drop it too), resCarry, cellDebt (under a gram),
//   floating (the next physics step sets it), dockLock, ncGroup, ncTime, shatterKick
//   (craft-vs-craft bookkeeping local to one World).
// What the ship has done (been, rec) and the ships docked on it go along: whoever runs it next keeps them.
// Saved in the bytes, though pure display values: ecIn, ecOut, resWhy, altitude, thrustNow, maxG
//   (so a new owner's HUD does not jump). Nothing in a Craft is a per-player selection (target,
//   camera): those live in the scene, not here.
#include <math.h>
#include <string.h>
#include "net/net_craft.h"
#include "net/net_proto.h"
#include "sim/bodies.h"
#include "sim/debris_class.h"
#include "sim/dock_ships.h"
#include "sim/paint.h"
#include "sim/resources.h"

#define NC_FMT 3                // 1 had no records and no docked ships, 2 no paint: both still read
enum { CF_RAILS = 1, CF_PARKED = 2, CF_GROUNDED = 4, CF_SAS = 8, CF_RCS = 16, CF_DESTROYED = 32, CF_KEEP = 64 };   // KEEP: NET_PROTO_VER 4
enum { PM_FUEL = 1, PM_ANIM = 2, PM_AUX = 4, PM_OFF = 8, PM_SW = 16, PM_SH = 32, PM_EMPTY = 64, PM_HEAT = 128 };
#define NC_MAX_SPEED 1e7        // m/s relative to the SOI body
#define NC_MAX_DIST 1e14        // m from the SOI body

static int in(double v, double lo, double hi) { return v >= lo && v <= hi; }   // false for NaN

static void w_part(NetW *w, const Part *p) {
    unsigned mask = 0;
    mask |= p->fuel != 0.0f ? PM_FUEL : 0;
    mask |= p->anim != 0.0f ? PM_ANIM : 0;
    mask |= p->aux != 0.0f ? PM_AUX : 0;
    mask |= p->attOff != 0.0f ? PM_OFF : 0;
    mask |= p->sizeW != 0.0f ? PM_SW : 0;
    mask |= p->sizeH != 0.0f ? PM_SH : 0;
    mask |= p->emptyFrac != 0.0f ? PM_EMPTY : 0;
    mask |= p->heatFlux != 0.0f ? PM_HEAT : 0;
    nw_u8(w, p->def); nw_u8(w, (uint8_t)p->parent);
    nw_u8(w, (uint8_t)(p->attach | (p->flip << 3) | (p->inv << 4) | ((p->owner & 7) << 5)));
    nw_u8(w, (uint8_t)p->stage); nw_u8(w, (uint8_t)(p->state & ~PS_SHIELDED));
    nw_u8(w, p->dockWith); nw_u8(w, p->seated); nw_u8(w, (uint8_t)mask);
    nw_f32(w, p->x); nw_f32(w, p->y); nw_f32(w, p->temp);
    if (mask & PM_FUEL) nw_f32(w, p->fuel);
    if (mask & PM_ANIM) nw_f32(w, p->anim);
    if (mask & PM_AUX) nw_f32(w, p->aux);
    if (mask & PM_OFF) nw_f32(w, p->attOff);
    if (mask & PM_SW) nw_f32(w, p->sizeW);
    if (mask & PM_SH) nw_f32(w, p->sizeH);
    if (mask & PM_EMPTY) nw_f32(w, p->emptyFrac);
    if (mask & PM_HEAT) nw_f32(w, p->heatFlux);
}

// been, records: u32, u8 flags (1 flown, 2 flying), u8 body (255 = not known), u8 by, 6 f64.
static void w_rec(NetW *w, uint32_t been, const FlightRec *r) {
    nw_u32(w, been);
    nw_u8(w, (uint8_t)((r->flown ? 1 : 0) | (r->flying ? 2 : 0)));
    nw_u8(w, (uint8_t)r->body); nw_u8(w, (uint8_t)r->by);
    nw_f64(w, r->ang); nw_f64(w, r->t0); nw_f64(w, r->topAlt);
    nw_f64(w, r->topSpeed); nw_f64(w, r->longest); nw_f64(w, r->farLand);
}

// Its own records, then u8 ships docked on it, each name + records, then (if any) one u8 per part: Part.ship.
static void w_ships(NetW *w, const Craft *c) {
    uint32_t used = dock_ships_used(c);
    int i, n = 0;
    while (used >> n) n++;
    w_rec(w, c->been, &c->rec);
    nw_u8(w, (uint8_t)n);
    for (i = 0; i < n; i++) {
        nw_str(w, c->ships[i].name, sizeof c->ships[i].name - 1);
        w_rec(w, c->ships[i].been, &c->ships[i].rec);
    }
    for (i = 0; i < c->nparts && n; i++) nw_u8(w, c->parts[i].ship);
}

int net_craft_write(NetW *w, const Craft *c, double t) {
    Vec2d bp, bv;
    unsigned fl;
    if (!c->alive || c->nparts <= 0 || c->nparts > CRAFT_MAX_PARTS || c->needSplit) return -1;
    if (c->soi < 0 || c->soi >= BODY_COUNT || c->uid <= 0) return -1;
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].state & PS_DESTROYED) return -1;
    bp = body_pos(c->soi, t);
    bv = body_vel(c->soi, t);
    fl = (c->onRails ? CF_RAILS : 0) | (c->parked ? CF_PARKED : 0) | (c->grounded ? CF_GROUNDED : 0) |
         (c->sas ? CF_SAS : 0) | (c->rcsOn ? CF_RCS : 0) | (c->destroyedFlag ? CF_DESTROYED : 0) | (craft_kept(c) ? CF_KEEP : 0);
    nw_u8(w, NC_FMT); nw_f64(w, t); nw_u32(w, (uint32_t)c->uid); nw_u8(w, (uint8_t)c->kind);
    nw_str(w, c->name, sizeof c->name - 1);
    nw_u8(w, (uint8_t)c->nparts); nw_u8(w, (uint8_t)c->soi); nw_u8(w, (uint8_t)fl);
    nw_f64(w, c->pos.x - bp.x); nw_f64(w, c->pos.y - bp.y);
    nw_f64(w, c->vel.x - bv.x); nw_f64(w, c->vel.y - bv.y);
    nw_f64(w, c->rot); nw_f64(w, c->angv);
    nw_f32(w, c->com.x); nw_f32(w, c->com.y); nw_f32(w, c->throttle);
    nw_u8(w, (uint8_t)c->sasMode); nw_u8(w, (uint8_t)c->nextStage); nw_u8(w, (uint8_t)c->crew);
    nw_f32(w, c->evaFuel); nw_f32(w, c->maxG); nw_f32(w, c->ecIn); nw_f32(w, c->ecOut);
    nw_f32(w, c->thrustNow); nw_f32(w, c->altitude);
    nw_u32(w, (uint32_t)c->resWhy);
    nw_u32(w, (uint32_t)(c->restFrames < 0 ? 0 : c->restFrames));
    for (int i = 0; i < c->nparts; i++) w_part(w, &c->parts[i]);
    w_ships(w, c);
    for (int i = 0; i < c->nparts; i++) nw_u8(w, c->parts[i].paint);   // format 3
    return w->err ? -1 : 0;
}

static float rf(NetR *r, float lo, float hi) {
    float v = nr_f32(r);
    if (!in(v, lo, hi)) r->err = 1;
    return v;
}

static void r_part(NetR *r, Part *p, int np) {
    unsigned a, mask;
    memset(p, 0, sizeof *p);
    p->def = nr_u8(r); p->parent = (int8_t)nr_u8(r);
    a = nr_u8(r);
    p->attach = (uint8_t)(a & 7); p->flip = (uint8_t)((a >> 3) & 1); p->inv = (uint8_t)((a >> 4) & 1);
    p->owner = (uint8_t)((a >> 5) & 7);
    p->stage = (int8_t)nr_u8(r); p->state = nr_u8(r);
    p->dockWith = nr_u8(r); p->seated = nr_u8(r); mask = nr_u8(r);
    p->x = rf(r, -5000.0f, 5000.0f); p->y = rf(r, -5000.0f, 5000.0f);
    p->temp = rf(r, 0.0f, 1e6f);
    if (mask & PM_FUEL) p->fuel = rf(r, 0.0f, 1e8f);
    if (mask & PM_ANIM) p->anim = rf(r, -10.0f, 10.0f);
    if (mask & PM_AUX) p->aux = rf(r, -1000.0f, 1000.0f);
    if (mask & PM_OFF) p->attOff = rf(r, -5000.0f, 5000.0f);
    if (mask & PM_SW) p->sizeW = rf(r, 0.0f, 20.0f);
    if (mask & PM_SH) p->sizeH = rf(r, 0.0f, 20.0f);
    if (mask & PM_EMPTY) p->emptyFrac = rf(r, 0.0f, 1.0f);
    part_size_normalise(p);   // a 0.3.0 player's resized tank: ours are all catalogue size
    if (mask & PM_HEAT) p->heatFlux = rf(r, 0.0f, 1e12f);
    p->exposed = 1.0f;
    if (r->err) return;
    if (p->def >= P_COUNT || p->attach > ATT_SIDE_R || (p->state & PS_DESTROYED)) r->err = 1;
    else if (p->parent < -1 || p->parent >= np) r->err = 1;
    else if (p->stage < -1 || p->stage > CRAFT_MAX_PARTS + 1) r->err = 1;
    else if (p->dockWith > np || p->seated > g_parts[p->def].crew) r->err = 1;
    else if (p->owner > NET_PLAYERS) r->err = 1;
    else if (p->dockWith && g_parts[p->def].kind != PK_DOCK) r->err = 1;
    p->state = (uint8_t)(p->state & ~PS_SHIELDED);
}

static void r_rec(NetR *r, uint32_t *been, FlightRec *o) {
    double *v[4];
    unsigned fl, body, by;
    int i;
    *been = nr_u32(r);
    fl = nr_u8(r); body = nr_u8(r); by = nr_u8(r);
    o->flown = fl & 1; o->flying = (fl >> 1) & 1;
    o->body = body == 255 ? -1 : (int)body;
    o->by = (int)by;
    o->ang = nr_f64(r); o->t0 = nr_f64(r);
    v[0] = &o->topAlt; v[1] = &o->topSpeed; v[2] = &o->longest; v[3] = &o->farLand;
    for (i = 0; i < 4; i++) {
        *v[i] = nr_f64(r);
        if (!in(*v[i], -1e15, 1e15)) r->err = 1;
    }
    if (*been >> BODY_COUNT || fl > 3 || (body >= BODY_COUNT && body != 255) || by > NET_PLAYERS ||
        !in(o->ang, -1e3, 1e3) || !in(o->t0, -1e12, 1e12)) r->err = 1;
}

static void r_ships(NetR *r, Craft *c) {
    int i, n;
    r_rec(r, &c->been, &c->rec);
    n = nr_u8(r);
    if (n > CRAFT_SHIPS) { r->err = 1; return; }
    for (i = 0; i < n && !r->err; i++) {
        nr_str(r, c->ships[i].name, sizeof c->ships[i].name);
        r_rec(r, &c->ships[i].been, &c->ships[i].rec);
    }
    for (i = 0; i < c->nparts && n && !r->err; i++) {
        c->parts[i].ship = nr_u8(r);
        if (c->parts[i].ship > n) r->err = 1;
    }
    if (!r->err) dock_ships_adopt(c);   // always a tidy craft, whatever was sent
}

// Parent links must lead to a root within np hops (no cycle, no self link); docked ports must pair up.
static int tree_ok(const Craft *c) {
    for (int i = 0; i < c->nparts; i++) {
        int k = i, hops = 0, d;
        while (k >= 0 && hops <= c->nparts) { k = c->parts[k].parent; hops++; }
        if (k >= 0) return 0;
        d = c->parts[i].dockWith - 1;
        if (d >= 0 && (d == i || c->parts[d].dockWith != i + 1)) return 0;
    }
    return 1;
}

int net_craft_read(NetR *r, Craft *out, double *tOut) {
    static Craft s;
    Vec2d bp, bv, rel, relv;
    double t;
    unsigned fl;
    int np, fmt;
    if (r->err || (fmt = nr_u8(r)) < 1 || fmt > NC_FMT) return -1;
    memset(&s, 0, sizeof s);
    t = nr_f64(r);
    s.uid = (int)nr_u32(r);
    s.kind = (CraftKind)nr_u8(r);
    nr_str(r, s.name, sizeof s.name);
    np = nr_u8(r); s.soi = nr_u8(r); fl = nr_u8(r);
    rel.x = nr_f64(r); rel.y = nr_f64(r); relv.x = nr_f64(r); relv.y = nr_f64(r);
    s.rot = nr_f64(r); s.angv = nr_f64(r);
    s.com.x = rf(r, -5000.0f, 5000.0f); s.com.y = rf(r, -5000.0f, 5000.0f);
    s.throttle = rf(r, 0.0f, 1.0f);
    s.sasMode = nr_u8(r); s.nextStage = nr_u8(r); s.crew = nr_u8(r);
    s.evaFuel = rf(r, 0.0f, 1e6f); s.maxG = rf(r, 0.0f, 1e6f);
    s.ecIn = rf(r, -1e9f, 1e9f); s.ecOut = rf(r, -1e9f, 1e9f);
    s.thrustNow = rf(r, 0.0f, 1e10f); s.altitude = rf(r, -1e14f, 1e14f);
    s.resWhy = (int)nr_u32(r);
    s.restFrames = (int)nr_u32(r);
    if (fmt == 1) { char docked[16]; nr_str(r, docked, sizeof docked); }   // one name for all: not kept
    if (r->err || np < 1 || np > CRAFT_MAX_PARTS || s.soi >= BODY_COUNT || s.uid <= 0 ||
        (unsigned)s.kind > CRAFT_ASTRONAUT || s.sasMode >= SAS_MODE_COUNT || s.nextStage > CRAFT_MAX_PARTS + 1 ||
        s.restFrames < 0 || s.restFrames > 100000 || s.resWhy < 0 || fl >= 128 ||
        ((fl & CF_RAILS) && (fl & CF_PARKED)) ||
        !in(t, -1e12, 1e12) || !in(rel.x, -NC_MAX_DIST, NC_MAX_DIST) || !in(rel.y, -NC_MAX_DIST, NC_MAX_DIST) ||
        !in(relv.x, -NC_MAX_SPEED, NC_MAX_SPEED) || !in(relv.y, -NC_MAX_SPEED, NC_MAX_SPEED) ||
        !in(s.rot, -1e9, 1e9) || !in(s.angv, -1e4, 1e4) || rel.x * rel.x + rel.y * rel.y < 1.0)
        return -1;
    s.nparts = np;
    for (int i = 0; i < np && !r->err; i++) r_part(r, &s.parts[i], np);
    if (!r->err && fmt >= 2) r_ships(r, &s);
    for (int i = 0; fmt >= 3 && i < np && !r->err; i++) {
        s.parts[i].paint = nr_u8(r);
        if (!paint_ok(s.parts[i].paint)) r->err = 1;
    }
    if (r->err || nr_left(r) != 0 || !tree_ok(&s)) return -1;
    s.alive = 1;
    s.onRails = (fl & CF_RAILS) != 0; s.parked = (fl & CF_PARKED) != 0; s.grounded = (fl & CF_GROUNDED) != 0;
    s.sas = (fl & CF_SAS) != 0; s.rcsOn = (fl & CF_RCS) != 0; s.destroyedFlag = (fl & CF_DESTROYED) != 0;
    s.keepUid = (fl & CF_KEEP) ? s.uid : 0;
    bp = body_pos(s.soi, t); bv = body_vel(s.soi, t);
    s.pos = v2d(bp.x + rel.x, bp.y + rel.y);
    s.vel = v2d(bv.x + relv.x, bv.y + relv.y);
    if (s.parked) s.parkRel = rel;
    if (orbit_from_state(&s.orbit, s.soi, g_bodies[s.soi].gm, rel, relv, t) != 0) return -1;
    craft_recompute(&s);
    if (s.nparts != np || !(s.mass > 0.0f) || !isfinite(s.mass) || !isfinite(s.inertia) ||
        !isfinite(s.halfExtent) || !isfinite(s.pos.x) || !isfinite(s.pos.y) || !isfinite(s.vel.x) ||
        !isfinite(s.vel.y))
        return -1;
    *out = s;
    if (tOut) *tOut = t;
    return 0;
}

void net_pose_get(const Craft *c, double t, float ax, float ay, NetPose *o) {
    Vec2d bp = body_pos(c->soi, t), bv = body_vel(c->soi, t);
    double rot = fmod(c->rot, 2.0 * SKY_PI);
    o->soi = (uint8_t)c->soi;
    o->flags = (uint8_t)((c->grounded ? NP_LANDED : 0) | (c->onRails ? NP_ONRAILS : 0) |
                         (c->floating ? NP_SPLASHED : 0) | (c->rcsOn ? NP_RCS : 0));
    o->rx = c->pos.x - bp.x; o->ry = c->pos.y - bp.y;
    o->vx = c->vel.x - bv.x; o->vy = c->vel.y - bv.y;
    o->rot = (float)rot; o->angv = (float)c->angv;
    o->ax = ax; o->ay = ay; o->throttle = c->throttle;
    o->firing = 0;
    for (int i = 0, e = 0; i < c->nparts && e < 32; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (k != PK_ENGINE && k != PK_SRB) continue;
        if ((c->parts[i].state & PS_ACTIVE) && !(c->parts[i].state & (PS_FLAMEOUT | PS_DESTROYED)))
            o->firing |= 1u << e;
        e++;
    }
    o->t = t;
}

void net_pose_write(NetW *w, const NetPose *p) {
    nw_u8(w, p->soi); nw_u8(w, p->flags);
    nw_f64(w, p->rx); nw_f64(w, p->ry); nw_f64(w, p->vx); nw_f64(w, p->vy);
    nw_f32(w, p->rot); nw_f32(w, p->angv); nw_f32(w, p->ax); nw_f32(w, p->ay); nw_f32(w, p->throttle);
    nw_u32(w, p->firing); nw_f64(w, p->t);
}

int net_pose_read(NetR *r, NetPose *out) {
    NetPose p;
    memset(&p, 0, sizeof p);
    p.soi = nr_u8(r); p.flags = nr_u8(r);
    p.rx = nr_f64(r); p.ry = nr_f64(r); p.vx = nr_f64(r); p.vy = nr_f64(r);
    p.rot = nr_f32(r); p.angv = nr_f32(r); p.ax = nr_f32(r); p.ay = nr_f32(r); p.throttle = nr_f32(r);
    p.firing = nr_u32(r); p.t = nr_f64(r);
    if (r->err || p.soi >= BODY_COUNT || p.flags > 15 || !in(p.rx, -NC_MAX_DIST, NC_MAX_DIST) ||
        !in(p.ry, -NC_MAX_DIST, NC_MAX_DIST) || !in(p.vx, -NC_MAX_SPEED, NC_MAX_SPEED) ||
        !in(p.vy, -NC_MAX_SPEED, NC_MAX_SPEED) || !in(p.rot, -7.0, 7.0) || !in(p.angv, -1e4, 1e4) ||
        !in(p.ax, -1e6, 1e6) || !in(p.ay, -1e6, 1e6) || !in(p.throttle, 0.0, 1.0) || !in(p.t, -1e12, 1e12))
        return -1;
    *out = p;
    return 0;
}
