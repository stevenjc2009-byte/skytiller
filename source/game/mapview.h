// mapview.h - the orbital map, opened from the flight scene (SELECT).
// The world keeps simulating while the map is open (flight scene still steps it
// and still applies rotation/throttle/staging keys); the map only changes the
// view and the bottom-screen panel.
#ifndef SKY_MAPVIEW_H
#define SKY_MAPVIEW_H

#include "../sim/world.h"

// Called when the map opens: focus the active craft's SOI body, zoom to fit
// its orbit (or the body if the craft is landed).
void mapview_open(const World *w);
// Once per fixed step while open. Map input: L/R zoom, touch drag pans,
// tap a body = focus it, tap a craft = select it, buttons on the bottom
// screen (focus craft, cycle focus body, "control" = world_set_active on the
// selected craft). May change w->active only through world_set_active.
void mapview_update(World *w, float dt);
// Top: bodies (discs, SOI rings faint), orbits of crafts (active bright,
// others dim), predicted SOI encounter path, Ap/Pe markers, craft icons, flags.
void mapview_draw_top(const World *w);
// Bottom: orbit numbers (Ap, Pe, period, time to Ap/Pe, encounter body + time),
// buttons. Uses source/ui/ui.h.
void mapview_draw_bottom(const World *w);
// NAVIGATE TO > FLY HERE AUTOMATICALLY tapped this step: the body (taken: next call -1).
int mapview_fly_request(void);
// Maneuver node editor > AUTO BURN tapped this step: node time and burn delta-v (SOI frame).
// 1 = asked (taken: next call 0).
int mapview_node_request(double *t, Vec2d *dv);

#endif
