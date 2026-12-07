// mapview_pick.h - which orbit line a tap on the map means. The distances come from mvg_nearest()
// (mapview_geom.h, pixels from the finger to the exact curve); this only decides. Header-only,
// tests/test_mappick.c.
#ifndef SKY_MAPVIEW_PICK_H
#define SKY_MAPVIEW_PICK_H

#include <math.h>

#define MVP_REACH 18.0   // px: a finger this near a line taps it (a fingertip covers ~15 px of the 320 x 240 screen)
#define MVP_TIE 4.0      // px: lines this close to the nearest one count as equally near: the earlier one wins

// d[0..n) = pixel distance to each line (INFINITY = none / under the ground), earliest = most wanted (the
// craft's own orbit first). Returns the line to take: the nearest within reach, but an earlier line wins when
// it is within MVP_TIE of the nearest. -1 = the tap missed every line.
static inline int mvp_pick(const double *d, int n, double reach) {
    double best = INFINITY;
    int i;
    for (i = 0; i < n; i++)
        if (d[i] < best) best = d[i];
    if (!(best <= reach)) return -1;
    for (i = 0; i < n; i++)
        if (d[i] <= best + MVP_TIE && d[i] <= reach) return i;
    return -1;
}

#endif
