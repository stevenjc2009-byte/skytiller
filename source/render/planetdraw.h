// planetdraw.h - the world behind the crafts (top screen): sky, stars, Sun,
// distant bodies, terrain of the nearby body. Style: docs/art-style.md "World".
#ifndef SKY_PLANETDRAW_H
#define SKY_PLANETDRAW_H

#include "camera.h"

// Once at startup (bodies_init() must have run). Builds any cached tables.
void planetdraw_init(void);

// Draw the full background for a view `cam` (sized sw x sh) at universal time
// t. `focus` = SOI body of the camera target (sky colour/altitude come from
// it). Order: sky gradient (atmo_sky_t of the camera altitude: skyLow ->
// skyHigh -> black, with a horizon glow), stars fading in as the sky darkens,
// Sun glow, every body whose disc is visible (far: filled disc in mapColor;
// near: terrain silhouette sampled from terrain_height along the visible arc,
// filled in surface/rock/deep bands, no outlines), launch pad on Earth.
// Cost target: < 3 ms on Old 3DS, < 400 draw objects.
void planetdraw_world(const Camera *cam, double t, int focus, float sw, float sh);

// Earth's sea drawn by the last planetdraw_world(), again, see-through, over the crafts
// (submerged parts look under water) plus the waterline. Call after the crafts.
void planetdraw_sea_front(void);

#endif
