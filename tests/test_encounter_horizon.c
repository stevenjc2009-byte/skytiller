// test_encounter_horizon.c - a craft escaping the Sun still gets its planet encounter
// predicted (the Sun's SOI is "infinite", so the SOI-exit horizon used to be ~1e296 s).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "sim/orbit.h"
#include "sim/bodies.h"

TEST(encounter_sun_escape_finds_planet) {
    Orbit o;
    double gm = g_bodies[BODY_SUN].gm, dt, s, vesc, rk;
    Vec2d pk, r0, v0, rT, vT, u;
    int it, child = -1;
    double tEnter = -1.0, hz;
    bodies_init();
    pk = v2d_sub(body_pos(BODY_EARTH, 0.0), body_pos(BODY_SUN, 0.0));
    rk = v2d_len(pk);
    vesc = sqrt(2.0 * gm / rk);
    s = 1.6 * vesc;                       // well past escape: hyperbolic around the Sun
    dt = 0.3 * rk / s;
    {   // fly outward, 20 deg off radial, to meet Earth at t = dt
        double ca = cos(0.35), sa = sin(0.35);
        Vec2d rad = v2d_scale(pk, 1.0 / rk);
        u = v2d(rad.x * ca - rad.y * sa, rad.x * sa + rad.y * ca);
    }
    pk = v2d_sub(body_pos(BODY_EARTH, dt), body_pos(BODY_SUN, dt));
    r0 = v2d_sub(pk, v2d_scale(u, s * dt));
    v0 = v2d_scale(u, s);
    for (it = 0; it < 8; it++) {          // shoot: shift the start until the path hits Earth
        orbit_from_state(&o, BODY_SUN, gm, r0, v0, 0.0);
        orbit_state_at(&o, dt, &rT, &vT);
        r0 = v2d_add(r0, v2d_sub(pk, rT));
    }
    orbit_from_state(&o, BODY_SUN, gm, r0, v0, 0.0);
    orbit_state_at(&o, dt, &rT, &vT);
    CHECK(!isfinite(o.period));
    CHECK_MSG(v2d_len(v2d_sub(rT, pk)) < 0.2 * g_bodies[BODY_EARTH].soi, "aim miss %.0f m",
              v2d_len(v2d_sub(rT, pk)));
    hz = orbit_encounter_horizon(&o, 0.0);
    printf("  sun escape: horizon %.3g s, Earth met at %.3g s\n", hz, dt);
    CHECK_MSG(hz < 1e12, "horizon %.3g s", hz);
    CHECK(orbit_find_encounter(&o, 0.0, hz, &child, &tEnter) == 1);
    CHECK_MSG(child == BODY_EARTH && tEnter > 0.0 && tEnter <= dt, "child %d at %.3g", child, tEnter);
}
