// velarrow.h - the white VELOCITY ARROW on the flight screen (VELOCITY ARROW setting).
#ifndef SKY_VELARROW_H
#define SKY_VELARROW_H

// Draws the arrow at (x, y) pointing along screen angle `ang` (0 = up, positive = left): a
// dark outline under a white shaft and head, 4 draw objects.
void velarrow_draw(float x, float y, float ang);

#endif
