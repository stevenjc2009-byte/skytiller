// nethud_role.c - see nethud_role.h.
#include "nethud_role.h"

int nh_role_ghost(const World *w, const Craft *c) {
    int i;
    if (!w || !c || !c->remote || c->kind != CRAFT_ROCKET || c->crew > 0) return 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *a = &w->crafts[i];
        if (a->alive && a->kind == CRAFT_ASTRONAUT && a->remote == c->remote) return 1;
    }
    return 0;
}
