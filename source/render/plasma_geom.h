// plasma_geom.h - shape of the re-entry glow (pure maths, host-tested). A soft sheet of columns
// (across the airflow) and rows (along it): it brightens smoothly ahead of the craft, peaks at
// its nose, and trails away behind as a flickering wake. Every border fades out to nothing.
#ifndef SKY_PLASMA_GEOM_H
#define SKY_PLASMA_GEOM_H

#include <stdint.h>

#define PLG_COLS 12     // cells across
#define PLG_ROWS 16     // cells along

typedef struct {
    float half, len;    // craft half width across the airflow, length along it (m)
    float k;            // strength 0..1
    uint32_t seed;
    float time;         // wall clock (s)
} PlasmaIn;

typedef struct {
    float fwd, side;    // m ahead of the craft's leading edge (negative = behind), m across
    float a;            // brightness 0..1
    float hot;          // 1 = white-yellow nose, 0 = red tail
} PlasmaPt;

// Grid point: col 0..PLG_COLS, row 0 (ahead) .. PLG_ROWS (end of the wake).
PlasmaPt plasma_pt(const PlasmaIn *in, int col, int row);

#endif
