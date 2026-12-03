// net_hit.h - contacts between a craft of mine and another player's (collide_remote.c).
#ifndef SKY_NET_HIT_H
#define SKY_NET_HIT_H

#include "world.h"

#define NET_TOUCH_S 0.5    // s: contacts of the same pair closer than this are one touch
#define NET_SAME_S 1.0     // s: crashes of the same pair closer than this are one crash, seen twice

// Has c touched the craft with that uid within `window` s (world time, times the physics warp)?
int net_touched(const World *w, const Craft *c, int uid, double window);
void net_touch(const World *w, Craft *c, int uid);
// A HIT from another player's console: push and damage my craft, unless my console saw that crash
// itself (NET_SAME_S around h->t). If mine was far milder, the missing part of the push and the damage
// come on top. Returns 1 if it was applied. world_split is in staging.h.
int net_hit_apply(World *w, const NetHit *h);

#endif
