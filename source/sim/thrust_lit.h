// thrust_lit.h - what the lit engines could push right now at full throttle (flight screen
// push-to-weight and the TOO FAST warning). Host-compilable.
#ifndef SKY_THRUST_LIT_H
#define SKY_THRUST_LIT_H

#include "craft.h"

// N at full throttle of every lit engine and booster that has something to burn, at air pressure
// fraction pfrac and airspeed vAir. Engines of a docked ship that sits upside down push against.
double craft_lit_thrust(const Craft *c, double pfrac, double vAir);

#endif
