// hud_nav.h - the flight screen's attitude ball and velocity arrow (settings NAVBALL, VELOCITY ARROW).
#ifndef SKY_HUD_NAV_H
#define SKY_HUD_NAV_H

#include "../core/vec.h"
#include "../sim/world.h"

// The ball in its panel at the bottom centre (HUD_DIAL_*); nothing when the NAVBALL setting is off.
// r, v: the craft's position and velocity relative to the body it is over.
void hud_nav_ball(const World *w, const Craft *c, Vec2d r, Vec2d v);
// The white arrow on its track round the craft; nothing when the setting is off, the craft is
// landed or crawling. Call once per drawn frame (it smooths the angle).
void hud_nav_arrow(const Craft *c, Vec2d v);

#endif
