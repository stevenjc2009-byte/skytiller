// runway.h - the flat runway strip beside the Earth pad (ASK-A11; the ground itself is in terrain.c).
// Host-compilable.
#ifndef SKY_RUNWAY_H
#define SKY_RUNWAY_H

#include "world.h"

#define RUNWAY_NEAR 200.0   // m: a ship this close above the old ground counts as standing on it

// A save from before the runway (world save version 7 and older): every ship on Earth standing on or
// near the ground where the runway changed it is moved up or down by just as much, so it stands on
// the new ground the way it stood on the old. Ships in flight or in orbit are left alone.
void runway_reseat_old(World *w);

#endif
