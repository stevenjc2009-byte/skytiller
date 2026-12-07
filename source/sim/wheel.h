// wheel.h - landing gear wheels (PK_WHEEL, PLANE-1): a round tyre that rolls with very little drag.
// Host-compilable. The contact itself is a point of collide.c.
#ifndef SKY_WHEEL_H
#define SKY_WHEEL_H

#include "craft.h"

#define WHEEL_MU 0.02        // rolling drag, share of the weight on the wheel
#define WHEEL_PARK_V 0.5     // m/s: an unpowered craft slower than this stands as if braked (nothing at this speed)
#define WHEEL_HOLD_V 0.40    // m/s: below this the parking brake holds fully; between the two it fades out

Vec2f wheel_hub(const Part *p);      // centre of the tyre (craft local)
float wheel_radius(const Part *p);   // m
// Grip along the ground of wheel p of craft c (grip = what braked rubber has), ground speed vt:
// PS_DEPLOYED = brakes on. Nothing pushing or driving and nearly still: the parking brake holds, fading
// out smoothly between WHEEL_HOLD_V and WHEEL_PARK_V (continuous in vt).
double wheel_mu(const Craft *c, const Part *p, double grip, double vt);
// How far a craft fresh from the builder must turn to stand on its wheels (rad CCW): about +-90 deg for
// a plane (two or more wheels, all on one side, before and behind the com, nothing hanging below the
// line of its tyres), else 0. Off 90 by the tilt that puts both ends on the ground when the wheels sit
// on parts of different widths.
double wheel_spawn_turn(const Craft *c);
// For such a plane: the height of its com over the ground in that stance (m). 0 for any other craft.
double wheel_spawn_depth(const Craft *c);

#endif
