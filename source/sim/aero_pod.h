// aero_pod.h - shield-first stability of a lone capsule (FLY-1, aero_pod.c). Host-compilable.
#ifndef SKY_AERO_POD_H
#define SKY_AERO_POD_H

#include "craft.h"

// Part index of the shield that should face the wind, or -1 when c is not a lone capsule
// (pod + heat shield + chutes / small fittings, nothing else).
int aero_pod_shield(const Craft *c);

// Torque (N*m, CCW +) toward shield-first flight, 0 for any other craft; adds its damping to
// *damp. (vlx, vly): unit direction the craft flies, in its own frame; q = dynamic pressure.
double aero_pod_torque(const Craft *c, double vlx, double vly, double q, double rho, double speed,
                       double *damp);

#endif
