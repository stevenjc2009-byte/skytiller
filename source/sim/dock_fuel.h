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
// Least fuel (kg) worth moving, and least room worth filling: a way starts when the giving side holds at least this
// much and the taking side has at least this much room. It used to be 0.5 kg, which left every sliver below that
// stranded (a tank at 0.3 kg could never be emptied, a tank 0.3 kg short never topped up). Ten grams is above the
// float noise of a full tank (a few grams at most), so dust that only rounding left behind is still refused.
#define FMOVE_MIN_KG 0.01

// side[i] = 1 for parts of this ship, 2 for parts of the other, 0 for dead parts. Returns 1 when c
// is docked and both sides have liquid tanks. side may be NULL.
int dock_fuel_sides(const Craft *c, int *side);
// Liquid fuel and room (kg) of one side (1 or 2).
void dock_fuel_side(const Craft *c, int which, double *fuel, double *room);
// 1 if the side that would give holds a part another player brought (multiplayer ride): never taken.
// player = the one at this console (World.net.player); his own parts and untagged ones (0) are free to give.
int dock_fuel_blocked(const Craft *c, int dir, int player);
// Why a way cannot start now, or NULL when it can: "NOT DOCKED", "NO FUEL TO MOVE", "TANKS FULL",
// "NOT YOUR FUEL". dir is FMOVE_IN (other ship -> this) or FMOVE_OUT (this ship -> other).
const char *dock_fuel_why_not(const Craft *c, int dir, int player);
// A tap on one way: stops it when it is the way already running, otherwise starts it (a running
// other way is switched over). Returns the new c->fuelMove. *why = the refusal text, or NULL.
int dock_fuel_tap(Craft *c, int dir, int player, const char **why);
// How full the tanks of one side (1 or 2) are, 0..100; -1 when not docked.
int dock_fuel_pct(const Craft *c, int which);
// One step: moves up to FMOVE_KGS * dt, switches c->fuelMove off when done. Returns the kg moved.
double dock_fuel_step(Craft *c, double dt, int player);

#endif
