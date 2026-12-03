// world_take.h - which crafts the player may take control of. Host-compilable.
#ifndef SKY_WORLD_TAKE_H
#define SKY_WORLD_TAKE_H

#include "world.h"

// 1 = craft i can be flown next: not the one flown now, not another player's, not debris
// (a piece without a pod, probe or seat) and not a wreck.
int world_can_take(const World *w, int i);

#endif
