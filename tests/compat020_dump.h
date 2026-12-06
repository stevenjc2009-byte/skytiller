// compat020_dump.h - a loaded world / design as text lines, one value group per line.
// Used by test_compat020.c AND by the generator build/compat020/gen.c, which is built
// against the 0.2.0 sources: so only fields that 0.2.0 already had belong here.
#ifndef SKY_COMPAT020_DUMP_H
#define SKY_COMPAT020_DUMP_H

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include "sim/world.h"
#include "sim/terrain.h"

#define C020_BODIES 15   // bodies 0.2.0 had

typedef struct { char *p; size_t n, cap; } C020Out;

static void c020_line(C020Out *o, const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    if (o->n < o->cap) o->n += (size_t)vsnprintf(o->p + o->n, o->cap - o->n, fmt, a);
    va_end(a);
    if (o->n < o->cap) o->n += (size_t)snprintf(o->p + o->n, o->cap - o->n, "\n");
}

#define D(x) ((double)(x))

static void c020_rec(C020Out *o, const char *tag, const FlightRec *r) {
    c020_line(o, "%s rec %d %d %d %.17g %.17g %.17g %.17g %.17g %.17g %d", tag, r->flown, r->flying,
              r->body, r->ang, r->t0, r->topAlt, r->topSpeed, r->longest, r->farLand, r->by);
}

static void c020_craft(C020Out *o, const char *t, const Craft *c) {
    c020_line(o, "%s head %d %d %d [%s] parts %d soi %d rails %d ground %d parked %d stage %d crew %d",
              t, c->alive, (int)c->kind, c->uid, c->name, c->nparts, c->soi, c->onRails, c->grounded,
              c->parked, c->nextStage, c->crew);
    c020_line(o, "%s ctl %.9g sas %d %d rcs %d %.9g %.9g in %.9g eva %.9g %d g %.9g %d %d %d", t,
              D(c->throttle), c->sas, c->sasMode, c->rcsOn, D(c->rcsX), D(c->rcsY), D(c->rotInput),
              D(c->evaFuel), c->evaWalkDir, D(c->maxG), c->destroyedFlag, c->needSplit, c->restFrames);
    c020_line(o, "%s power %.9g %.9g %d thrust %.9g alt %.9g", t, D(c->ecIn), D(c->ecOut), c->resWhy,
              D(c->thrustNow), D(c->altitude));
    c020_line(o, "%s pos %.17g %.17g", t, c->pos.x, c->pos.y);
    c020_line(o, "%s vel %.17g %.17g", t, c->vel.x, c->vel.y);
    c020_line(o, "%s rot %.17g %.17g", t, c->rot, c->angv);
    c020_line(o, "%s parkRel %.17g %.17g", t, c->parkRel.x, c->parkRel.y);
    c020_line(o, "%s mass %.9g %.9g", t, D(c->mass), D(c->inertia));
    c020_line(o, "%s com %.9g %.9g", t, D(c->com.x), D(c->com.y));
    c020_line(o, "%s ext %.9g", t, D(c->halfExtent));
    const Orbit *b = &c->orbit;
    c020_line(o, "%s orbit %d %.17g %.17g %.17g %.17g %d %.17g %.17g %.17g %.17g %.17g %.17g", t,
              b->body, b->gm, b->a, b->e, b->argp, b->dir, b->epoch, b->meanAnom0, b->p, b->rp, b->ra,
              b->period);
    c020_line(o, "%s been %u", t, (unsigned)c->been);
    c020_rec(o, t, &c->rec);
    for (int k = 0; k < CRAFT_SHIPS; k++) {
        if (!c->ships[k].name[0]) continue;
        c020_line(o, "%s ship %d [%s] %u", t, k, c->ships[k].name, (unsigned)c->ships[k].been);
        c020_rec(o, t, &c->ships[k].rec);
    }
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        c020_line(o, "%s p%d %d %s par %d att %d flip %d xy %.9g %.9g st %d state %d dock %d %d %d %d "
                  "fuel %.9g temp %.9g anim %.9g aux %.9g air %.9g %.9g off %.9g size %.9g %.9g %.9g",
                  t, i, p->def, g_parts[p->def].sprite, p->parent, p->attach, p->flip, D(p->x), D(p->y),
                  p->stage, p->state, p->inv, p->dockWith, p->seated, p->ship, D(p->fuel), D(p->temp),
                  D(p->anim), D(p->aux), D(p->exposed), D(p->heatFlux), D(p->attOff), D(p->sizeW),
                  D(p->sizeH), D(p->emptyFrac));
    }
}

// Height of the craft's centre of mass over the ground under it (this build's terrain).
static double c020_clear(const World *w, const Craft *c) {
    Vec2d r = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, w->time));
    return v2d_len(r) - g_bodies[c->soi].radius - terrain_height(c->soi, atan2(r.y, r.x));
}

static void c020_world(C020Out *o, const World *w, const Craft *bp) {
    c020_line(o, "w time %.17g active %d flags %d warp %d nextUid %d", w->time, w->active, w->nflags,
              w->warpIndex, w->nextUid);
    for (int i = 0; i < C020_BODIES; i++) c020_line(o, "w goals %d %u", i, (unsigned)w->goals[i]);
    for (int i = 0; i < w->nflags; i++)
        c020_line(o, "flag %d %d %.17g [%s]", i, w->flags[i].body, w->flags[i].ang, w->flags[i].label);
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
        char t[8];
        snprintf(t, sizeof t, "c%d", i);
        if (w->crafts[i].alive) c020_craft(o, t, &w->crafts[i]);
    }
    c020_craft(o, "bp", bp);
}
#undef D

#endif
