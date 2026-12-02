// test_wings_plane.c - FEAT-1: the reference plane (test_plane.c) flies on Earth with a fixed
// control: elevator trim and throttle are set once, SAS is off, nobody touches anything after.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_plane.h"

#define PLANE_TRIM -0.3f   // elevator trim (nose up when flying east)
#define PLANE_THR 0.25f    // throttle

// Starts level about 750 m up at 150 m/s, climbs, then settles: over a 60 s window the altitude moves
// by well under 1% (the slow drift left is the plane getting lighter as it burns fuel).
TEST(wings_plane_climbs_and_holds_altitude) {
    static World w;
    int ci = tp_fly(&w, 1000.0, 150.0, PLANE_THR), k, el;
    Craft *c = &w.crafts[ci];
    double a0, a300, lo = 1e9, hi = -1e9, vlo = 1e9, vhi = 0.0, gmax = 0.0;
    c->sas = 0;
    for (k = 0; k < c->nparts; k++)
        if (c->parts[k].def == P_ELEVATOR) c->parts[k].aux = PLANE_TRIM;
    el = tf_find(c, P_ELEVATOR);
    CHECK(el >= 0 && tf_find(c, P_WING_S) >= 0 && tf_find(c, P_JET_S) >= 0);
    a0 = tp_alt(&w, ci);
    tf_run(&w, 300.0);
    a300 = tp_alt(&w, ci);
    tf_run(&w, 300.0);
    for (k = 0; k <= 60; k++) {                    // the 60 s hold window, sampled every second
        double a = tp_alt(&w, ci), v = v2d_len(tf_rel_vel(&w, ci)), g = fabs(tp_gamma(&w, ci));
        if (a < lo) lo = a;
        if (a > hi) hi = a;
        if (v < vlo) vlo = v;
        if (v > vhi) vhi = v;
        if (g > gmax) gmax = g;
        if (k < 60) tf_run(&w, 1.0);
    }
    printf("  plane: start %.0f m, 300 s %.0f m, hold window %.0f..%.0f m, %.0f..%.0f m/s, |gamma| <= %.2f deg\n",
           a0, a300, lo, hi, vlo, vhi, gmax * 57.2958);
    CHECK(c->alive);
    CHECK(a300 > a0 + 500.0);                     // it climbed
    CHECK(lo > a300);                             // and did not fall back
    CHECK(hi - lo < 120.0);                       // holds altitude: < 120 m over 60 s
    CHECK(gmax < 1.5 * 3.14159265 / 180.0);       // flight path within 1.5 deg of level
    CHECK(vhi - vlo < 5.0 && vlo > 100.0);        // steady speed, well above the stall
    CHECK(c->parts[el].anim == PLANE_TRIM);       // the control never moved
    CHECK(c->thrustNow > 0.0f);                   // the jet is still burning
}
