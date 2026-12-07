// world_int.h - pieces of world.c that remote.c / world_stop.c share. Not for UI code.
#ifndef SKY_WORLD_INT_H
#define SKY_WORLD_INT_H

#include "world.h"

int world_rails_ok(const World *w, const Craft *c);    // coasting, clear of air and hills
int world_put_on_rails(World *w, Craft *c);            // 1 = it has an orbit now
void world_move_parked(World *w, int i, double dt);
void world_move_rails(World *w, int i, double t0);     // t0 = world time before this move
int world_evict_slot(World *w);                        // frees a slot of mine, -1 = nothing to drop
// How many crafts world_add_craft can add right now WITHOUT dropping a ship: free slots (within my share of a
// shared world) plus the debris world_evict_slot would take. `skip` = a craft index that is being split (not
// counted), -1 = none. Callers that must not lose a ship (undock, a hatch, a fairing half) ask this first.
int world_room(const World *w, int skip);
// First event that must end rails warp for craft a inside t .. t + span: air / hills, the Sun's heat,
// SOI exit, encounter. Returns the world time to stop at, -1 = none; *why = WARP_WHY_*.
double world_next_stop(const Craft *a, double t, double span, int *why);

#endif
