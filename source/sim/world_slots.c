// world_slots.c - craft slots of the world: adding, evicting, nearest, letting go of the controls.
#include "world.h"
#include "simint.h"
#include "remote.h"
#include "world_int.h"
#include "debris_class.h"

// Debris that world_evict_slot may take (pass 0): not the active craft, not another player's, not waiting to be
// split, not marked KEEP and with nobody aboard. A craft with crew is never swept or evicted (crew rule).
static int free_debris(const World *w, int i) {
    const Craft *c = &w->crafts[i];
    return i != w->active && c->alive && !c->remote && !c->needSplit && c->kind == CRAFT_DEBRIS && !craft_kept(c) &&
           c->crew <= 0;
}

int world_room(const World *w, int skip) {
    int i, freeSlots = 0, debris = 0, head;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        if (!w->crafts[i].alive && i != w->active) freeSlots++;
        else if (i != skip && free_debris(w, i)) debris++;
    }
    if (w->net.cap > 0) {   // my share: past it every add evicts one of mine
        head = w->net.cap - world_count_mine(w);
        if (head < 0) head = 0;
        if (head < freeSlots) freeSlots = head;
    }
    return freeSlots + debris;
}

// World full: free one slot so a separating lander or an astronaut is never refused.
// First choice the debris farthest from the active craft (not KEEP, no crew aboard); if there is none, the
// farthest unmanned rocket (no crew aboard; never an astronaut, never KEEP). Never the craft being split
// (needSplit is held set by world_split) or one still waiting to be split.
int world_evict_slot(World *w) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    int pass, i, pick = -1;
    for (pass = 0; pass < 2 && pick < 0; pass++) {
        double best = -1.0;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &w->crafts[i];
            double d;
            if (i == w->active || !c->alive || c->remote || c->needSplit || c->crew > 0 || craft_kept(c)) continue;   // never another player's
            if (pass == 0 ? c->kind != CRAFT_DEBRIS : (c->kind != CRAFT_ROCKET || c->crew > 0))
                continue;
            d = a ? v2d_len(v2d_sub(c->pos, a->pos)) : 0.0;
            if (d > best) { best = d; pick = i; }
        }
        if (pick >= 0 && pass == 1 && a)
            world_push_event(w, EV_CRAFT_DROPPED, w->crafts[pick].pos, w->crafts[pick].vel,
                             0.0f, w->active, 0);
    }
    if (pick >= 0) w->crafts[pick].alive = 0;
    return pick;
}

int world_nearest_craft(const World *w) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    double best = 1e300;
    int i, pick = -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        double d;
        if (i == w->active || !c->alive || c->remote || c->destroyedFlag || c->kind == CRAFT_DEBRIS) continue;
        d = a ? v2d_len(v2d_sub(c->pos, a->pos)) : (double)i;
        if (d < best) { best = d; pick = i; }
    }
    return pick;
}

int world_add_craft(World *w, const Craft *c) {
    int i;
    if (w->net.cap > 0 && world_count_mine(w) >= w->net.cap) {   // my share is used up
        i = world_evict_slot(w);
        if (i < 0 || world_count_mine(w) >= w->net.cap) return -1;
    }
    else for (i = 0; i < WORLD_MAX_CRAFTS; i++)   // the dead active slot stays empty: the UI
        if (!w->crafts[i].alive && i != w->active) break;   // still points at it
    if (i == WORLD_MAX_CRAFTS) i = world_evict_slot(w);
    if (i < 0) return -1;
    w->crafts[i] = *c;
    w->crafts[i].alive = 1;
    w->crafts[i].uid = w->nextUid++;
    w->crafts[i].remote = 0;
    if (w->active < 0 && !w->net.player) w->active = i;   // multiplayer: a split piece is not what I fly
    return i;
}

void world_release_controls(World *w) {
    Craft *c;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return;
    c = &w->crafts[w->active];
    c->rotInput = 0.0f;   // held stick / walk input would keep acting with no one flying
    c->evaWalkDir = 0;
    c->evaClimb = 0.0f;
    c->rcsX = c->rcsY = 0.0f;
    if (c->kind == CRAFT_ASTRONAUT) c->throttle = 0.0f;
}
