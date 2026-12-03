// dock_fuel.h - moving liquid fuel over a docked join (GAME-4). Nothing moves by itself: the player
// switches it on (SYSTEMS tab, FUEL) and picks the way. "This ship" is the half that holds part 0
// (the ship that was flown into the dock, see dock_merge); the other half is everything docked to it.
// It stops by itself when the giving side is empty, the taking side is full, or they come apart.
// Engines still burn only their own side's fuel. Host-compilable.
#ifndef SKY_DOCK_FUEL_H
#define SKY_DOCK_FUEL_H

#include "craft.h"

enum { FMOVE_OUT = -1, FMOVE_OFF = 0, FMOVE_IN = 1 };   // Craft.fuelMove: out of / into this ship
#define FMOVE_KGS 150.0   // kg/s

// side[i] = 1 for parts of this ship, 2 for parts of the other, 0 for dead parts. Returns 1 when c
// is docked and both sides have liquid tanks. side may be NULL.
int dock_fuel_sides(const Craft *c, int *side);
// Liquid fuel and room (kg) of one side (1 or 2).
void dock_fuel_side(const Craft *c, int which, double *fuel, double *room);
// 1 if the side that would give holds a part another player brought (multiplayer ride): never taken.
// player = the one at this console (World.net.player); his own parts and untagged ones (0) are free to give.
int dock_fuel_blocked(const Craft *c, int dir, int player);
// One step: moves up to FMOVE_KGS * dt, switches c->fuelMove off when done. Returns the kg moved.
double dock_fuel_step(Craft *c, double dt, int player);

#endif
