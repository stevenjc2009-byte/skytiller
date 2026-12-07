// nethud_role.h - how another player's craft is told apart on the map (pure, no libctru: host-tested in
// tests/test_nethud_role.c). When a remote player ejects (EVA) he has TWO crafts of his own: the astronaut
// and the empty ship. Only the astronaut carries his name; the empty ship shows as debris until he boards.
#ifndef SKY_NETHUD_ROLE_H
#define SKY_NETHUD_ROLE_H

#include "../sim/world.h"

// 1 = c is another player's empty ship (kind ROCKET, nobody aboard) while that same player has a live
// astronaut in w: it is shown as DEBRIS, not under his name. 0 = anything else (a probe with no astronaut
// of its owner stays named; the craft's kind and owner are never changed).
int nh_role_ghost(const World *w, const Craft *c);

#endif
