// lambert.h - 2D Lambert solver (universal variables): the velocity at r1 that carries a craft
// to r2 in exactly tof seconds around a body with gravitational parameter gm. One revolution
// at most. Host-compilable. Used by the docking autopilot's far rendezvous.
#ifndef SKY_LAMBERT_H
#define SKY_LAMBERT_H

#include "../core/vec.h"

// r1, r2: positions relative to the body (m). dir: +1 counter-clockwise, -1 clockwise.
// Returns 1 and v1 (at r1), v2 (at r2) on success, 0 when there is no such path.
int lambert2d(double gm, Vec2d r1, Vec2d r2, double tof, int dir, Vec2d *v1, Vec2d *v2);

#endif
