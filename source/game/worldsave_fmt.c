// worldsave_fmt.c - see worldsave_fmt.h. No platform includes.
// Header layout: worldsave_int.h. Payload: worldsave_io.c (v2+), worldsave_v1.c (v1).
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "worldsave_fmt.h"
#include "worldsave_int.h"
#include "../sim/bodies.h"
#include "../sim/dock.h"
#include "../sim/eva.h"
#include "../sim/resources.h"
#include "../sim/paint.h"

static uint32_t fnv(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

void wsfmt_describe(const World *w, char *desc, int descLen) {
    if (descLen <= 0) return;
    desc[0] = 0;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) {
        snprintf(desc, (size_t)descLen, "EMPTY FLIGHT");
        return;
    }
    const Craft *c = &w->crafts[w->active];
    int soi = c->soi;
    if (soi < 0 || soi >= BODY_COUNT) soi = BODY_EARTH;
    const Body *b = &g_bodies[soi];
    const char *sit = "FLIGHT";
    if (c->grounded || c->parked) sit = "LANDED";
    else if (c->orbit.e >= 0.0 && c->orbit.e < 1.0 && c->orbit.rp > b->radius + b->atmoHeight)
        sit = "ORBIT";
    long t = (long)floor(w->time < 0.0 ? 0.0 : w->time);
    char tm[24];
    if (t >= 86400) snprintf(tm, sizeof tm, "T+%ldD %02ld:%02ld", t / 86400, (t / 3600) % 24, (t / 60) % 60);
    else snprintf(tm, sizeof tm, "T+%02ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
    char nm[17];
    wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
    snprintf(desc, (size_t)descLen, "%s - %s %s - %s", nm, b->name, sit, tm);
    for (char *p = desc; *p; p++) *p = (char)toupper((unsigned char)*p);
}

size_t wsfmt_encoded_size(const World *w, const Craft *bp) {
    WsIo s;
    if (!w || !bp) return 0;
    memset(&s, 0, sizeof s);
    s.cap = SIZE_MAX;   // counting only: p == NULL, nothing is written
    s.ver = WSFMT_VERSION;
    wsio_payload(&s, (Craft *)bp, (World *)w);
    return s.err ? 0 : WSH_SIZE + s.n;
}

size_t wsfmt_encode(const World *w, const Craft *bp, const char *bpName,
                    void *out, size_t cap) {
    unsigned char *o = (unsigned char *)out;
    size_t n = wsfmt_encoded_size(w, bp);
    if (!o || n == 0 || cap < n) return 0;
    memset(o, 0, WSH_SIZE);
    memcpy(o, "SKYW", 4);
    ws_put32(o + 4, WSFMT_VERSION);
    ws_put32(o + 20, (uint32_t)(n - WSH_SIZE));
    if (bpName) strncpy((char *)o + WSH_NAME, bpName, WSFMT_NAME_LEN - 1);
    wsfmt_describe(w, (char *)o + WSH_DESC, WSFMT_DESC_LEN);
    WsIo s;
    memset(&s, 0, sizeof s);
    s.p = o + WSH_SIZE;
    s.cap = n - WSH_SIZE;
    s.ver = WSFMT_VERSION;
    wsio_payload(&s, (Craft *)bp, (World *)w);   // writing leaves the structs as they are
    if (s.err || s.n != s.cap) return 0;
    ws_put32(o + 24, fnv(o + WSH_SIZE, s.n));
    return n;
}

static int check_header(const unsigned char *d, size_t size) {
    if (!d || size < WSH_SIZE) return size >= 4 && memcmp(d, "SKYW", 4) != 0 ? WSF_MAGIC : WSF_SHORT;
    if (memcmp(d, "SKYW", 4) != 0) return WSF_MAGIC;
    uint32_t ver = ws_get32(d + 4);
    // A real other version is a small number; a junk version word means a damaged file.
    if (ver < 1 || ver > 255) return WSF_MAGIC;
    if (ver > WSFMT_VERSION) return WSF_VERSION;
    if (ver == 1 && !wsv1_sizes_ok(d)) return WSF_SIZES;
    if (size - WSH_SIZE != ws_get32(d + 20)) return WSF_SHORT;
    return WSF_OK;
}

void wsfmt_display_name(char *dst, int n, const char *src, const char *fallback) {
    int i;
    if (n <= 0) return;
    if (!src || !src[0]) src = fallback ? fallback : "";
    for (i = 0; src[i] && i < n - 1; i++) dst[i] = src[i] == '_' ? ' ' : src[i];
    dst[i] = 0;
}

int wsfmt_peek(const void *data, size_t size, char *desc, int descLen) {
    const unsigned char *d = (const unsigned char *)data;
    int r = check_header(d, size);
    if (r != WSF_OK) return r;
    if (ws_get32(d + 24) != fnv(d + WSH_SIZE, size - WSH_SIZE)) return WSF_CRC;   // listed fine, then failing to load
    if (desc && descLen > 0) {
        snprintf(desc, (size_t)descLen, "%.*s", WSFMT_DESC_LEN - 1, (const char *)d + WSH_DESC);
    }
    return WSF_OK;
}

static int fin2d(Vec2d v) { return isfinite(v.x) && isfinite(v.y); }

// Every number a flight runs on must be finite: one NaN spreads through the whole sim.
// Open orbits keep ra / period at INFINITY by design (never NaN).
static int rec_finite(const FlightRec *r) {
    return isfinite(r->ang) && isfinite(r->t0) && isfinite(r->topAlt) && isfinite(r->topSpeed) &&
           isfinite(r->longest) && isfinite(r->farLand);
}

static int craft_finite(const Craft *c) {
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!isfinite(p->x) || !isfinite(p->y) || !isfinite(p->fuel) || !isfinite(p->temp) ||
            !isfinite(p->anim) || !isfinite(p->aux) || !isfinite(p->exposed) ||
            !isfinite(p->heatFlux) || !isfinite(p->attOff)) return 0;
        // v4: own size (0 = catalogue, else a few metres) and start fill
        if (!(p->sizeW >= 0.0f && p->sizeW <= 20.0f) || !(p->sizeH >= 0.0f && p->sizeH <= 20.0f) ||
            !(p->emptyFrac >= 0.0f && p->emptyFrac <= 1.0f)) return 0;
    }
    if (!fin2d(c->pos) || !fin2d(c->vel) || !isfinite(c->rot) || !isfinite(c->angv) ||
        !fin2d(c->parkRel)) return 0;
    if (!isfinite(c->mass) || !isfinite(c->inertia) || !isfinite(c->com.x) || !isfinite(c->com.y) ||
        !isfinite(c->halfExtent) || !isfinite(c->throttle) || !isfinite(c->rotInput) ||
        !isfinite(c->evaFuel) || !isfinite(c->maxG) || !isfinite(c->thrustNow) ||
        !isfinite(c->altitude)) return 0;
    if (!isfinite(c->rcsX) || !isfinite(c->rcsY) || !isfinite(c->ecIn) || !isfinite(c->ecOut))
        return 0;
    // Finite is not sane: wrap_angle() steps 2 pi at a time, so a heading near 1e17 never reaches its range and world_step hangs.
    // A flight wraps rot every step and spins at a few rad/s at most; these bounds are far outside anything it writes.
    if (fabs(c->rot) > 1e4 || fabs(c->angv) > 1e4) return 0;
    if (!rec_finite(&c->rec)) return 0;   // v7
    for (int i = 0; i < CRAFT_SHIPS; i++)
        if (!rec_finite(&c->ships[i].rec)) return 0;
    // Off rails the orbit is only a display copy, refreshed every step; on rails it IS the state.
    const Orbit *o = &c->orbit;
    if (c->onRails && (!isfinite(o->gm) || !isfinite(o->a) || !isfinite(o->e) ||
                       !isfinite(o->argp) || !isfinite(o->epoch) || !isfinite(o->meanAnom0) ||
                       !isfinite(o->p) || !isfinite(o->rp) || isnan(o->ra) || isnan(o->period)))
        return 0;
    return 1;
}

static int craft_ok(const Craft *c) {
    if (c->nparts < 0 || c->nparts > CRAFT_MAX_PARTS) return 0;
    if (c->alive && (c->soi < 0 || c->soi >= BODY_COUNT)) return 0;
    if (c->sasMode < 0 || c->sasMode >= SAS_MODE_COUNT) return 0;
    if (c->alive && (unsigned)c->kind > (unsigned)CRAFT_ASTRONAUT) return 0;   // the three kinds the sim knows
    if (c->alive && (c->orbit.body < 0 || c->orbit.body >= BODY_COUNT)) return 0;   // indexes g_bodies / body_pos when it rides rails
    for (int i = 0; i < c->nparts; i++) {
        if (c->parts[i].def >= P_COUNT) return 0;
        if (c->parts[i].parent < -1 || c->parts[i].parent >= c->nparts) return 0;
        if (c->parts[i].dockWith > c->nparts || c->parts[i].inv > 1) return 0;   // v5 docking link
        if (c->parts[i].ship > CRAFT_SHIPS) return 0;   // v7
        if (!paint_ok(c->parts[i].paint)) return 0;     // v8
    }
    return 1;
}

static int world_ok(const World *w) {
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return 0;
    if (w->nflags < 0 || w->nflags > WORLD_MAX_FLAGS) return 0;
    if (w->warpIndex < 0 || w->warpIndex >= world_warp_count) return 0;
    if (w->nevents < 0 || w->nevents > WORLD_MAX_EVENTS) return 0;
    if (!isfinite(w->time)) return 0;
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!craft_ok(c)) return 0;
        if (c->alive && !craft_finite(c)) return 0;   // an empty slot's leftovers are never used
    }
    for (int i = 0; i < w->nflags; i++) {
        if (w->flags[i].body < 0 || w->flags[i].body >= BODY_COUNT) return 0;
        if (!isfinite(w->flags[i].ang)) return 0;
    }
    return 1;
}

// Unpacks the payload (any supported version) into zeroed structs. Returns WSF_*.
static int unpack(const unsigned char *d, size_t size, World *w, Craft *bp) {
    uint32_t ver = ws_get32(d + 4);
    if (ver == 1) return wsv1_decode(d + WSH_SIZE, bp, w) == 0 ? WSF_OK : WSF_ARGS;
    WsIo s;
    memset(&s, 0, sizeof s);
    s.p = (unsigned char *)d + WSH_SIZE;   // reading: the buffer is only read
    s.cap = size - WSH_SIZE;
    s.rd = 1;
    s.ver = (int)ver;
    wsio_payload(&s, bp, w);
    if (s.err) return s.err;
    return s.n == s.cap ? WSF_OK : WSF_RANGE;   // bytes left over: not what this version wrote
}

int wsfmt_valid(const World *w, const Craft *bp) {
    return w && bp && world_ok(w) && craft_ok(bp) && craft_finite(bp);
}

int wsfmt_decode(const void *data, size_t size, World *w, Craft *bp, char bpName[WSFMT_NAME_LEN]) {
    const unsigned char *d = (const unsigned char *)data;
    if (!w || !bp) return WSF_ARGS;
    int r = check_header(d, size);
    if (r != WSF_OK) return r;
    if (ws_get32(d + 24) != fnv(d + WSH_SIZE, size - WSH_SIZE)) return WSF_CRC;
    World *tw = (World *)calloc(1, sizeof(World));
    Craft *tb = (Craft *)calloc(1, sizeof(Craft));
    if (!tw || !tb) { free(tw); free(tb); return WSF_ARGS; }
    r = unpack(d, size, tw, tb);
    tw->nevents = 0;
    if (r == WSF_OK && (!world_ok(tw) || !craft_ok(tb) || !craft_finite(tb))) r = WSF_RANGE;
    if (r != WSF_OK) { free(tw); free(tb); return r; }
    wsio_upgrade(tb, tw, (int)ws_get32(d + 4));
    {   // repairs no format change needs (craft_ok only judges): dock links that do not join two ports, an astronaut's walk input / hatch grace
        int i;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            if (!tw->crafts[i].alive) continue;
            dock_fix_links(&tw->crafts[i]);
            eva_fix_loaded(&tw->crafts[i], tw->time);
        }
        dock_fix_links(tb);
    }
    // The upgrade rebuilds mass / inertia / size from the parts (craft_recompute): a part stamped 1e20 m out passed the checks above,
    // then came out with inertia = inf. Look again at what is about to be handed over.
    if (!world_ok(tw) || !craft_ok(tb) || !craft_finite(tb)) { free(tw); free(tb); return WSF_RANGE; }
    memcpy(w, tw, sizeof *w);
    memcpy(bp, tb, sizeof *bp);
    if (bpName) {
        memcpy(bpName, d + WSH_NAME, WSFMT_NAME_LEN);
        bpName[WSFMT_NAME_LEN - 1] = 0;
    }
    free(tw); free(tb);
    return WSF_OK;
}
