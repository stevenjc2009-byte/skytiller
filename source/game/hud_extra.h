// hud_extra.h - the newer flight screen readouts: TOO FAST, the planned burn countdown and the
// delta-v left in the rocket.
#ifndef SKY_HUD_EXTRA_H
#define SKY_HUD_EXTRA_H
#include "../sim/world.h"

void hud_extra_step(World *w);            // once a fixed step while flying with the map closed
void hud_extra_draw(const World *w);      // TOO FAST and the burn countdown, top screen
double hud_extra_dv(const World *w);      // hudn_dv of the flown craft, worked out twice a second

#endif
