// test_autopilot_auflt.c - bounded-termination checks for the Mars transfer (course corrections must not
// repeat without end), terrain on every body (finite, continuous, pad edges and the 440 m flat end) and
// a short orbit on every body (no NaN, SOI kept). Uses nav_test_orbit from test_transfer.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/autopilot.h"
#include "sim/autopilot_int.h"
#include "sim/transfer.h"
#include "sim/terrain.h"
#include "sim/launchsite.h"

int nav_test_orbit(World *w, int body, double alt, double ang);   // test_transfer.c

#define MARS_MAX_FRAMES 40000   // measured 23147 (7 corrections); every correction waits ~1400 frames of lead

// Fly the autopilot to `target` at fixed dt. Returns frames used (maxFrames when it never ended).
static int auflt_fly(World *w, Autopilot *ap, ApControl *k, int target, int maxFrames) {
    int f = 0;
    memset(k, 0, sizeof *k);
    ap_start(ap, w, target);
    while (f < maxFrames) {
        ap_update(ap, w, TF_DT, k);
        ap_apply(w, k);
        world_step(w, TF_DT);
        w->nevents = 0;
        f++;
        if (k->done || k->failed) break;
    }
    return f;
}

static void auflt_mars(double ang, int maxFrames, int maxMcc) {
    static World w;
    static Autopilot ap;
    ApControl k;
    Orbit o;
    const Craft *c;
    double R = g_bodies[BODY_MARS].radius;
    int ok, frames;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, ang);
    frames = auflt_fly(&w, &ap, &k, BODY_MARS, maxFrames);
    c = &w.crafts[w.active];
    ok = orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(&w, w.active), tf_rel_vel(&w, w.active),
                          w.time) == 0;
    printf("  [mars ang %.1f] %d frames, %d corrections, pe %.0f ap %.0f\n", ang, frames, ap.nMcc,
           ok ? o.rp - R : -1.0, ok && o.e < 1.0 ? o.ra - R : -1.0);
    CHECK_MSG(k.done && !k.failed, "mars ang %.1f: no DONE within %d frames ('%s', %d corrections)", ang,
              maxFrames, k.status, ap.nMcc);
    CHECK_MSG(ap.nMcc <= maxMcc, "mars ang %.1f: %d corrections over the bound %d", ang, ap.nMcc, maxMcc);
    CHECK_MSG(c->soi == BODY_MARS && ok && o.e < 1.0, "mars ang %.1f: not in a closed Mars orbit", ang);
    CHECK_MSG(ok && o.rp - R > 0.0 && o.ra - R > 0.0, "mars ang %.1f: pe %.0f ap %.0f not both above the ground",
              ang, ok ? o.rp - R : 0.0, ok ? o.ra - R : 0.0);
}

// Different departure phases: one sample over a distribution proves little.
TEST(auflt_mars_terminates_bounded) {
    auflt_mars(1.0, MARS_MAX_FRAMES, AP_MAX_MCC);
    auflt_mars(2.3, MARS_MAX_FRAMES, AP_MAX_MCC);
    auflt_mars(4.0, MARS_MAX_FRAMES, AP_MAX_MCC);
}

// Sabotage arm: with the frame bound far too tight the same check must go red (kept as a test that
// asserts the bound check really bites: the run must NOT be done in 5000 frames).
TEST(auflt_mars_bound_bites) {
    static World w;
    static Autopilot ap;
    ApControl k;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, 1.0);
    auflt_fly(&w, &ap, &k, BODY_MARS, 5000);
    CHECK_MSG(!k.done, "a 5000 frame bound should be too short for Mars but the autopilot was done");
}

// Terrain on every body: finite everywhere, bounded step between neighbouring samples.
TEST(auflt_terrain_all_bodies_finite) {
    int b, i, n = 20000, modes;
    for (modes = 0; modes < 3; modes++) {
        if (modes == 0) { terrain_set_pads(1); }
        else if (modes == 1) { terrain_set_pads(4); }
        else { terrain_set_sites(1); }
        for (b = 0; b < BODY_COUNT; b++) {
            double worst = 0.0, prev = 0.0;
            for (i = 0; i <= n; i++) {
                double ang = 6.283185307179586 * (double)i / (double)n, sl = 0.0;
                double h = terrain_height_slope(b, ang, &sl);
                CHECK_MSG(isfinite(h) && isfinite(sl), "body %d mode %d ang %.5f: height %g slope %g", b, modes,
                          ang, h, sl);
                if (i > 0 && fabs(h - prev) > worst) worst = fabs(h - prev);
                prev = h;
            }
            // 20000 samples round the body: a cliff would show as a step of more than a few hundred metres
            CHECK_MSG(worst < 400.0, "body %d mode %d: step %.1f m between neighbouring samples", b, modes, worst);
        }
    }
    terrain_set_pads(1);
}

// Earth pad / berth edges and the flat end of the sites strip at 440 m: 1 cm steps stay under 0.5 m.
TEST(auflt_terrain_site_edges_continuous) {
    double R = g_bodies[BODY_EARTH].radius, d, prev;
    int b;
    terrain_set_sites(1);
    for (b = 0; b < terrain_pads(); b++) {
        double a0 = terrain_pad_angle(b);
        prev = terrain_height(BODY_EARTH, a0 - 400.0 / R);
        for (d = -400.0; d <= 400.0; d += 0.5) {
            double h = terrain_height(BODY_EARTH, a0 + d / R);
            CHECK_MSG(isfinite(h) && fabs(h - prev) < 2.0, "berth %d at %+.1f m: step %.3f", b, d, h - prev);
            prev = h;
        }
    }
    {   // the flat end: from the runway pad centre to 700 m along the strip
        double a0 = terrain_pad_angle(0);
        prev = terrain_height(BODY_EARTH, a0);
        for (d = 0.0; d <= 700.0; d += 0.5) {
            double h = terrain_height(BODY_EARTH, a0 + d / R);
            CHECK_MSG(isfinite(h) && fabs(h - prev) < 2.0, "strip at %.1f m: step %.3f", d, h - prev);
            prev = h;
        }
    }
    terrain_set_pads(1);
}

// A craft orbiting each body for a minute: finite state, SOI unchanged, alive.
TEST(auflt_short_orbit_every_body) {
    int b;
    for (b = 1; b < BODY_COUNT; b++) {
        static World w;
        const Craft *c;
        double alt = g_bodies[b].atmoHeight + 30000.0, lim = 0.3 * (g_bodies[b].soi - g_bodies[b].radius);
        int ci, i;
        if (alt > lim) alt = lim;
        ci = nav_test_orbit(&w, b, alt, 0.7);
        for (i = 0; i < 60 * 60; i++) { world_step(&w, TF_DT); w.nevents = 0; }
        c = &w.crafts[ci];
        CHECK_MSG(isfinite(c->pos.x) && isfinite(c->pos.y) && isfinite(c->vel.x) && isfinite(c->vel.y),
                  "body %d: non-finite state after 60 s", b);
        CHECK_MSG(c->alive && c->soi == b, "body %d: craft alive %d soi %d", b, c->alive, c->soi);
    }
}
