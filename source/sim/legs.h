// legs.h - landing legs on uneven ground: each foot follows the ground under it.
#ifndef SKY_LEGS_H
#define SKY_LEGS_H

#include "craft.h"

// After a physics step. r, rot, angv: state relative to the SOI body; vUp: speed off the ground. touching: the craft touches the
// ground; hard: contact points that are not feet; nearGround: close enough for the ground to matter.
// A leg whose foot hangs over the ground gets longer until it touches; when that is not enough
// the legs on the other side get shorter. In flight every leg goes back to its normal
// length. Sets c->legLean.
void legs_adapt(Craft *c, Vec2d r, double rot, double angv, double vUp, int touching, int hard,
                int nearGround, double dt);

// How fast (rad/s) SAS leans a craft that stands on one side's feet only: slow in low gravity, so
// the lean never makes it hop.
double legs_lean_rate(double g, double halfExtent);

// A craft saved before the legs reached further has its feet in the ground: lift it out (no speed).
// Does nothing for a craft without legs, or one whose feet are already on or above the ground.
void legs_unbury(Craft *c, double time);

#endif
