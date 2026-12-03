// chute_geom.h - pure parachute helper (host-tested by tests/test_chutegeom.c).
#ifndef SKY_CHUTE_GEOM_H
#define SKY_CHUTE_GEOM_H

#include "../sim/craft.h"

#define CHUTE_LEAN 0.30f    // rad between neighbouring canopies, at most
#define CHUTE_FAN 0.45f     // rad the outermost canopies lean, at most

// How far this part's canopy leans from straight downwind (rad, + = to the craft's left) so
// several open canopies of one craft fan out instead of covering each other. `side` turns the
// order round when the craft hangs the other way up (+1 / -1).
float chute_lean(const Craft *c, const Part *p, float side);

#endif
