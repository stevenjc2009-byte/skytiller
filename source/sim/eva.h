// eva.h - astronaut (EVA) movement helpers used by the physics step. The public EVA
// actions (world_eva / world_board / world_plant_flag) are declared in world.h.
#ifndef SKY_EVA_H
#define SKY_EVA_H

#include "world.h"

// Jetpack: EVA_THRUST * throttle along the astronaut's head direction while fuel lasts.
// Adds the world-frame force to *force and returns the thrust (N).
double eva_jetpack(Craft *c, double dt, Vec2d *force);

// Grounded astronaut: walk along the surface (evaWalkDir), brake when it is let go
// (EVA_BRAKE_A, unless the jetpack is on) and turn upright.
// r, v: state relative to the SOI body (v and *angv are modified).
void eva_ground(Craft *c, Vec2d r, Vec2d *v, double rot, double *angv, double dt);

// Ladder climbing (transient state in Craft.evaClimb/evaHost/evaPart/evaS, never saved).
// 1 while astronaut c holds a ladder: physics_step skips it, eva_climb_update moves it.
int eva_climbing(const Craft *c);
// Once per physics tick, after every craft has moved: grab / climb / let go for all astronauts.
void eva_climb_update(World *w, double dt);

#endif
