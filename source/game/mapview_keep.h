// mapview_keep.h - what the map remembers when it is closed: with FOCUS CRAFT on, the same craft in
// the middle at the same zoom the next time it opens. Header-only: tests/test_mapview.c.
#ifndef SKY_MAPVIEW_KEEP_H
#define SKY_MAPVIEW_KEEP_H

#include "../core/vec.h"
#include "../sim/world.h"

typedef struct {
    int valid, serial;      // serial: the world it was kept in (uids start again in each)
    int followUid, selUid;  // the craft in the middle, and the one selected
    float scale;            // pixels per metre
    Vec2d pan;              // the view's offset from the craft
} MvKeep;

static inline void mvk_clear(MvKeep *k) { k->valid = 0; }

// Keep the view on close: only a view held on a craft is kept (followUid > 0).
static inline void mvk_save(MvKeep *k, const World *w, int followUid, int selUid, float scale, Vec2d pan) {
    k->valid = followUid > 0;
    k->serial = w->serial;
    k->followUid = followUid;
    k->selUid = selUid;
    k->scale = scale;
    k->pan = pan;
}

// Index of the live craft with that uid, -1 = gone.
static inline int mvk_find(const World *w, int uid) {
    int i;
    if (uid <= 0) return -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].uid == uid) return i;
    return -1;
}

// The craft to centre on again (index), -1 = nothing kept for this world / the craft is gone.
static inline int mvk_follow(const MvKeep *k, const World *w) {
    return k->valid && k->serial == w->serial ? mvk_find(w, k->followUid) : -1;
}

#endif
