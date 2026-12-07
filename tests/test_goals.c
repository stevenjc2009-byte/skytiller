// test_goals.c - goal list detection (sim/goals.c): stable orbit above air and hills, landing,
// flag, once only, per body; the Sun and Jupiter offer orbit only. Save format tests for the
// goals field are in test_worldsave_compat.c.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/goals.h"
#include "test_eva_util.h"

static void probe_bp(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
}

// Active probe on a circular (speed factor 1.0) or other orbit round `body`, `alt` m above the mean radius.
static void orbit_case(World *w, int body, double alt, double speedFactor) {
    Craft bp;
    int ci;
    double R = g_bodies[body].radius + alt;
    probe_bp(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, body, 0.4, alt, 0, 0.0, speedFactor * sqrt(g_bodies[body].gm / R));
    w->nevents = 0;
}

static int goal_events(const World *w, int body, int kind) {
    int i, n = 0;
    for (i = 0; i < w->nevents; i++)
        if (w->events[i].type == EV_GOAL && w->events[i].part == body && (int)w->events[i].size == kind) n++;
    return n;
}

TEST(goals_possible_per_body) {
    int b, d, n, nsurf = 0;
    World w;
    unsigned all = (1u << GOAL_ORBIT) | (1u << GOAL_TRANSMIT) | (1u << GOAL_DOCK);
    CHECK(goals_possible(BODY_SUN) == (all | 1u << GOAL_RETURN));
    CHECK(goals_possible(BODY_JUPITER) == (all | 1u << GOAL_RETURN));
    CHECK(goals_possible(BODY_EARTH) == (all | 1u << GOAL_LAND | 1u << GOAL_FLAG | 1u << GOAL_SPLASH | 1u << GOAL_ALT | 1u << GOAL_DRIVE));
    CHECK(goals_possible(BODY_MOON) == (all | 1u << GOAL_LAND | 1u << GOAL_FLAG | 1u << GOAL_RETURN | 1u << GOAL_DRIVE));
    CHECK(GOAL_KINDS <= 16);   // 16 bits per body in World.goals; the save keeps two bytes (v4 + v8)
    CHECK(goals_possible(-1) == 0 && goals_possible(BODY_COUNT) == 0);
    for (b = 0; b < BODY_COUNT; b++) CHECK(goals_possible(b) & 1u);   // every body has an orbit goal
    world_init(&w);
    goals_count(&w, &d, &n);
    for (b = 0; b < BODY_COUNT; b++) nsurf += g_bodies[b].hasSurface != 0;
    CHECK(d == 0 && n == 3 * BODY_COUNT + 3 * nsurf + (BODY_COUNT - 1) + 2);   // land, flag, drive
    CHECK(goals_mark(&w, BODY_SUN, GOAL_LAND, 0) == 0);   // not possible there: nothing ticked
    CHECK(w.goals[BODY_SUN] == 0 && w.nevents == 0);
}

TEST(goals_orbit_needs_stable_orbit_above_air) {
    static World w;
    orbit_case(&w, BODY_EARTH, 80000.0, 1.0);   // circular, above the air
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    world_step(&w, TF_DT);
    CHECK(goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    CHECK(goal_events(&w, BODY_EARTH, GOAL_ORBIT) == 1);
    w.nevents = 0;
    tf_run(&w, 2.0);
    CHECK(w.nevents == 0 || goal_events(&w, BODY_EARTH, GOAL_ORBIT) == 0);   // ticked once only
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_LAND) && !goals_done(&w, BODY_MOON, GOAL_ORBIT));

    orbit_case(&w, BODY_EARTH, 80000.0, 0.0);   // straight down from 80 km: no orbit
    world_step(&w, TF_DT);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    orbit_case(&w, BODY_EARTH, 80000.0, 0.7);   // suborbital: periapsis below the ground
    world_step(&w, TF_DT);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    orbit_case(&w, BODY_EARTH, 30000.0, 1.0);   // circular but inside the atmosphere
    world_step(&w, TF_DT);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    orbit_case(&w, BODY_EARTH, 80000.0, 1.45);  // faster than escape (sqrt 2): open orbit
    world_step(&w, TF_DT);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_ORBIT));
}

TEST(goals_orbit_other_bodies) {
    static World w;
    orbit_case(&w, BODY_MOON, 40000.0, 1.0);
    world_step(&w, TF_DT);
    CHECK(goals_done(&w, BODY_MOON, GOAL_ORBIT) && !goals_done(&w, BODY_EARTH, GOAL_ORBIT));
    orbit_case(&w, BODY_MOON, 1500.0, 1.0);   // under the hills' safe radius (hills * 1.2 + 500 m)
    CHECK(g_bodies[BODY_MOON].terrainAmp * 1.2 + 500.0 > 1500.0);
    world_step(&w, TF_DT);
    CHECK(!goals_done(&w, BODY_MOON, GOAL_ORBIT));
    orbit_case(&w, BODY_JUPITER, 2.0e6, 1.0);   // gas giant: orbit is its only goal
    world_step(&w, TF_DT);
    CHECK(goals_done(&w, BODY_JUPITER, GOAL_ORBIT));
    orbit_case(&w, BODY_SUN, 6.0e9, 1.0);
    world_step(&w, TF_DT);
    CHECK(goals_done(&w, BODY_SUN, GOAL_ORBIT));
}

static void moon_lander(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, tf_find(bp, P_TANK_2x2), ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(bp);
}

TEST(goals_land_on_landed_event_once) {
    static World w;
    Craft bp;
    int ci, i, j, got = 0;
    moon_lander(&bp);
    ci = tf_spawn(&w, &bp);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_LAND));   // standing on the pad is no landing
    tf_run(&w, 2.0);
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_LAND));
    tf_place(&w, ci, BODY_MOON, 0.3, 6.0, 1, -3.0, 0.0);
    for (j = 0; j < w.crafts[ci].nparts; j++)
        if (g_parts[w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            w.crafts[ci].parts[j].state |= PS_ACTIVE;
            w.crafts[ci].parts[j].anim = 1.0f;
        }
    w.nevents = 0;
    for (i = 0; i < 60 * 10; i++) {
        world_step(&w, TF_DT);
        got += goal_events(&w, BODY_MOON, GOAL_LAND);
        w.nevents = 0;
    }
    CHECK(got == 1);
    CHECK(goals_done(&w, BODY_MOON, GOAL_LAND));
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_LAND) && !goals_done(&w, BODY_MOON, GOAL_FLAG));
}

TEST(goals_flag_when_planted_and_old_flags_count) {
    static World w;
    Craft bp;
    int astro;
    probe_bp(&bp);
    blueprint_attach(&bp, P_POD1, 0, ATT_TOP, 0.0f, 0);   // a seat for the astronaut
    tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    astro = world_eva(&w);
    if (astro < 0) { CHECK(astro >= 0); return; }
    te_stand_on_ground(&w, astro);   // the hatch is 4 m up: he would fall and not survive (test_eva_pad.c)
    tf_run(&w, 0.5);
    w.nevents = 0;
    CHECK(!goals_done(&w, BODY_EARTH, GOAL_FLAG));
    CHECK(world_plant_flag(&w) == 1);
    CHECK(goals_done(&w, BODY_EARTH, GOAL_FLAG));
    CHECK(goal_events(&w, BODY_EARTH, GOAL_FLAG) == 1 && tf_events(&w, EV_FLAG, 0) == 1);
    CHECK(world_plant_flag(&w) == 1);   // a second flag there: no second goal event
    CHECK(goal_events(&w, BODY_EARTH, GOAL_FLAG) == 1);
    // A world from a file older than v4: the goal byte is empty, the planted flag still counts.
    world_init(&w);
    w.nflags = 1;
    w.flags[0].body = BODY_MARS;
    CHECK(w.goals[BODY_MARS] == 0 && goals_done(&w, BODY_MARS, GOAL_FLAG));
    CHECK(!goals_done(&w, BODY_MOON, GOAL_FLAG));
}
