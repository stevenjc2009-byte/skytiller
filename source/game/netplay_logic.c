// netplay_logic.c - see netplay_logic.h.
#include "netplay_logic.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/bodies.h"
#include "../net/net_sync.h"
#include "../sim/launchsite.h"

struct NplStash {
    World world;
    Craft launched;
    int flightActive, worldSlot;
    double savedTime;
};

void npl_fresh(GameState *g) {
    world_init(&g->world);
    g->flightActive = 0;
    g->worldSlot = -1;
    g->savedTime = -1.0;
    memset(&g->launched, 0, sizeof g->launched);
}

NplStash *npl_begin(GameState *g) {
    NplStash *s = malloc(sizeof *s);
    if (!s) return NULL;
    s->world = g->world;
    s->launched = g->launched;
    s->flightActive = g->flightActive;
    s->worldSlot = g->worldSlot;
    s->savedTime = g->savedTime;
    npl_fresh(g);
    g->online = 1;
    return s;
}

void npl_end(GameState *g, NplStash *s) {
    if (!s) return;
    g->world = s->world;
    g->launched = s->launched;
    g->flightActive = s->flightActive;
    g->worldSlot = s->worldSlot;
    g->savedTime = s->savedTime;
    g->online = 0;
    free(s);
}

// The pad rule is one function with netsync_launch's own check (net_sync.c netsync_pad_near).
static int near_pad(const World *w, const Craft *o, const Craft *c) { return netsync_pad_near(w, o, c); }

int npl_on_site(int joined, int berth) { return joined && berth >= 0; }

int npl_link(int nsState) {
    if (nsState == NS_ON) return NPL_LINK_UP;
    return nsState == NS_REFUSED ? NPL_LINK_REFUSED : NPL_LINK_LOST;
}

// The other player whose craft, or whose parts docked to mine, stand on my pad.
int npl_pad_taker(const World *w, const Craft *c) {
    int i, k;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        if (!near_pad(w, o, c) || o->kind == CRAFT_DEBRIS) continue;
        if (o->remote) return o->remote;
        for (k = 0; k < o->nparts; k++)   // docked to mine, but his
            if (o->parts[k].owner && o->parts[k].owner != w->net.player) return o->parts[k].owner;
    }
    return 0;
}

int npl_pad_state(const World *w, const Craft *c) {
    int i, r = NPL_PAD_FREE;
    if (npl_pad_taker(w, c)) return NPL_PAD_TAKEN;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        if (!near_pad(w, o, c) || o->kind == CRAFT_DEBRIS) continue;
        r = NPL_PAD_MINE;
    }
    return r;
}

void npl_pad_clear(World *w, const Craft *c) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (near_pad(w, &w->crafts[i], c) && !w->crafts[i].remote) w->crafts[i].alive = 0;
}

int npl_own_craft(const World *w) {
    int i, astro = -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive || c->remote || c->destroyedFlag) continue;
        if (c->kind == CRAFT_ROCKET) return i;
        if (c->kind == CRAFT_ASTRONAUT && astro < 0) astro = i;
    }
    return astro;
}

int npl_nearest_any(const World *w) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    double best = 1e300;
    int i, pick = -1;
    if (!a) return -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        double d;
        if (i == w->active || !c->alive || c->destroyedFlag || c->kind == CRAFT_DEBRIS) continue;
        d = v2d_len(v2d_sub(c->pos, a->pos));
        if (d < best) { best = d; pick = i; }
    }
    return pick;
}
