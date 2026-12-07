// legs.h - landing legs (fixed length, see legs.c).
#ifndef SKY_LEGS_H
#define SKY_LEGS_H

#include "craft.h"

// A craft saved before the legs reached further has its feet in the ground: lift it out (no speed).
// Does nothing for a craft without legs, or one whose feet are already on or above the ground.
void legs_unbury(Craft *c, double time);

#endif
