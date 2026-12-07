// test_teleport_mark.c - a craft moved by the debug menu (Craft.teleported, ASK-A6) ticks no goals
// and sets no flight records; the mark passes to an astronaut, to split pieces and to a docked
// pair, and the save (v8) keeps it.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_eva_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/flightlog.h"
#include "sim/goals.h"
#include "sim/terrain.h"
#include "../source/game/worldsave_fmt.h"

static World w;

static double circ(int body, double alt) { return sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)); }

static int docker(void) {   // pod / port on the nose / small tank / Wren
    Craft bp;
    int pod, t;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(&bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    return tf_spawn(&w, &bp);
}

// A stable orbit round the Moon (and the climb out of Earth's air on the way) ticks nothing
// while the craft is marked; the same orbit unmarked does.
TEST(teleport_no_orbit_goal) {
    int ci = docker();
    tf_place(&w, ci, BODY_MOON, 0.3, 30000.0, 0, 0.0, circ(BODY_MOON, 30000.0));
    w.crafts[ci].teleported = 1;
    tf_run(&w, 1.0);
    CHECK_MSG(w.goals[BODY_MOON] == 0, "moon goals %u", (unsigned)w.goals[BODY_MOON]);
    CHECK(w.crafts[ci].been == 0);
    tf_place(&w, ci, BODY_EARTH, 0.3, g_bodies[BODY_EARTH].atmoHeight + 500.0, 0, 0.0, 0.0);
    tf_run(&w, 0.2);
    CHECK(w.goals[BODY_EARTH] == 0);
    // a fresh launch is clean, and the same orbit counts
    ci = docker();
    CHECK(w.crafts[ci].teleported == 0);
    tf_place(&w, ci, BODY_MOON, 0.3, 30000.0, 0, 0.0, circ(BODY_MOON, 30000.0));
    tf_run(&w, 1.0);
    CHECK((w.goals[BODY_MOON] >> GOAL_ORBIT) & 1);
}

// Landing (and coming home after a trip) ticks nothing while marked.
TEST(teleport_no_landing_goal) {
    int ci = docker();
    w.crafts[ci].teleported = 1;
    w.crafts[ci].been = 1u << BODY_MOON;   // been to the Moon before the move
    goals_landed(&w, ci, 0);
    goals_landed(&w, ci, 1);
    CHECK(w.goals[BODY_EARTH] == 0 && w.goals[BODY_MOON] == 0);
    w.crafts[ci].teleported = 0;
    goals_landed(&w, ci, 0);
    CHECK(((w.goals[BODY_EARTH] >> GOAL_LAND) & 1) && ((w.goals[BODY_MOON] >> GOAL_RETURN) & 1));
}

// Every goal marked for a marked craft is refused (flag, dock, transmit, ...), and riding in
// another player's docked ship does not tick DOCK either.
TEST(teleport_mark_refuses_every_goal) {
    int ci = docker(), k, pa;
    w.crafts[ci].teleported = 1;
    for (k = 0; k < GOAL_KINDS; k++) CHECK(goals_mark(&w, BODY_MOON, (GoalKind)k, ci) == 0);
    CHECK(w.goals[BODY_MOON] == 0);
    CHECK(goals_mark(&w, BODY_MOON, GOAL_ORBIT, -1) == 1);   // no craft named: still ticks
    // a ship of player 2 docked to mine, player 2 aboard as the craft's driver
    pa = tf_find(&w.crafts[ci], P_DOCK_1);
    CHECK(pa >= 0 && w.crafts[ci].nparts >= 2);
    w.crafts[ci].parts[pa].dockWith = 1;
    w.crafts[ci].parts[0].dockWith = (uint8_t)(pa + 1);
    w.crafts[ci].parts[pa].owner = 1;
    w.crafts[ci].parts[0].owner = 0;
    tf_place(&w, ci, BODY_EARTH, 0.3, 300000.0, 0, 0.0, circ(BODY_EARTH, 300000.0));
    CHECK(goals_ride_docked(&w, ci, 1) == 0 && !((w.goals[BODY_EARTH] >> GOAL_DOCK) & 1));
    w.crafts[ci].teleported = 0;
    CHECK(goals_ride_docked(&w, ci, 1) == 1);
}

// The flight records stop growing once the craft is marked.
TEST(teleport_no_records) {
    Craft bp;
    int ci;
    double top;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    ci = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 2000.0, 1, 0.0, 0.0);
    tf_run(&w, 1.0);
    top = w.crafts[ci].rec.topAlt;
    CHECK_MSG(w.crafts[ci].rec.flown && top > 1000.0, "flown %d top %g", w.crafts[ci].rec.flown, top);
    w.crafts[ci].teleported = 1;
    w.crafts[ci].rec.flying = 0;
    tf_place(&w, ci, BODY_EARTH, 0.3, 80000.0, 0, 0.0, 900.0);
    tf_run(&w, 2.0);
    CHECK_MSG(w.crafts[ci].rec.topAlt == top, "top %g was %g", w.crafts[ci].rec.topAlt, top);
    CHECK(w.crafts[ci].rec.topSpeed < 900.0 && w.crafts[ci].rec.flying == 0);
    w.crafts[ci].teleported = 0;   // the same climb unmarked would count
    tf_run(&w, 0.5);
    CHECK(w.crafts[ci].rec.topAlt > 70000.0);
}

// An astronaut out of a marked craft is marked too; so are pieces split off it, and a pair
// docked with it.
TEST(teleport_mark_passes_on) {
    Craft bp;
    int ci, astro, i, ib, n;
    // astronaut
    ci = docker();
    w.crafts[ci].crew = 1;
    w.crafts[ci].teleported = 1;
    tf_run(&w, 1.0);
    astro = world_eva(&w);
    CHECK(astro >= 0 && astro != ci);
    if (astro >= 0) CHECK(w.crafts[astro].teleported == 1);
    // split: stage the reference rocket in flight
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 200000.0, 0, 0.0, circ(BODY_EARTH, 200000.0));
    w.crafts[ci].teleported = 1;
    for (i = 0; i < 4; i++) { world_stage(&w); tf_run(&w, 0.2); }   // light, then drop the stages
    n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive) { n++; CHECK_MSG(w.crafts[i].teleported == 1, "craft %d not marked", i); }
    CHECK_MSG(n >= 2, "%d crafts after staging", n);
    // docking: the unmarked ship takes the mark from the marked one, either way round
    for (i = 0; i < 2; i++) {
        int ia = docker(), pa, pb;
        Craft cb = w.crafts[ia];
        ib = world_add_craft(&w, &cb);
        CHECK(ib >= 0 && ib != ia);
        if (ib < 0) return;
        w.crafts[i ? ia : ib].teleported = 1;
        pa = tf_find(&w.crafts[ia], P_DOCK_1);
        pb = tf_find(&w.crafts[ib], P_DOCK_1);
        CHECK(dock_merge(&w, ia, pa, ib, pb) == 1);
        CHECK_MSG(w.crafts[ia].teleported == 1, "dock, marked %s", i ? "a" : "b");
    }
}

// The save keeps the mark (v8).
TEST(teleport_mark_saved) {
    static Craft bp;
    static unsigned char buf[60000];
    char name[WSFMT_NAME_LEN];
    size_t n;
    int ci, cj;
    memset(&w, 0, sizeof w);
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    cj = world_add_craft(&w, &w.crafts[ci]);
    CHECK(cj >= 0);
    if (cj < 0) return;
    w.crafts[ci].teleported = 1;
    n = wsfmt_encode(&w, &bp, "TP", buf, sizeof buf);
    CHECK(n > 5 && buf[4] == WSFMT_VERSION && WSFMT_VERSION >= 8);
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK);
    CHECK(w.crafts[ci].teleported == 1 && w.crafts[cj].teleported == 0);
}

// A flag planted by a marked astronaut stands, but never counts as the FLAG goal - also after
// a save and load. A clean astronaut's flag counts.
TEST(teleport_flag_no_goal) {
    static Craft bp;
    static unsigned char buf[60000];
    char name[WSFMT_NAME_LEN];
    size_t n;
    int ci, astro;
    for (int marked = 1; marked >= 0; marked--) {
        ci = docker();
        w.crafts[ci].crew = 1;
        w.crafts[ci].teleported = marked;
        tf_run(&w, 1.0);
        astro = world_eva(&w);
        CHECK(astro >= 0);
        if (astro < 0) return;
        te_stand_on_ground(&w, astro);   // the hatch drops him now; a tall pod would kill him
        tf_run(&w, 3.0);
        CHECK(!goals_done(&w, BODY_EARTH, GOAL_FLAG));
        CHECK(world_plant_flag(&w) == 1 && w.nflags == 1);
        CHECK_MSG(goals_done(&w, BODY_EARTH, GOAL_FLAG) == !marked, "marked %d: goal", marked);
        tf_ref2(&bp);
        n = wsfmt_encode(&w, &bp, "FL", buf, sizeof buf);
        CHECK(n > 0 && wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK && w.nflags == 1);
        CHECK_MSG(goals_done(&w, BODY_EARTH, GOAL_FLAG) == !marked, "marked %d: goal after load", marked);
    }
}
