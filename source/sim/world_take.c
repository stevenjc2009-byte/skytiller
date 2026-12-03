// world_take.c - see world_take.h.
#include "world_take.h"

int world_can_take(const World *w, int i) {
    const Craft *c;
    if (i < 0 || i >= WORLD_MAX_CRAFTS || i == w->active) return 0;
    c = &w->crafts[i];
    return c->alive && !c->remote && !c->destroyedFlag && c->kind != CRAFT_DEBRIS;
}
