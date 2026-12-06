// death_why.c - why the craft being flown was lost. It keeps the newest break of the flown craft;
// while the craft flies on, that is forgotten after WHY_KEEP, so what is left when the craft is
// gone is what ended it. A craft lost any other way gives no line.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "death_why.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/touchdown.h"

#define WHY_DEEP_M 1000.0   // a gas giant breaks a craft at its radius; the body moves on within the step

enum { WHY_NONE = 0, WHY_GROUND, WHY_WATER, WHY_SHIP, WHY_HEAT, WHY_DEEP };

static struct { int kind, speed, body, serial; double t; } s_why;

void death_why_note(const World *w) {
    const Craft *c;
    int i, ok;
    if (w->serial != s_why.serial || w->time < s_why.t) {
        memset(&s_why, 0, sizeof s_why);
        s_why.serial = w->serial;
    }
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return;
    c = &w->crafts[w->active];
    ok = c->alive && !c->destroyedFlag;
    if (ok && w->time - s_why.t > WHY_KEEP) s_why.kind = WHY_NONE;
    for (i = 0; i < w->nevents; i++) {
        const WorldEvent *e = &w->events[i];
        if (e->craft != w->active || (e->type != EV_EXPLODE && e->type != EV_BURNUP)) continue;
        s_why.t = w->time;
        s_why.body = c->soi;
        if (e->type == EV_BURNUP) s_why.kind = WHY_HEAT;
        else if (!g_bodies[c->soi].hasSurface &&
                 v2d_len(v2d_sub(c->pos, body_pos(c->soi, w->time))) < g_bodies[c->soi].radius + WHY_DEEP_M)
            s_why.kind = WHY_DEEP;
        else if (fabs(w->time - c->crashT) < 0.25 && c->crashV > 0.0f) {   // the ground or the sea
            Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
            double sea = terrain_sea_level(c->soi);
            s_why.kind = sea > TERRAIN_NO_SEA && sea - terrain_height(c->soi, atan2(r.y, r.x)) > TD_DEEP
                         ? WHY_WATER : WHY_GROUND;
            s_why.speed = (int)((double)c->crashV + 0.5);
        } else s_why.kind = WHY_SHIP;
    }
}

int death_why_line(char *buf, int n) {
    char nm[16];
    int i;
    buf[0] = 0;
    switch (s_why.kind) {
    case WHY_GROUND: snprintf(buf, (size_t)n, "HIT GROUND AT %d M/S", s_why.speed); break;
    case WHY_WATER: snprintf(buf, (size_t)n, "HIT WATER AT %d M/S", s_why.speed); break;
    case WHY_SHIP: snprintf(buf, (size_t)n, "HIT ANOTHER CRAFT"); break;
    case WHY_HEAT: snprintf(buf, (size_t)n, "OVERHEATED"); break;
    case WHY_DEEP:
        for (i = 0; i < (int)sizeof nm - 1 && g_bodies[s_why.body].name[i]; i++) {
            char ch = g_bodies[s_why.body].name[i];
            nm[i] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch;
        }
        nm[i] = 0;
        snprintf(buf, (size_t)n, "SANK INTO %s", nm);
        break;
    default: return 0;
    }
    return 1;
}
