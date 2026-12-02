// test_sunheat.c - sunlight near the Sun heats a craft and burns it up; far out it does not.
// Both in normal flight (heat_step) and on rails during time warp (heat_cool_rails).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/heat.h"

#define RS (g_bodies[BODY_SUN].radius)

static int sun_craft(World *w, double rs, double vt) {
    Craft bp;
    int pod, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_HEATSHIELD_1, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(w, &bp);
    w->crafts[ci].soi = BODY_SUN;
    tf_place(w, ci, BODY_SUN, 0.4, RS * (rs - 1.0), 0, 0.0, vt);
    return ci;
}

// Seconds (up to `max`) until the pod burns up in normal flight, -1 = survived. *hot = end temp.
static double burn_time(double rs, double max, double *hot) {
    static World w;
    int ci = sun_craft(&w, rs, 0.0), pod = tf_find(&w.crafts[ci], P_POD1);
    double t;
    for (t = 0.0; t < max; t += 0.5) {
        heat_step(&w, ci, 0.0, 0.0, 0.0, 0.5);
        if (w.crafts[ci].parts[pod].state & PS_DESTROYED) return t;
    }
    *hot = (double)w.crafts[ci].parts[pod].temp;
    return -1.0;
}

TEST(sun_heat_by_distance) {
    static const double at[] = { 84.0, 40.0, 20.0, 14.0, 5.0, 2.0 };   // 84 Sun radii = Mercury
    double t[6], hot[6], prev = 0.0;
    int i;
    for (i = 0; i < 6; i++) {
        hot[i] = 9999.0;
        t[i] = burn_time(at[i], 20000.0, &hot[i]);
        printf("  %4.0f Sun radii: burns at %.0f s, end temp %.0f K\n", at[i], t[i], hot[i]);
    }
    for (i = 0; i < 4; i++) {
        CHECK_MSG(t[i] < 0.0, "burned at %.0f radii", at[i]);
        CHECK_MSG(hot[i] > prev, "not hotter closer in: %.0f K after %.0f K", hot[i], prev);
        prev = hot[i];
    }
    CHECK_MSG(hot[0] < 460.0, "Mercury's distance: %.0f K", hot[0]);
    CHECK_MSG(hot[2] > 700.0, "20 radii: %.0f K", hot[2]);
    CHECK_MSG(t[4] > 5.0 && t[4] < 3600.0, "5 radii: %.0f s", t[4]);   // warms first, then dies
    CHECK_MSG(t[5] > 0.0 && t[5] < t[4], "2 radii: %.0f s, 5 radii %.0f s", t[5], t[4]);
}

// A falling craft under high time warp: warp drops once at the warning line, and it burns up on the
// way past the Sun even when warp is put straight back on. A pass at 40 radii is harmless.
static int dive(double rpRadii, int *stops, double *minR) {
    static World w;
    double ra = 90.0 * RS, rp = rpRadii * RS, gm = g_bodies[BODY_SUN].gm;
    int ci = sun_craft(&w, 90.0, sqrt(2.0 * gm * rp / (ra * (ra + rp)))), k, uid = w.crafts[ci].uid, alive = 0;
    *stops = 0;
    *minR = 1e30;
    for (k = 0; k < 4000; k++) {
        double r;
        if (w.warpIndex < 10) w.warpIndex = 10;
        world_step(&w, TF_DT);
        for (int e = 0; e < w.nevents; e++)
            *stops += w.events[e].type == EV_WARP_STOP && w.events[e].part == WARP_WHY_SUN;
        w.nevents = 0;
        alive = 0;
        for (int i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (w.crafts[i].alive && w.crafts[i].uid == uid && tf_find(&w.crafts[i], P_POD1) >= 0) alive = 1;
        if (!alive) break;
        r = v2d_len(tf_rel_pos(&w, ci));
        if (r < *minR) *minR = r;
        if (*minR < 89.0 * RS && r > 88.0 * RS && k > 50) break;   // went round and is back out
    }
    return alive;
}

TEST(sun_heat_on_rails_warp) {
    int s1, s2, s3, a1, a2, a3;
    double m1, m2, m3;
    a1 = dive(40.0, &s1, &m1);
    a2 = dive(4.0, &s2, &m2);
    a3 = dive(15.0, &s3, &m3);
    printf("  closest 40 radii: alive %d stops %d (min %.1f); 4: alive %d stops %d (min %.1f); 15: alive %d stops %d (min %.1f)\n",
           a1, s1, m1 / RS, a2, s2, m2 / RS, a3, s3, m3 / RS);
    CHECK(a1 && s1 == 0);
    CHECK(!a2);
    CHECK_MSG(s2 == 1, "%d warp stops", s2);
    CHECK(a3 && s3 == 1);   // inside the warning line, but survivable
}
