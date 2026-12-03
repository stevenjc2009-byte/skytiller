// test_aoa.c - PLANE-2: the angle of attack readout (game/hud_aoa.c): only for a craft with
// wings in the air, the right angle, and the stall flash at the wings' own stall angle.
#include <math.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_plane.h"
#include "game/hud_aoa.c"
#include "sim/aero_wing.h"
#include "sim/bodies.h"

static World s_w;

static int aoa_at(const Craft *c, double pathDeg, double off, double *deg, int *stall) {
    Craft k = *c;
    double th = pathDeg * SKY_PI / 180.0;   // flight path, 0 = straight up, CCW +
    Vec2d r = v2d(0.0, g_bodies[BODY_EARTH].radius + 1000.0);
    k.rot = wrap_angle(th + off * SKY_PI / 180.0);
    return hud_aoa(&k, r, v2d(-120.0 * sin(th), 120.0 * cos(th)), deg, stall);
}

TEST(aoa_reads_the_angle_and_the_stall) {
    Craft bp;
    int ci, p, o;
    tp_plane(&bp);
    ci = tf_spawn(&s_w, &bp);
    s_w.crafts[ci].grounded = 0;
    s_w.crafts[ci].parked = 0;
    for (p = -170; p <= 180; p += 25)
        for (o = -180; o <= 180; o += 3) {
            double deg = -1.0, a = fabs((double)o), f;
            int stall = -1;
            CHECK(aoa_at(&s_w.crafts[ci], p, o, &deg, &stall) == 1);
            CHECK_MSG(fabs(deg - a) < 1e-6, "path %d, nose %d off: reads %.2f", p, o, deg);
            f = a > 90.0 ? 180.0 - a : a;
            if (fabs(f - 15.0) > 0.5) CHECK_MSG(stall == (f > 15.0), "%d deg: stall %d", o, stall);
        }
    {   // the flash starts where the lift curve really breaks
        double deg;
        int stall;
        CHECK(aoa_at(&s_w.crafts[ci], 80, 14.9, &deg, &stall) && !stall);
        CHECK(aoa_at(&s_w.crafts[ci], 80, 15.1, &deg, &stall) && stall);
        CHECK(aero_wing_cl(0.35f, NULL) < aero_wing_cl(WING_STALL, NULL));
    }
}

TEST(aoa_only_for_wings_in_the_air) {
    Craft bp, c;
    double deg;
    int stall, ci, i;
    tf_ref2(&bp);
    ci = tf_spawn(&s_w, &bp);
    s_w.crafts[ci].grounded = 0;
    CHECK(aoa_at(&s_w.crafts[ci], 80, 5, &deg, &stall) == 0);   // a rocket: no readout
    tp_plane(&bp);
    ci = tf_spawn(&s_w, &bp);
    c = s_w.crafts[ci];
    c.grounded = 0;
    CHECK(aoa_at(&c, 80, 5, &deg, &stall) == 1);
    CHECK(hud_aoa(&c, v2d(0.0, g_bodies[BODY_EARTH].radius + 1000.0), v2d(2.0, 0.0), &deg, &stall) == 0);   // too slow
    CHECK(hud_aoa(&c, v2d(0.0, g_bodies[BODY_EARTH].radius + 900e3), v2d(7000.0, 0.0), &deg, &stall) == 0);  // no air
    c.grounded = 1;
    CHECK(aoa_at(&c, 80, 5, &deg, &stall) == 0);
    c.grounded = 0;
    for (i = 0; i < c.nparts; i++)
        if (g_parts[c.parts[i].def].kind == PK_WING) c.parts[i].state |= PS_DESTROYED;
    CHECK(aoa_at(&c, 80, 5, &deg, &stall) == 0);   // wings gone
}
