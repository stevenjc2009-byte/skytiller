// eva.h - astronaut (EVA) movement helpers used by the physics step. The public EVA
// actions (world_eva / world_board / world_plant_flag) are declared in world.h.
#ifndef SKY_EVA_H
#define SKY_EVA_H

#include "world.h"

// Getting out (world_eva_pod): the astronaut appears at the pod's hatch - on the pod's right side, at
// the pod's height, clear of the widest part of the craft at or below that height (at most
// EVA_HATCH_REACH m past the pod's own side) plus EVA_HATCH_GAP. On the pad he falls from there.
#define EVA_HATCH_GAP 0.05f
#define EVA_HATCH_REACH 2.0f
// The fall from the hatch of a landed ship does no crash damage until his first ground contact, or for
// this many s (steve/lead 2026-12-07). Later falls (off a ladder, a ship) are crashes again.
#define EVA_GRACE_S 8.0
// A loaded astronaut gets that grace again only when he is within EVA_GRACE_ALT m of the ground and slower than
// EVA_GRACE_SPEED m/s relative to it (a hatch drop in progress), never one coming in from orbit.
#define EVA_GRACE_ALT 50.0
#define EVA_GRACE_SPEED 15.0
// Centre of the astronaut when he steps out of pod part `part` of craft c, in c's part frame.
Vec2f eva_hatch_local(const Craft *c, int part);

// Jetpack: EVA_THRUST * throttle along the astronaut's head direction while fuel lasts.
// Adds the world-frame force to *force and returns the thrust (N).
double eva_jetpack(Craft *c, double dt, Vec2d *force);

// Grounded astronaut: walk along the surface (evaWalkDir), brake when it is let go
// (EVA_BRAKE_A, unless the jetpack is on) and turn upright.
// r, v: state relative to the SOI body (v and *angv are modified).
void eva_ground(Craft *c, Vec2d r, Vec2d *v, double rot, double *angv, double dt);

// An astronaut loaded from a save: walk input clamped to -1..1, and a short crash grace when he was low over the
// ground and slow (the grace is not saved, so a fall from the hatch that was still going on would otherwise hurt).
// `time` = the world's time. Called by the loader; touches nothing else.
void eva_fix_loaded(Craft *c, double time);

// Ladder climbing (transient state in Craft.evaClimb/evaHost/evaPart/evaS, never saved).
// 1 while astronaut c holds a ladder: physics_step skips it, eva_climb_update moves it.
int eva_climbing(const Craft *c);
// Once per physics tick, after every craft has moved: grab / climb / let go for all astronauts.
void eva_climb_update(World *w, double dt);

#endif
