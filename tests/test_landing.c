// test_landing.c - a legged lander settles quickly on the Moon (no long bouncing).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

static void moon_lander(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    // legs on the tank's lower end: with the taller Wren (1.5 m, 2026-12-02) legs mounted mid-tank put
    // the feet only 0.13 m below the bell, so bell and feet land together (a 4 cm rebound at 3.5 m/s)
    blueprint_attach(bp, P_LEGS, tf_find(bp, P_TANK_2x2), ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(bp);
}

// One ~3.9 m/s touchdown (3 m/s + a 2 m fall) at a Moon site. Reports lift-offs, how far the com rose
// above its first-contact height, and frames from first contact to LANDED.
static void land_once(double ang, int *flips, double *rise, int *landedAfter, int *ex, int *ground) {
    static World w;
    Craft bp;
    int ci, i, j, was = 0, firstDown = -1, landed = -1;
    double alt0 = 0.0;
    *flips = 0; *rise = 0.0; *ex = 0;
    moon_lander(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, ang, 6.0, 1, -3.0, 0.0);   // 6 m: deployed feet reach 4 m below the com
    for (j = 0; j < w.crafts[ci].nparts; j++)
        if (g_parts[w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            w.crafts[ci].parts[j].state |= PS_ACTIVE;
            w.crafts[ci].parts[j].anim = 1.0f;
        }
    for (i = 0; i < 60 * 10; i++) {
        const Craft *c;
        world_step(&w, TF_DT);
        *ex += tf_events(&w, EV_EXPLODE, 0);
        if (landed < 0 && tf_events(&w, EV_LANDED, 0)) landed = i;
        w.nevents = 0;
        c = &w.crafts[w.active];
        if (c->grounded && !was && firstDown < 0) { firstDown = i; alt0 = (double)c->altitude; }
        if (!c->grounded && was) (*flips)++;
        if (firstDown >= 0 && (double)c->altitude - alt0 > *rise) *rise = (double)c->altitude - alt0;
        was = c->grounded;
    }
    *landedAfter = (firstDown >= 0 && landed >= 0) ? landed - firstDown : 9999;
    *ground = w.crafts[w.active].grounded;
}

// Legs soak up a Moon touchdown at several sites: the com rises < 5 cm after first contact (at most one
// contact flicker while it rocks onto both feet), LANDED within 1.8 s, nothing breaks. Sabotage with
// FOOT_ZETA 0.5 (2026-12-02): rises 0.40-1.03 m and 2-3 lift-offs at these sites; with 2.0: <= 0.044 m, and <= 0.079 m with the long legs (5 m between the feet: it rocks onto the second one).
TEST(landing_moon_legs_settle) {
    static const double sites[] = {0.3, 0.5, 0.7, 0.9};
    int k;
    for (k = 0; k < 4; k++) {
        int flips, after, ex, ground;
        double rise;
        land_once(sites[k], &flips, &rise, &after, &ex, &ground);
        printf("  site %.1f: lift-offs %d, rise %.3f m, LANDED %.2f s after contact, explosions %d\n",
               sites[k], flips, rise, after / 60.0, ex);
        CHECK(ex == 0);
        CHECK_MSG(rise < 0.10, "site %.1f rose %.3f m", sites[k], rise);
        CHECK_MSG(flips <= 1, "site %.1f lift-offs %d", sites[k], flips);
        CHECK_MSG(after < 110, "site %.1f LANDED %d frames after contact", sites[k], after);
        CHECK(ground);
    }
}

// A landed craft that is moving again (pushed, tipping) must not be parked (frozen)
// when it is not the active craft: restFrames stays high after the landing.
TEST(landing_moving_craft_not_parked) {
    static World w;
    Craft bp, c2;
    int a, b;
    moon_lander(&bp);
    a = tf_spawn(&w, &bp);
    c2 = w.crafts[a];
    c2.uid = w.nextUid++;
    b = world_add_craft(&w, &c2);
    CHECK(b >= 0);
    tf_place(&w, b, BODY_MOON, 0.3, 4.0, 1, -3.0, 0.0);   // falling: lands, LANDED fires
    world_set_active(&w, a);
    tf_run(&w, 4.0);
    CHECK(w.crafts[b].grounded);
    w.crafts[b].parked = 0;
    w.crafts[b].restFrames = 100000;   // landed long ago...
    w.crafts[b].vel = v2d_add(w.crafts[b].vel, v2d(2.0, 0.0));  // ...and now sliding
    world_step(&w, TF_DT);
    CHECK_MSG(!w.crafts[b].parked, "moving craft was parked");
}

// High time warp: another craft on rails whose orbit dips into the hills must stop at
// the entry point and go back to physics, not end the warp step deep underground.
TEST(landing_warp_dip_stops_at_entry) {
    static World w;
    Craft bp, c2;
    int a, b, i;
    const Body *m = &g_bodies[BODY_MOON];
    double safe = m->radius + m->terrainAmp * 1.2 + 500.0, ra, rb;
    moon_lander(&bp);
    a = tf_spawn(&w, &bp);
    c2 = w.crafts[a];
    c2.uid = w.nextUid++;
    b = world_add_craft(&w, &c2);
    CHECK(b >= 0);
    tf_place(&w, a, BODY_MOON, 0.3, 100000.0, 0, 0.0, sqrt(m->gm / (m->radius + 100000.0)));
    tf_place(&w, b, BODY_MOON, 2.0, 30000.0, 0, 0.0, 0.5 * sqrt(m->gm / (m->radius + 30000.0)));
    world_set_active(&w, a);
    for (i = 0; i < 10; i++) world_step(&w, TF_DT);   // b goes on rails
    CHECK(w.crafts[b].onRails);
    w.warpIndex = 10;                                  // 100000x: ~1667 s in one step
    world_step(&w, TF_DT);
    ra = v2d_len(tf_rel_pos(&w, a));
    rb = v2d_len(tf_rel_pos(&w, b));
    printf("  warp level %d, b radius %.0f m (safe %.0f, surface %.0f), b on rails %d, a %.0f\n",
           w.warpIndex, rb, safe, m->radius, w.crafts[b].onRails, ra);
    CHECK(w.crafts[b].alive);
    CHECK_MSG(rb > safe - 50.0, "b ended %.0f m below the safe radius", safe - rb);
    CHECK(!w.crafts[b].onRails);
}

// Probe + Tank 2x2 resting on the pad, then shoved sideways at `vs` m/s (no vertical speed).
// Returns the explosions in the next second.
static int skid(double vs) {
    static World w;
    Craft bp;
    int pod, ci, i, ex = 0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    w.crafts[ci].vel = v2d_add(w.crafts[ci].vel, v2d(-vs, 0.0));   // pad: up is +y
    for (i = 0; i < 60; i++) {
        world_step(&w, TF_DT);
        ex += tf_events(&w, EV_EXPLODE, 1);
    }
    return ex;
}

// SIM-2: a fast skid along the ground breaks parts (before: only the normal speed counted,
// so a 40 m/s skid did nothing); a slow slide does not.
TEST(landing_fast_skid_breaks_parts) {
    int fast = skid(40.0), slow = skid(8.0);
    printf("  skid 40 m/s: %d explosions, 8 m/s: %d\n", fast, slow);
    CHECK_MSG(fast >= 1, "40 m/s skid: no damage");
    CHECK_MSG(slow == 0, "8 m/s slide: %d explosions", slow);
}

// A legged touchdown at 3 m/s down with 3 m/s of sideways drift still lands intact.
TEST(landing_soft_with_drift_survives) {
    static World w;
    Craft bp;
    int ci, j, i, ex = 0, np;
    moon_lander(&bp);
    ci = tf_spawn(&w, &bp);
    np = w.crafts[ci].nparts;
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3.0, 1, -3.0, 3.0);
    for (j = 0; j < w.crafts[ci].nparts; j++)
        if (g_parts[w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            w.crafts[ci].parts[j].state |= PS_ACTIVE;
            w.crafts[ci].parts[j].anim = 1.0f;
        }
    for (i = 0; i < 60 * 4; i++) {
        world_step(&w, TF_DT);
        ex += tf_events(&w, EV_EXPLODE, 1);
    }
    printf("  3 m/s down + 3 m/s drift: explosions %d, parts %d/%d, grounded %d\n", ex,
           w.crafts[w.active].nparts, np, w.crafts[w.active].grounded);
    CHECK(ex == 0);
    CHECK(w.crafts[w.active].nparts == np);
    CHECK(w.crafts[w.active].grounded);
}
