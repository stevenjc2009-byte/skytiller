// savethumb.c - see savethumb.h.
#include <stdlib.h>
#include <string.h>
#include "savethumb.h"
#include "worldsave_fmt.h"
#include "../sim/blueprint.h"
#include "../sim/bodies.h"
#include "../sim/craft.h"

int savethumb_pick(const World *w) {
    const Craft *a;
    int near = -1, any = -1;
    double best = 0.0;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return -1;
    a = &w->crafts[w->active];
    if (a->alive && a->kind == CRAFT_ROCKET) return w->active;
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive || c->kind != CRAFT_ROCKET || c->nparts <= 0) continue;
        if (any < 0) any = i;
        if (!a->alive || c->soi != a->soi) continue;
        double d = v2d_len(v2d_sub(c->pos, a->pos));
        if (near < 0 || d < best) { near = i; best = d; }
    }
    if (near >= 0) return near;
    if (any >= 0) return any;
    return a->alive && a->nparts > 0 ? w->active : -1;
}

// Canopies, solar wings, antennas and drills would make the rocket a few pixels small.
static void fold_up(Craft *c) {
    for (int i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (g_parts[p->def].kind == PK_CHUTE) {
            p->state &= (uint8_t)~(PS_ACTIVE | PS_CHUTE_FULL | PS_ARMED);
            p->anim = 0.0f;
        }
        if (p->state & PS_DEPLOYED) {
            p->state &= (uint8_t)~PS_DEPLOYED;
            p->anim = 0.0f;
        }
    }
}

int savethumb_make(const void *data, size_t size, SaveThumb *t) {
    World *w = (World *)malloc(sizeof(World));
    Craft *bp = (Craft *)malloc(sizeof(Craft));
    memset(t, 0, sizeof *t);
    if (data && w && bp && wsfmt_decode(data, size, w, bp, NULL) == WSF_OK) {
        int i = savethumb_pick(w);
        memcpy(t->name, w->saveName, sizeof t->name);
        t->name[sizeof t->name - 1] = 0;
        if (i >= 0) {
            const Craft *a = &w->crafts[w->active];
            float x0, y0, x1, y1;
            t->craft = w->crafts[i];
            craft_relayout(&t->craft);   // as LOAD does: part sizes may have changed since
            fold_up(&t->craft);
            t->body = a->alive ? a->soi : t->craft.soi;   // where the player is
            craft_bounds(&t->craft, &x0, &y0, &x1, &y1);
            t->cx = (x0 + x1) * 0.5f;
            t->cy = (y0 + y1) * 0.5f;
            t->w = x1 - x0;
            t->h = y1 - y0;
            t->ok = t->craft.nparts > 0 && t->body >= 0 && t->body < BODY_COUNT;
        }
    }
    free(w);
    free(bp);
    return t->ok;
}

float savethumb_scale(const SaveThumb *t, float boxW, float boxH) {
    float w = t->w > 0.5f ? t->w : 0.5f, h = t->h > 0.5f ? t->h : 0.5f;
    float sw = boxW / w, sh = boxH / h;
    return sw < sh ? sw : sh;
}

float savethumb_stretch(const SaveThumb *t, float scale) {
    float px = (t->w > 0.5f ? t->w : 0.5f) * scale;
    return px > 0.0f && px < SAVETHUMB_MIN_W ? SAVETHUMB_MIN_W / px : 1.0f;
}
