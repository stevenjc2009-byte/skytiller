// dock_ships.c - the ships that make up a docked craft (see dock_ships.h).
#include <string.h>
#include "dock_ships.h"
#include "simint.h"

static uint32_t used_in(const Part *p, int n) {
    uint32_t m = 0;
    int i;
    for (i = 0; i < n; i++)
        if (part_alive(&p[i]) && p[i].ship >= 1 && p[i].ship <= CRAFT_SHIPS) m |= 1u << (p[i].ship - 1);
    return m;
}

uint32_t dock_ships_used(const Craft *c) { return used_in(c->parts, c->nparts); }

void dock_ships_join(Craft *a, int n0, const Craft *b) {
    uint8_t to[CRAFT_SHIPS + 1];
    uint32_t used = used_in(a->parts, n0);
    int i, k, s;
    memset(to, 0, sizeof to);   // 0 also = not given a slot yet
    for (i = n0; i < a->nparts; i++) {
        Part *p = &a->parts[i];
        s = p->ship <= CRAFT_SHIPS ? p->ship : 0;
        if (!to[s]) {
            for (k = 0; k < CRAFT_SHIPS && (used >> k & 1u); k++) {}
            if (k < CRAFT_SHIPS) {
                DockShip *d = &a->ships[k];
                if (s) *d = b->ships[s - 1];
                else {
                    memset(d, 0, sizeof *d);
                    memcpy(d->name, b->name, sizeof d->name);
                    d->name[sizeof d->name - 1] = 0;
                    d->been = b->been;
                    d->rec = b->rec;
                }
                used |= 1u << k;
                to[s] = (uint8_t)(k + 1);
            }
        }
        p->ship = to[s];
    }
}

void dock_ships_adopt(Craft *c) {
    uint32_t used;
    int i, k, own = 0, s = 0;
    for (i = 0; i < c->nparts; i++) {
        if (!part_alive(&c->parts[i])) continue;
        if (!c->parts[i].ship) own = 1;
        else if (!s) s = c->parts[i].ship;
    }
    if (!own && s >= 1 && s <= CRAFT_SHIPS) {
        const DockShip *d = &c->ships[s - 1];
        if (d->name[0]) memcpy(c->name, d->name, sizeof c->name);
        c->been = d->been;
        c->rec = d->rec;
        for (i = 0; i < c->nparts; i++)
            if (c->parts[i].ship == s) c->parts[i].ship = 0;
    }
    used = dock_ships_used(c);
    for (k = 0; k < CRAFT_SHIPS; k++)
        if (!(used >> k & 1u)) memset(&c->ships[k], 0, sizeof c->ships[k]);
}

void dock_ships_mark(Craft *c, uint32_t bits) {
    uint32_t used = dock_ships_used(c);
    int k;
    c->been |= bits;
    for (k = 0; k < CRAFT_SHIPS; k++)
        if (used >> k & 1u) c->ships[k].been |= bits;
}

uint32_t dock_ships_been(const Craft *c, int player) {
    uint32_t used = dock_ships_used(c), m = 0;
    int k;
    if (!c->rec.by || c->rec.by == player) m |= c->been;
    for (k = 0; k < CRAFT_SHIPS; k++)
        if ((used >> k & 1u) && (!c->ships[k].rec.by || c->ships[k].rec.by == player)) m |= c->ships[k].been;
    return m;
}

const char *dock_ships_far_name(const Craft *c, const int *side) {
    int i, s = -1;
    for (i = 0; i < c->nparts; i++) {
        if (side[i] != 2) continue;
        if (s >= 0 && s != c->parts[i].ship) return "OTHER SHIP";
        s = c->parts[i].ship;
    }
    return s >= 1 && s <= CRAFT_SHIPS && c->ships[s - 1].name[0] ? c->ships[s - 1].name : "OTHER SHIP";
}
