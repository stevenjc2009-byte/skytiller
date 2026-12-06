// paint_fixture.h - the World + blueprint in tests/fixtures/paint_worldsave_v7.sav, written by the
// version-7 (0.2.0, no paint) writer. Never change the values: the binary file would no longer match.
#ifndef SKY_PAINT_FIXTURE_H
#define SKY_PAINT_FIXTURE_H

#include "worldsave_fixture.h"

// The v3 fixture plus values in the fields versions 4..7 added, so a shifted read shows.
static inline void paintfix_craft(Craft *c) {
    for (int i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        p->sizeW = i % 2 ? 1.5f : 0.0f;
        p->sizeH = i % 2 ? 2.5f : 0.0f;
        p->emptyFrac = 0.25f;
        p->seated = (uint8_t)(i % 2);
        p->ship = (uint8_t)(i == 1 ? 1 : 0);
    }
    c->been = 0x1209u;
    snprintf(c->ships[0].name, sizeof c->ships[0].name, "OLD_SHIP");
    c->ships[0].been = 5u;
}

static inline void paintfix_fill(World *w, Craft *bp) {
    wsfix_fill_v3(w, bp);
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++)
        if (w->crafts[k].nparts > 1) paintfix_craft(&w->crafts[k]);
    paintfix_craft(bp);
}

#endif
