// astro_draw.h - the walking / floating astronaut (astro_geom.c's shapes behind the sprite's top
// rows). Owner lane-e, 2026-12-07.
#ifndef SKY_ASTRO_DRAW_H
#define SKY_ASTRO_DRAW_H

#include "craftdraw_int.h"

// Draws the astronaut part p when he walks or floats / falls and is big enough on screen; returns 1
// then. Returns 0 when the plain sprite should be drawn (standing still, tiny, builder).
int cd_draw_astronaut(const CdCtx *x, const Part *p, uint32_t tint);

#endif
