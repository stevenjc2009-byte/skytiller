// dock_pick.h - the docked pairs of a craft, for choosing which one to undock when a stack
// holds three or more ships. Host-compilable.
#ifndef SKY_DOCK_PICK_H
#define SKY_DOCK_PICK_H

#include "craft.h"

typedef struct {
    uint8_t port;               // one of the two ports of the pair (the one with the lower index)
    uint8_t ownerA, ownerB;     // player who brought each side (Part.owner)
    char shipA[16], shipB[16];  // ship each side came with
} DockPick;

// Fill out with up to max docked pairs of c, in part order. Returns how many.
int dock_pick_list(const Craft *c, DockPick *out, int max);

#endif
