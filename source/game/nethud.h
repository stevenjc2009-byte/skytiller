// nethud.h - multiplayer on the screens: the other player's name tag / edge arrow in flight, the small
// HUD line (name, distance, relative speed, warp holder, reconnecting), race notices, and the second
// launch pad switch. Everything does nothing unless netgame_on(). Map parts: nethud_map.h.
#ifndef SKY_NETHUD_H
#define SKY_NETHUD_H

#include <stdint.h>
#include "../sim/world.h"

// Colour of a player's things (name, orbit line, map icon): player id 1..2, others grey.
uint32_t nethud_color(int player);

// Flight step: keeps the second launch pad in step with the session, posts race notices.
void nethud_step(World *w);
// Flight, top screen, after the HUD panels and after flight_view_draw (it uses g_fl.cam).
void nethud_draw_top(void);
// Map, top screen: the compact line.
void nethud_draw_map_top(void);

#endif
