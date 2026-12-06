// test_ap_openpower.c - the landing autopilot's power check on a path that never comes back round
// (coming straight in from another body): the time it looks over is the way down, not one orbit.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot_int.h"
#include "sim/orbit.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include "sim/bodies.h"

// A probe pod with one tank, in shade-or-sun without any power source, falling in on an open path.
static const char *check(int air, int capsule, double charge) {
    static World w;
    static Craft bp;
    Craft *c;
    Orbit o;
    LandAp la;
    const Body *b = &g_bodies[BODY_MARS];
    double r = b->radius + 2.0 * b->atmoHeight, ec, cap;
    Vec2d rel, vel;
    int p, ci;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_BATT_PACK, p, ATT_SIDE_R, 0.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    c->soi = BODY_MARS;
    res_pool_get(c, PC_EC, &ec, &cap);
    res_pool_add(c, PC_EC, charge * cap - ec);
    rel = v2d(r, 0.0);
    {   // faster than escape, with its low point just above the ground: it never "comes round"
        double rp = b->radius + 100.0, v2 = 1.2 * 2.0 * b->gm / r;
        double vt = rp * sqrt(v2 - 2.0 * b->gm / r + 2.0 * b->gm / rp) / r;
        vel = v2d(-sqrt(v2 - vt * vt), vt);
    }
    c->pos = v2d_add(body_pos(BODY_MARS, w.time), rel);
    c->vel = v2d_add(body_vel(BODY_MARS, w.time), vel);
    orbit_from_state(&o, BODY_MARS, b->gm, rel, vel, w.time);
    CHECK_MSG(o.e >= 1.0, "set-up: the path should be open, e = %.2f", o.e);
    CHECK_MSG(o.rp > b->radius && o.rp < b->radius + 500.0, "set-up: low point %.0f m", o.rp - b->radius);
    memset(&la, 0, sizeof la);
    la.on = 1;
    la.air = air;
    la.capsule = capsule;
    la.rLow = b->radius + b->atmoHeight;
    return ap_land_power(&w, c, &o, &la);
}

TEST(appower_open_path_full_battery_passes) {
    {
        const char *a = check(2, 0, 1.0), *b = check(2, 1, 1.0), *d = check(0, 0, 1.0);
        CHECK_MSG(a == NULL, "air landing: %s", a ? a : "");
        CHECK_MSG(b == NULL, "capsule: %s", b ? b : "");
        CHECK_MSG(d == NULL, "airless: %s", d ? d : "");
    }
}

TEST(appower_open_path_flat_battery_is_refused) {
    const char *a = check(2, 0, 0.01), *d = check(0, 0, 0.01);
    printf("  flat: air %s, airless %s", a ? a : "allowed", d ? d : "allowed");
    puts("");
    CHECK_MSG(a != NULL, "air landing allowed on a nearly flat battery");
    CHECK_MSG(d != NULL, "airless landing allowed on a nearly flat battery");
}
