// heat.h - re-entry heating per exposed part, cooling, burn-up. Host-compilable.
#ifndef SKY_HEAT_H
#define SKY_HEAT_H

#include "world.h"

// Heating coefficient K in q = K * sqrt(rho) * v^3 (tunable; tests use it as is).
extern float g_heatK;

// Update part temperatures of craft ci for one step. Uses each part's `exposed`
// (from aero_compute this step). Parts over maxTemp burn up (EV_BURNUP).
void heat_step(World *w, int ci, double speed, double rho, double pfrac, double dt);

// Heat flux above which the renderer should draw re-entry plasma on a part.
#define HEAT_PLASMA_FLUX 2.0e5f
// Cool craft ci's parts toward space (260 K) over dt seconds in one exact step: used
// while it is on rails (time warp), where heat_step does not run.
// Near the Sun it heats instead (walking the path over dt) and parts can burn up: the craft
// then has needSplit set.
void heat_cool_rails(World *w, int ci, double dt);

// Distance from the Sun's centre (m) inside which the player is warned and warp drops once:
// 20 Sun radii, where sunlight alone warms a craft past 800 K. Ordinary parts burn up at
// 7 to 10 Sun radii, heat shields at 1.3.
double heat_sun_warn_radius(void);

// Outside temperature (K) for a craft at world position craftPos, central body `body` at
// bodyPos, air pressure fraction pfrac. orbitAvg != 0 = average over a long step (sun and
// shadow weighted by the share of the orbit spent in each).
double heat_ambient(int body, Vec2d bodyPos, Vec2d craftPos, double pfrac, int orbitAvg);

#endif
