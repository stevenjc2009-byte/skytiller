// dock_fuel.c - moving liquid fuel over a docked join (see dock_fuel.h).
#include <string.h>
#include "dock_fuel.h"
#include "dock.h"
#include "res_int.h"
#include "simint.h"

int dock_fuel_sides(const Craft *c, int *side) {
    int s[CRAFT_MAX_PARTS], i, k, tank[3] = { 0, 0, 0 }, moved;
    if (!side) side = s;
    if (c->nparts <= 0) return 0;
    // Part 0's own family tree: a docked pair is no parent link, so the tree ends at the port.
    for (i = 0; i < c->nparts; i++) side[i] = i == 0;
    do {
        moved = 0;
        for (i = 0; i < c->nparts; i++) {
            k = c->parts[i].parent;
            if (k < 0 || k >= c->nparts || side[i] == side[k]) continue;
            side[i] = side[k] = 1;
            moved = 1;
        }
    } while (moved);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        side[i] = !part_alive(p) ? 0 : side[i] ? 1 : 2;
        if (side[i] && res_in_pool(p, PC_FUEL)) tank[side[i]] = 1;
    }
    return dock_pairs(c) > 0 && tank[1] && tank[2];
}

static void sums(const Craft *c, const int *side, int which, double *fuel, double *room) {
    int i;
    *fuel = *room = 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        double cap = (double)part_cap(p), f = (double)p->fuel;
        if (side[i] != which || !res_in_pool(p, PC_FUEL)) continue;
        *fuel += f;
        if (cap > f) *room += cap - f;
    }
}

void dock_fuel_side(const Craft *c, int which, double *fuel, double *room) {
    int side[CRAFT_MAX_PARTS];
    *fuel = *room = 0.0;
    if (dock_fuel_sides(c, side)) sums(c, side, which, fuel, room);
}

int dock_fuel_blocked(const Craft *c, int dir, int player) {
    int side[CRAFT_MAX_PARTS], i, from = dir == FMOVE_IN ? 2 : 1;
    dock_fuel_sides(c, side);
    for (i = 0; i < c->nparts; i++)
        if (side[i] == from && c->parts[i].owner && c->parts[i].owner != player) return 1;
    return 0;
}

const char *dock_fuel_why_not(const Craft *c, int dir, int player) {
    double fuel[3], room[3];
    int from = dir == FMOVE_IN ? 2 : 1;
    if (!dock_fuel_sides(c, NULL)) return "NOT DOCKED";
    dock_fuel_side(c, 1, &fuel[1], &room[1]);
    dock_fuel_side(c, 2, &fuel[2], &room[2]);
    if (fuel[from] < FMOVE_MIN_KG) return "NO FUEL TO MOVE";
    if (room[3 - from] < FMOVE_MIN_KG) return "TANKS FULL";
    if (dock_fuel_blocked(c, dir, player)) return "NOT YOUR FUEL";
    return NULL;
}

int dock_fuel_tap(Craft *c, int dir, int player, const char **why) {
    *why = NULL;
    if (dir != FMOVE_IN && dir != FMOVE_OUT) return c->fuelMove;
    if (c->fuelMove == dir) { c->fuelMove = FMOVE_OFF; return c->fuelMove; }   // the running way again: stop
    *why = dock_fuel_why_not(c, dir, player);
    if (!*why) c->fuelMove = dir;
    return c->fuelMove;
}

int dock_fuel_pct(const Craft *c, int which) {
    double fuel, room;
    if (!dock_fuel_sides(c, NULL)) return -1;
    dock_fuel_side(c, which, &fuel, &room);
    return fuel + room > 0.0 ? (int)(100.0 * fuel / (fuel + room) + 0.5) : 0;
}

double dock_fuel_step(Craft *c, double dt, int player) {
    int side[CRAFT_MAX_PARTS], i, from = c->fuelMove == FMOVE_IN ? 2 : 1, to = 3 - from, last = -1;
    double have, room, skip, kg, before = 0.0, after = 0.0;
    if (c->fuelMove == FMOVE_OFF || dt <= 0.0) return 0.0;
    if (c->needSplit) return 0.0;   // broken parts: wait until they have come off
    if (!dock_fuel_sides(c, side) || dock_fuel_blocked(c, c->fuelMove, player)) { c->fuelMove = FMOVE_OFF; return 0.0; }
    sums(c, side, from, &have, &skip);
    sums(c, side, to, &skip, &room);
    kg = FMOVE_KGS * dt;
    if (kg >= have) { kg = have; c->fuelMove = FMOVE_OFF; }
    if (kg >= room) { kg = room; c->fuelMove = FMOVE_OFF; }
    if (kg <= 0.0) return 0.0;
    for (i = 0; i < c->nparts; i++) {   // out of every tank in proportion, into every tank by its room
        Part *p = &c->parts[i];
        double f = (double)p->fuel, cap = (double)part_cap(p);
        if (!side[i] || !res_in_pool(p, PC_FUEL)) continue;
        before += f;
        if (side[i] == from) f -= f * kg / have;
        else if (cap > f) { f += (cap - f) * kg / room; last = i; }
        if (f < 0.0) f = 0.0;
        p->fuel = (float)f;
        after += (double)p->fuel;
    }
    before += c->fuelOwed;
    if (last >= 0) {   // what the floats rounded off goes into the last tank: no fuel is made or lost
        Part *p = &c->parts[last];
        double f = (double)p->fuel, cap = (double)part_cap(p), g = f + before - after;
        p->fuel = (float)(g < 0.0 ? 0.0 : g > cap ? cap : g);
        after += (double)p->fuel - f;
    }
    c->fuelOwed = before - after;   // too small for that float: next step
    return kg;
}
