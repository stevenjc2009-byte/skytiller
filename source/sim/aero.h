// aero.h - per-part aerodynamics with occlusion, fin lift, parachute drag.
// Host-compilable.
#ifndef SKY_AERO_H
#define SKY_AERO_H

#include "craft.h"

typedef struct {
    Vec2d force;   // world frame (N)
    double torque; // N*m about com (CCW +)
    double damp;   // rotational damping coefficient (N*m*s), applied implicitly
} AeroOut;

// vAir: velocity of the craft com relative to the air (= relative to the SOI body).
// Updates every part's `exposed` (0..1). With rho <= 0 everything is zero and
// exposure is still computed (for heating it does not matter).
void aero_compute(Craft *c, Vec2d vAir, double rho, AeroOut *out);

#endif
