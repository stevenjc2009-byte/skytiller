// physics.h - one rigid-body physics step for one craft (gravity, thrust, aero,
// heat, contacts, devices). Host-compilable.
#ifndef SKY_PHYSICS_H
#define SKY_PHYSICS_H

#include "world.h"

// Advance craft ci from time t to t+dt. Integration is done relative to the SOI body
// (its own orbital motion is added back), so the Sun-centred frame never loses
// precision. Splitting (needSplit) is left to the caller (world_step).
void physics_step(World *w, int ci, double t, double dt);

// Engine pass (physics_engine.c): lights / drains / gimbals the active engines.
// u: gimbal command -1..1 (CCW +), or NAN to let SAS pick it from sasTorque (the
// torque wanted to stop the spin). vAir: airspeed (m/s, jets only). Returns total thrust (N);
// force is local-frame, torque about the com.
double physics_engines(Craft *c, double pfrac, double vAir, double dt, double u, double sasTorque,
                       Vec2d *forceLocal, double *torque);

// Total reaction-wheel torque of the craft's alive command parts (N*m), at least enough to
// turn the craft with WHEEL_MIN_ACC (rad/s^2): about 23 s for 90 degrees under SAS.
#define WHEEL_MIN_ACC 0.018
double physics_wheel_torque(const Craft *c);

#endif
