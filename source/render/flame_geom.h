// flame_geom.h - shape of a rocket engine's exhaust (pure maths, host-tested).
// The plume is a row of slices from the bell (t = 0) to its tip (t = 1). In thick air it is a
// narrow orange flame with a white core and bright shock diamonds and a ragged edge; as the air
// thins it widens, the diamonds stretch and fade, and in vacuum it is a wide, faint, soft fan.
#ifndef SKY_FLAME_GEOM_H
#define SKY_FLAME_GEOM_H

#include <stdint.h>

#define FL_SLICES 14     // slices along a plume close up
#define FL_DIAMONDS 5
// Slices for one flame `px` wide on screen that may use `share` draw objects (24 a slice: three
// bodies of 8 triangles; + 4 a shock diamond, *dia = 0 when there is no room for those).
int flame_slices(float px, int share, int *dia);

typedef struct {
    float wn;      // bell mouth width (m)
    float thr;     // throttle 0..1
    float ex;      // how far the plume spreads: 0 = sea level, 1 = vacuum
    int srb;       // solid booster: fatter, longer
    uint32_t seed;
    float time;    // wall clock (s)
} FlameIn;

typedef struct {
    float y;        // m below the bell mouth
    float l, r;     // left / right half width (m)
    float a;        // brightness 0..1 on the middle line
} FlameSlice;

typedef struct {
    float y, w, h, a;   // middle (m below the mouth), half width, half length, brightness
} FlameDiamond;

// Spread for an air pressure fraction (1 = sea level).
float flame_expand(float pressure);
// Plume length (m).
float flame_length(const FlameIn *f);
// n + 1 slices of the outer plume / the hot core. The widest slice is never wider at the bell
// than the bell itself (plus a hair), the last one has zero width and brightness.
void flame_outer(const FlameIn *f, FlameSlice *s, int n);
void flame_core(const FlameIn *f, FlameSlice *s, int n);
// Shock diamonds; returns how many (0 in thin air, at low throttle and on solid boosters).
int flame_diamonds(const FlameIn *f, FlameDiamond *d);

#endif
