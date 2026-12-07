// mapview_rules.h - small map decisions, header-only, no 3DS headers (tests/test_audit_auui3.c):
//   mvr_is_hulk      what the CRAFTS list dims and the DOCK lists leave out (one rule for both)
//   mvr_pan_limit    how far from the Sun the view centre may be panned
//   mvr_clamp_centre the centre pulled back inside that limit
//   mvr_nearest      the nearest of several candidate nodes under a finger
#ifndef SKY_MAPVIEW_RULES_H
#define SKY_MAPVIEW_RULES_H

#include <math.h>
#include "../core/vec.h"
#include "../sim/bodies.h"
#include "../sim/craft.h"

// A hulk is not a ship: a piece of debris, or a wreck (its last command part is gone, destroyedFlag; debris_class.c
// sorts it as DC_DEL_WRECK, i.e. as debris). The map still draws and selects hulks, so the CRAFTS list shows them,
// dimmed like debris; the DOCK autopilot lists are for ships that can fly or be docked with, so they leave them out.
static inline int mvr_is_hulk(const Craft *c) { return c->kind == CRAFT_DEBRIS || c->destroyedFlag != 0; }

// Radius of the whole system round the Sun (m): the furthest a body can be (circular orbits, parent chain summed).
static inline double mvr_system_radius(void) {
    double best = 0.0;
    int i;
    for (i = 1; i < BODY_COUNT; i++) {
        double r = 0.0;
        int id = i, hop = 0;
        while (id > 0 && id < BODY_COUNT && hop++ < BODY_COUNT) {
            r += g_bodies[id].orbitRadius;
            id = g_bodies[id].parent;
        }
        if (r > best) best = r;
    }
    return best;
}

// The view centre may go this far from the Sun: the furthest body plus half again (room to put it at the edge).
static inline double mvr_pan_limit(void) { return 1.5 * mvr_system_radius(); }

// centre moved straight toward the Sun until it is lim away; inside the limit it is returned as it was.
// A centre that is not a number comes back as the Sun's position (0, 0).
static inline Vec2d mvr_clamp_centre(Vec2d centre, double lim) {
    double d = sqrt(centre.x * centre.x + centre.y * centre.y);
    if (!(d == d) || isinf(d)) return v2d(0.0, 0.0);
    if (d <= lim || d <= 0.0) return centre;
    return v2d(centre.x * (lim / d), centre.y * (lim / d));
}

// d[0..n) = distance (px) of each candidate from the finger (INFINITY = not a candidate). The nearest one
// under `reach` wins; an exact tie goes to the lower index, so touch-down and touch-up agree. -1 = none.
static inline int mvr_nearest(const double *d, int n, double reach) {
    int i, best = -1;
    for (i = 0; i < n; i++)
        if (d[i] < reach && (best < 0 || d[i] < d[best])) best = i;
    return best;
}

#endif
