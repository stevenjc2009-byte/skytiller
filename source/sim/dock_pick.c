// dock_pick.c - list the docked pairs of a craft with who and which ship is on each side.
#include <stdio.h>
#include "dock_pick.h"
#include "dock.h"

static const char *ship_name(const Craft *c, const Part *p) {
    return p->ship && p->ship <= CRAFT_SHIPS ? c->ships[p->ship - 1].name : c->name;
}

int dock_pick_list(const Craft *c, DockPick *out, int max) {
    int i, j, n = 0;
    for (i = 0; i < c->nparts && n < max; i++) {
        if (!dock_is_docked(c, i)) continue;
        j = c->parts[i].dockWith - 1;
        if (j <= i || j >= c->nparts) continue;          // each pair once
        out[n].port = (uint8_t)i;
        out[n].ownerA = c->parts[i].owner;
        out[n].ownerB = c->parts[j].owner;
        snprintf(out[n].shipA, sizeof out[n].shipA, "%.15s", ship_name(c, &c->parts[i]));
        snprintf(out[n].shipB, sizeof out[n].shipB, "%.15s", ship_name(c, &c->parts[j]));
        n++;
    }
    return n;
}
