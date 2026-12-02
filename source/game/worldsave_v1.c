// worldsave_v1.c - reads version-1 saves: the raw Craft + World structs as laid out up to
// commit bfd7412. The structs below are FROZEN copies of that layout (same compiler =>
// same layout as the files it wrote); never edit them when World / Craft / Part change.
// Each field is copied across by name, so new fields in the live structs stay zero.
#include <stdlib.h>
#include <string.h>
#include "worldsave_int.h"

typedef struct { double x, y; } V1Vec2d;
typedef struct { float x, y; } V1Vec2f;

typedef struct {
    uint8_t def; int8_t parent; uint8_t attach; uint8_t flip;
    float x, y;
    int8_t stage; uint8_t state;
    float fuel, temp, anim, aux, exposed, heatFlux, attOff;
} V1Part;

typedef struct {
    int body;
    double gm, a, e, argp;
    int dir;
    double epoch, meanAnom0, p, rp, ra, period;
} V1Orbit;

typedef enum { V1_ROCKET = 0, V1_DEBRIS, V1_ASTRONAUT } V1Kind;   // same enum range as v1

typedef struct {
    int alive;
    V1Kind kind;
    int uid;
    char name[16];
    V1Part parts[48];
    int nparts;
    V1Vec2d pos, vel;
    double rot, angv;
    float mass, inertia;
    V1Vec2f com;
    float halfExtent;
    int soi, onRails;
    V1Orbit orbit;
    int grounded;
    float throttle;
    int sas;
    float rotInput;
    int nextStage, crew;
    float evaFuel;
    int evaWalkDir;
    float maxG;
    int destroyedFlag, parked;
    V1Vec2d parkRel;
    int needSplit, restFrames;
    float thrustNow, altitude;
} V1Craft;

typedef struct { int body; double ang; char label[12]; } V1Flag;

typedef enum { V1_EV0 = 0, V1_EV1, V1_EV2, V1_EV3, V1_EV4, V1_EV5, V1_EV6, V1_EV7 } V1EvType;
typedef struct {
    V1EvType type;
    V1Vec2d pos, vel;
    float size;
    int craft, part;
} V1Event;

typedef struct {
    double time;
    V1Craft crafts[24];
    int active;
    V1Flag flags[16];
    int nflags, warpIndex;
    V1Event events[32];
    int nevents, nextUid;
} V1World;

int wsv1_sizes_ok(const unsigned char *h) {
    return ws_get32(h + 8) == sizeof(V1World) && ws_get32(h + 12) == sizeof(V1Craft) &&
           ws_get32(h + 16) == sizeof(V1Part) && ws_get32(h + 20) == wsv1_payload_size();
}

size_t wsv1_payload_size(void) { return sizeof(V1Craft) + sizeof(V1World); }

#define V2D(v) v2d((v).x, (v).y)

static void part_from(Part *d, const V1Part *s) {
    d->def = s->def; d->parent = s->parent; d->attach = s->attach; d->flip = s->flip;
    d->x = s->x; d->y = s->y; d->stage = s->stage; d->state = s->state;
    d->fuel = s->fuel; d->temp = s->temp; d->anim = s->anim; d->aux = s->aux;
    d->exposed = s->exposed; d->heatFlux = s->heatFlux; d->attOff = s->attOff;
}

static void orbit_from(Orbit *d, const V1Orbit *s) {
    d->body = s->body; d->gm = s->gm; d->a = s->a; d->e = s->e; d->argp = s->argp;
    d->dir = s->dir; d->epoch = s->epoch; d->meanAnom0 = s->meanAnom0; d->p = s->p;
    d->rp = s->rp; d->ra = s->ra; d->period = s->period;
}

static void craft_from(Craft *d, const V1Craft *s) {
    d->alive = s->alive;
    d->kind = (CraftKind)s->kind;
    d->uid = s->uid;
    memcpy(d->name, s->name, sizeof s->name < sizeof d->name ? sizeof s->name : sizeof d->name);
    d->name[sizeof d->name - 1] = 0;
    for (int i = 0; i < 48 && i < CRAFT_MAX_PARTS; i++) part_from(&d->parts[i], &s->parts[i]);
    d->nparts = s->nparts;   // range-checked by the caller (craft_ok)
    d->pos = V2D(s->pos); d->vel = V2D(s->vel); d->rot = s->rot; d->angv = s->angv;
    d->mass = s->mass; d->inertia = s->inertia;
    d->com.x = s->com.x; d->com.y = s->com.y; d->halfExtent = s->halfExtent;
    d->soi = s->soi; d->onRails = s->onRails; orbit_from(&d->orbit, &s->orbit);
    d->grounded = s->grounded; d->throttle = s->throttle; d->sas = s->sas;
    d->rotInput = s->rotInput; d->nextStage = s->nextStage; d->crew = s->crew;
    d->evaFuel = s->evaFuel; d->evaWalkDir = s->evaWalkDir; d->maxG = s->maxG;
    d->destroyedFlag = s->destroyedFlag; d->parked = s->parked; d->parkRel = V2D(s->parkRel);
    d->needSplit = s->needSplit; d->restFrames = s->restFrames;
    d->thrustNow = s->thrustNow; d->altitude = s->altitude;
}

int wsv1_decode(const unsigned char *payload, Craft *bp, World *w) {
    // Copies first: the file buffer is not aligned for doubles (ARM would fault).
    V1Craft *sb = (V1Craft *)malloc(sizeof(V1Craft));
    V1World *sw = (V1World *)malloc(sizeof(V1World));
    if (!sb || !sw) { free(sb); free(sw); return -1; }
    memcpy(sb, payload, sizeof *sb);
    memcpy(sw, payload + sizeof *sb, sizeof *sw);
    craft_from(bp, sb);
    w->time = sw->time;
    for (int i = 0; i < 24 && i < WORLD_MAX_CRAFTS; i++) craft_from(&w->crafts[i], &sw->crafts[i]);
    w->active = sw->active;
    for (int i = 0; i < 16 && i < WORLD_MAX_FLAGS; i++) {
        w->flags[i].body = sw->flags[i].body;
        w->flags[i].ang = sw->flags[i].ang;
        memcpy(w->flags[i].label, sw->flags[i].label,
               sizeof sw->flags[i].label < sizeof w->flags[i].label ? sizeof sw->flags[i].label
                                                                    : sizeof w->flags[i].label);
        w->flags[i].label[sizeof w->flags[i].label - 1] = 0;
    }
    w->nflags = sw->nflags;
    w->warpIndex = sw->warpIndex;
    w->nevents = 0;   // per-frame events are never carried over
    w->nextUid = sw->nextUid;
    free(sb); free(sw);
    return 0;
}
