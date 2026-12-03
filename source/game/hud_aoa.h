// hud_aoa.h - angle of attack readout for craft with wings (PLANE-2). Pure logic, host-tested.
#ifndef SKY_HUD_AOA_H
#define SKY_HUD_AOA_H

#include "../sim/world.h"

// 1 when craft c (r, v relative to its body) has a wing and flies through air: *deg = angle
// between the nose and the flight path (0..180), *stall = 1 when the wings have stalled.
int hud_aoa(const Craft *c, Vec2d r, Vec2d v, double *deg, int *stall);

#endif
