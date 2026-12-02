// test_chute.c - an open parachute rips on dynamic pressure (0.5 * rho * v^2), not on
// speed alone: fast in thick air rips it, the same speed in thin high air does not.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/atmo.h"
#include "sim/staging.h"

// Pod + open chute; one staging_devices pass at (rho, speed). Returns 1 if the chute ripped.
static int chute_rips(double rho, double speed) {
    static World w;
    Craft bp;
    int pod, ch, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    ch = tf_find(&w.crafts[ci], P_CHUTE);
    w.crafts[ci].parts[ch].state |= PS_ACTIVE;
    staging_devices(&w, ci, rho, speed, -speed, 5000.0, TF_DT);
    return (w.crafts[ci].parts[ch].state & PS_DESTROYED) != 0 && tf_events(&w, EV_CHUTE_RIP, 1) == 1;
}

TEST(chute_rips_on_dynamic_pressure) {
    double sea = atmo_density(BODY_EARTH, 0.0), thin = atmo_density(BODY_EARTH, 20000.0);
    int seaFast = chute_rips(sea, 480.0), seaSlow = chute_rips(sea, 420.0);
    int thinFast = chute_rips(thin, 480.0), thinFaster = chute_rips(thin, 480.0 * sqrt(sea / thin) * 1.1);
    printf("  rho sea %.4f, 20 km %.5f: sea 480 m/s rip %d, 420 m/s %d; 20 km 480 m/s %d, %.0f m/s %d\n",
           sea, thin, seaFast, seaSlow, thinFast, 480.0 * sqrt(sea / thin) * 1.1, thinFaster);
    CHECK_MSG(thin < sea * 0.1, "20 km air not thin: %.5f", thin);
    CHECK(seaFast);       // still rips near today's 450 m/s at sea level
    CHECK(!seaSlow);
    CHECK(!thinFast);     // same speed, thin air: holds (before: ripped on speed alone)
    CHECK(thinFaster);    // thin air, same dynamic pressure as a sea-level rip: rips
}

// Drogue: opens where a main chute cannot (500 m/s at 7 km), and is let go once a main is fully open.
static int opens(int def, double speed, double alt, double rho) {
    static World w;
    Craft bp;
    int pod, ch, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, def, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    ch = tf_find(&w.crafts[ci], def);
    w.crafts[ci].parts[ch].state |= PS_ARMED;
    staging_devices(&w, ci, rho, speed, -speed, alt, TF_DT);
    return (w.crafts[ci].parts[ch].state & PS_ACTIVE) != 0;
}

TEST(chute_drogue_opens_early) {
    double rho = atmo_density(BODY_EARTH, 7000.0);
    CHECK(opens(P_DROGUE, 500.0, 7000.0, rho));
    CHECK(!opens(P_CHUTE, 500.0, 7000.0, rho));
    CHECK(opens(P_CHUTE, 200.0, 7000.0, rho));
    CHECK(!opens(P_DROGUE, 800.0, 7000.0, rho));
}

TEST(chute_drogue_released_by_main) {
    static World w;
    Craft bp;
    Craft *c;
    int pod, ci, dr, mn, i, n = 0;
    double rho = atmo_density(BODY_EARTH, 900.0);
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_DROGUE_RADIAL, pod, ATT_SIDE_R, 0.0f, 0) >= 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    dr = tf_find(c, P_DROGUE_RADIAL);
    mn = tf_find(c, P_CHUTE);
    c->parts[dr].state |= PS_ACTIVE | PS_CHUTE_FULL;
    c->parts[dr].anim = 1.0f;
    for (i = 0; i < 60; i++) staging_devices(&w, ci, rho, 90.0, -90.0, 900.0, TF_DT);
    CHECK(!(c->parts[dr].state & PS_DESTROYED));   // alone: it stays
    c->parts[mn].state |= PS_ACTIVE;
    for (i = 0; i < 180 && !(c->parts[dr].state & PS_DESTROYED); i++) {
        staging_devices(&w, ci, rho, 90.0, -90.0, 900.0, TF_DT);
        n++;
    }
    printf("  drogue let go %.2f s after the main opened\n", n * TF_DT);
    CHECK(c->parts[dr].state & PS_DESTROYED);
    CHECK(n > 20 && n < 170);                      // after the main filled, not at once
    CHECK(!(c->parts[mn].state & PS_DESTROYED));
}
