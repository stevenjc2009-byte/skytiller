// debugmenu_place.h - DEBUG MENU teleport maths: put a craft in orbit or on the ground. Pure (World passed in,
// no screen, no g_game / g_fl) so the host tests run the real thing. debugmenu_move.c adds the screen side.
#ifndef SKY_DEBUGMENU_PLACE_H
#define SKY_DEBUGMENU_PLACE_H

#include "../sim/craft.h"
#include "../sim/world.h"

typedef struct { double ang, slope, clear; } DbgLand;   // where it stood, steepest ground there (tan), lowest clearance (m)

double dbg_sun_angle(const World *w, int body);   // rad, the sub-solar point
double dbg_orbit_alt(int body);                   // m above the mean radius

// Online (online != 0) the spot is chosen clear of other players' crafts (800 m in orbit, 150 m on the
// ground) and never on a launch pad or the runway; alone it is exactly the sub-solar point / flattest ground.
void dbg_place_orbit(World *w, Craft *c, int body, int online);
void dbg_place_land(World *w, Craft *c, int body, int online, DbgLand *info);

// The state every teleport leaves: at rest, cold, goals off (teleported), SOI set. Alone it also resets warp
// and the event list; online the warp belongs to the relay (the caller asks for 1x) and events stay.
void dbg_settle(World *w, Craft *c, int body, int landed, int online);

#endif
