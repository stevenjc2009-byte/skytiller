// dock_ships.h - the ships that make up a docked craft. Part.ship says which ship a part came with:
// 0 = the craft's own (Craft.name / been / rec), k + 1 = Craft.ships[k], a ship that docked on. Each keeps
// its own name, records and list of bodies visited, and flies off with them whichever port lets go first.
// A slot no part points at is free and zeroed. Host-compilable.
#ifndef SKY_DOCK_SHIPS_H
#define SKY_DOCK_SHIPS_H

#include "craft.h"

// Bit k = Craft.ships[k] is in use (some part carries it).
uint32_t dock_ships_used(const Craft *c);
// Parts n0.. of a were copied in from b: b, and every ship already docked on b, gets a slot in a.
// No slot left (over CRAFT_SHIPS): those parts count as a's own.
void dock_ships_join(Craft *a, int n0, const Craft *b);
// After a split: a piece without any of the craft's own parts becomes the ship of its first part.
// Slots nobody uses any more are cleared.
void dock_ships_adopt(Craft *c);
// Every ship of c has been at the bodies in bits.
void dock_ships_mark(Craft *c, uint32_t bits);
// Bodies the ships of `player` (0 = single player) in c have been to.
uint32_t dock_ships_been(const Craft *c, int player);
// Name of the ship docked on the half that holds part 0 (side[] of dock_fuel_sides, 2 = the far half);
// "OTHER SHIP" when there are several or it has no name.
const char *dock_ships_far_name(const Craft *c, const int *side);

#endif
