// test_plane.h - the reference plane for the FEAT-1 tests (test_plane.c): Acorn Pod / Tank 1x4 /
// Swift Jet, a Short Wing pair on the tank at the centre of mass and an Elevator pair at
// the tail. Built nose-up like every design; it flies with the nose turned to the horizon.
#ifndef SKY_TEST_PLANE_H
#define SKY_TEST_PLANE_H

#include "sim/world.h"

void tp_plane(Craft *bp);
// Spawn tp_plane in a fresh world, flying level eastward (nose along the CCW tangent) at alt m
// above the terrain at the pad angle, at speed m/s; jet lit and spooled, throttle thr, SAS on.
int tp_fly(World *w, double alt, double speed, float thr);
// Altitude above mean radius (m) and the flight-path climb angle (rad) of craft ci.
double tp_alt(const World *w, int ci);
double tp_gamma(const World *w, int ci);

#endif
