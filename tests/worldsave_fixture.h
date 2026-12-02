// worldsave_fixture.h - the World + blueprint stored in tests/fixtures/worldsave_v1.sav.
// That file was written by the version-1 (raw struct) writer of commit bfd7412 from
// exactly this content; test_worldsave_compat.c checks every byte of it loads back.
// Only plain field stores here (no sim calls), so sim changes cannot move the expectation.
// Never change the values: the binary fixture would no longer match.
#ifndef SKY_WORLDSAVE_FIXTURE_H
#define SKY_WORLDSAVE_FIXTURE_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../source/sim/world.h"

static void wsfix_craft(Craft *c, int s, int alive) {
    c->alive = alive;
    c->kind = (CraftKind)(s % 3);
    c->uid = 100 + s;
    snprintf(c->name, sizeof c->name, "FIX_CRAFT_%d", s);
    c->nparts = 3 + s;
    for (int i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        p->def = (uint8_t)((i + s) % 5);
        p->parent = (int8_t)(i - 1);
        p->attach = (uint8_t)(i ? 1 + i % 4 : 0);
        p->flip = (uint8_t)(i & 1);
        p->x = 0.25f * (float)i + (float)s;
        p->y = -1.5f * (float)i;
        p->stage = (int8_t)(i % 3 - 1);
        p->state = (uint8_t)(i * 3);
        p->fuel = 100.0f * (float)i + 0.5f;
        p->temp = 290.0f + (float)i;
        p->anim = 0.125f * (float)(i % 8);
        p->aux = 0.75f;
        p->exposed = 0.5f;
        p->heatFlux = 12.0f * (float)s;
        p->attOff = -0.375f * (float)(i % 3);
    }
    c->pos.x = 1.5e11 + 1234.5 * s; c->pos.y = -2.25e10 + s;
    c->vel.x = 29780.25 + s; c->vel.y = -7.125;
    c->rot = 0.3 * s; c->angv = -0.0625;
    c->mass = 5000.5f + (float)s; c->inertia = 777.25f;
    c->com.x = 0.125f; c->com.y = -2.5f; c->halfExtent = 6.75f;
    c->soi = s % 4;
    c->onRails = s & 1;
    Orbit *o = &c->orbit;
    o->body = c->soi; o->gm = 3.986e14; o->a = 7.0e6 + s; o->e = 0.01 * s;
    o->argp = 1.25; o->dir = s & 1 ? -1 : 1; o->epoch = 1000.5; o->meanAnom0 = 0.5;
    o->p = 6.9e6; o->rp = 6.93e6; o->ra = 7.07e6; o->period = 5828.5;
    if (s == 3) { o->e = 1.5; o->a = -9.0e6; o->ra = INFINITY; o->period = INFINITY; }   // open orbit
    c->grounded = s == 0;
    c->throttle = 0.625f; c->sas = 1; c->rotInput = -0.5f;
    c->nextStage = 2; c->crew = 1 + s; c->evaFuel = 33.5f; c->evaWalkDir = -1;
    c->maxG = 4.25f; c->destroyedFlag = 0;
    c->parked = s == 2;
    c->parkRel.x = 6.4e6; c->parkRel.y = -3.5;
    c->needSplit = 0; c->restFrames = 40 + s; c->thrustNow = 21500.5f; c->altitude = 81234.5f;
}

static void wsfix_fill(World *w, Craft *bp) {
    memset(w, 0, sizeof *w);
    memset(bp, 0, sizeof *bp);
    w->time = 123456.789;
    for (int k = 0; k < 4; k++) wsfix_craft(&w->crafts[k], k, 1);
    w->crafts[5].uid = 55;   // a dead slot with leftovers: kept as is
    w->active = 1;
    w->nflags = 2;
    w->flags[0].body = 1; w->flags[0].ang = 0.75; snprintf(w->flags[0].label, 12, "FLAG ONE");
    w->flags[1].body = 3; w->flags[1].ang = -2.5; snprintf(w->flags[1].label, 12, "MUN_2");
    w->warpIndex = 2;
    w->nextUid = 77;
    wsfix_craft(bp, 7, 0);
    bp->pos.x = bp->pos.y = 0.0;   // a design sits at the origin
}

// Version 3 (tests/fixtures/worldsave_v3.sav): the same world plus the power / RCS / SAS
// fields, with the command parts' charge set. Never change the values either.
static inline void wsfix_craft_v3(Craft *c, int s) {
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].def <= 2) c->parts[i].fuel = 7.25f + (float)(i + s);   // pod / probe charge
    c->sasMode = (s + 1) % 6;
    c->rcsOn = s & 1;
    c->rcsX = 0.25f * (float)s - 0.5f; c->rcsY = -0.75f;
    c->ecIn = 1.5f + (float)s; c->ecOut = 0.375f; c->resWhy = 0x123 + s;
}

static inline void wsfix_fill_v3(World *w, Craft *bp) {
    wsfix_fill(w, bp);
    for (int k = 0; k < 4; k++) wsfix_craft_v3(&w->crafts[k], k);
    wsfix_craft_v3(bp, 7);
}

#endif
