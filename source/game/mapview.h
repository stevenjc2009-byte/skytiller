// mapview.h - the orbital map, opened from the flight scene (SELECT).
// The world keeps simulating while the map is open, but the ship takes no input at all
// until it is closed (flight.c). The map picture is the touch screen, the numbers are on
// the top screen.
#ifndef SKY_MAPVIEW_H
#define SKY_MAPVIEW_H

#include "../sim/maneuver.h"
#include "../sim/world.h"

// Called when the map opens: focus the active craft's SOI body, zoom to fit
// its orbit (or the body if the craft is landed).
void mapview_open(const World *w);
// Closed: TIME WARP HERE stops, pop-up and lists go.
void mapview_close(World *w);
// Once per fixed step while open. L/R zoom, circle pad / C-stick / finger drag move the
// view, tap on the orbit line = ADD NODE / TIME WARP HERE, node handles, CRAFTS / BODIES.
void mapview_update(World *w, float dt);
// Top: craft, AP / PE / encounter, maneuver node, NAVIGATE TO numbers.
void mapview_draw_top(const World *w);
// Bottom: bodies, orbits of crafts (active bright, others dim), predicted encounter path,
// Ap/Pe markers, node handles, craft icons, flags, small buttons.
void mapview_draw_bottom(const World *w);
// NAVIGATE TO > FLY HERE AUTOMATICALLY tapped this step: the body (taken: next call -1).
int mapview_fly_request(void);
// NAVIGATE TO > LAND HERE tapped this step: 1 (taken: next call 0).
int mapview_land_request(void);
// Maneuver nodes > AUTO BURN tapped this step: the burns to fly, in order (room for
// MNV_PLAN_MAX). Returns how many (taken: next call 0).
int mapview_node_request(MnvBurn *out);
// DOCK panel > START tapped this step: craft index of the target (taken: next call -1).
int mapview_dock_request(void);

#endif
