// test_goals2.c - the newer goals (GAME-3, GAME-5): first time in space, splash down, home again,
// transmit, dock; only my own ships; the save keeps Craft.been and old files keep their ticks.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_ships.h"
#include "sim/goals.h"
#include "sim/resources.h"
#include "sim/terrain.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/game/worldsave_int.h"

static World w;

static double circ(int body, double alt) { return sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)); }
static int on(int body, int kind) { return (w.goals[body] >> kind) & 1; }
static int events(int body, int kind) {
    int i, n = 0;
    for (i = 0; i < w.nevents; i++)
        if (w.events[i].type == EV_GOAL && w.events[i].part == body && (int)w.events[i].size == kind) n++;
    return n;
}

// Pod (manned) or probe with a small tank; antenna = 1 adds one on the side.
static int ship(int def, int antenna) {
    Craft bp;
    int r, t;
    blueprint_clear(&bp);
    r = blueprint_place_root(&bp, def);
    t = blueprint_attach(&bp, P_TANK_2x2, r, ATT_BOTTOM, 0.0f, 0);
    if (antenna) {
        int d;
        for (d = 0; d < P_COUNT; d++)
            if (g_parts[d].kind == PK_ANTENNA) { blueprint_attach(&bp, d, t, ATT_SIDE_R, 0.0f, 0); break; }
    }
    return tf_spawn(&w, &bp);
}

static int antenna_of(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_ANTENNA) return i;
    return -1;
}

TEST(goals2_first_time_in_space) {
    double top = g_bodies[BODY_EARTH].atmoHeight;
    int ci = ship(P_PROBE, 0);
    tf_place(&w, ci, BODY_EARTH, 0.4, top - 200.0, 0, 0.0, 0.0);
    world_step(&w, TF_DT);
    CHECK(!on(BODY_EARTH, GOAL_ALT));
    tf_place(&w, ci, BODY_EARTH, 0.4, top + 200.0, 0, 0.0, 0.0);   // falling, no orbit: it still counts
    w.nevents = 0;
    world_step(&w, TF_DT);
    CHECK(on(BODY_EARTH, GOAL_ALT) && events(BODY_EARTH, GOAL_ALT) == 1 && !on(BODY_EARTH, GOAL_ORBIT));
    w.nevents = 0;
    tf_run(&w, 0.5);
    CHECK(events(BODY_EARTH, GOAL_ALT) == 0);
    // high above the Moon is not the first climb out of Earth's air
    ci = ship(P_PROBE, 0);
    tf_place(&w, ci, BODY_MOON, 0.4, 60000.0, 0, 0.0, 0.0);
    world_step(&w, TF_DT);
    CHECK(!on(BODY_EARTH, GOAL_ALT));
    // another player's ship up there does not count
    ci = ship(P_PROBE, 0);
    tf_place(&w, ci, BODY_EARTH, 0.4, top + 200.0, 0, 0.0, 0.0);
    w.crafts[ci].remote = 2;
    goals_check_orbit(&w);
    CHECK(w.goals[BODY_EARTH] == 0);
    w.crafts[ci].remote = 0;
    goals_check_orbit(&w);
    CHECK(on(BODY_EARTH, GOAL_ALT));
}

TEST(goals2_transmit_needs_every_part_of_it) {
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_JUPITER };
    int b, ci, an, i;
    for (b = 0; b < 3; b++) {
        int body = bodies[b];
        double alt = body == BODY_JUPITER ? 2.0e6 : 80000.0;
        ci = ship(P_PROBE, 1);
        an = antenna_of(&w.crafts[ci]);
        CHECK(an >= 0);
        if (an < 0) return;
        tf_place(&w, ci, body, 0.4, alt, 0, 0.0, circ(body, alt));
        world_step(&w, TF_DT);
        CHECK(!on(body, GOAL_TRANSMIT));                       // folded
        w.crafts[ci].parts[an].state |= PS_DEPLOYED;
        world_step(&w, TF_DT);
        CHECK(!on(body, GOAL_TRANSMIT));                       // still opening
        w.crafts[ci].crew = 1;
        for (i = 0; i < 60 * 8; i++) world_step(&w, TF_DT);
        CHECK(w.crafts[ci].parts[an].anim >= 1.0f && !on(body, GOAL_TRANSMIT));   // somebody aboard
        w.crafts[ci].crew = 0;
        for (i = 0; i < w.crafts[ci].nparts; i++)
            if (part_content(w.crafts[ci].parts[i].def) == PC_EC) w.crafts[ci].parts[i].fuel = 0.0f;
        goals_check_orbit(&w);
        CHECK(!on(body, GOAL_TRANSMIT));                       // no power
        for (i = 0; i < w.crafts[ci].nparts; i++)
            if (part_content(w.crafts[ci].parts[i].def) == PC_EC) w.crafts[ci].parts[i].fuel = 1.0f;
        w.crafts[ci].parts[an].state |= PS_DESTROYED;
        goals_check_orbit(&w);
        CHECK(!on(body, GOAL_TRANSMIT));                       // broken
        w.crafts[ci].parts[an].state &= (uint8_t)~PS_DESTROYED;
        w.nevents = 0;
        goals_check_orbit(&w);
        CHECK(on(body, GOAL_TRANSMIT) && events(body, GOAL_TRANSMIT) == 1);
        goals_check_orbit(&w);
        CHECK(events(body, GOAL_TRANSMIT) == 1);
    }
    // not from a fall back to the ground
    ci = ship(P_PROBE, 1);
    an = antenna_of(&w.crafts[ci]);
    w.crafts[ci].parts[an].state |= PS_DEPLOYED;
    w.crafts[ci].parts[an].anim = 1.0f;
    tf_place(&w, ci, BODY_EARTH, 0.4, 80000.0, 0, 0.0, 0.0);
    world_step(&w, TF_DT);
    CHECK(!on(BODY_EARTH, GOAL_TRANSMIT));
}

// A probe left in orbit (on rails, not the active craft) transmits too.
TEST(goals2_transmit_from_a_parked_probe) {
    Craft cb;
    static Craft bp;
    int ci = ship(P_PROBE, 1), k, an;
    cb = w.crafts[ci];
    (void)bp;
    tf_place(&w, ci, BODY_EARTH, 0.4, 80000.0, 0, 0.0, circ(BODY_EARTH, 80000.0));
    cb.uid = 0;
    k = world_add_craft(&w, &cb);
    CHECK(k >= 0);
    tf_place(&w, k, BODY_MOON, 1.0, 80000.0, 0, 0.0, circ(BODY_MOON, 80000.0));
    an = antenna_of(&w.crafts[k]);
    w.crafts[k].parts[an].state |= PS_DEPLOYED;
    tf_run(&w, 10.0);
    CHECK(w.crafts[k].onRails && on(BODY_MOON, GOAL_TRANSMIT));
    CHECK((w.crafts[k].been >> BODY_MOON) & 1);
    CHECK(!on(BODY_EARTH, GOAL_TRANSMIT) && !on(BODY_MOON, GOAL_ORBIT));   // ORBIT stays with the flown craft
}

static double sea_ang(void) {
    double R = g_bodies[BODY_EARTH].radius, a;
    for (a = 0.2; a < 6.2; a += 0.0007) {
        int ok = 1, k;
        for (k = -6; k <= 6 && ok; k++)
            ok = terrain_height(BODY_EARTH, a + (double)k * 50.0 / R) < terrain_sea_level(BODY_EARTH) - 60.0;
        if (ok) return a;
    }
    return -1.0;
}

static void pod(Craft *bp) {
    blueprint_clear(bp);
    blueprint_place_root(bp, P_POD1);
}

TEST(goals2_splash_down_and_home) {
    Craft bp;
    int ci, i, splash = 0;
    pod(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, 0.4, 60000.0, 0, 0.0, circ(BODY_MOON, 60000.0));
    world_step(&w, TF_DT);
    CHECK(on(BODY_MOON, GOAL_ORBIT) && ((w.crafts[ci].been >> BODY_MOON) & 1));
    CHECK(!on(BODY_MOON, GOAL_RETURN));
    tf_place(&w, ci, BODY_EARTH, sea_ang(), 0.5 + terrain_sea_level(BODY_EARTH), 0, 0.0, 0.0);
    w.nevents = 0;
    for (i = 0; i < 60 * 30; i++) {
        world_step(&w, TF_DT);
        splash += events(BODY_EARTH, GOAL_SPLASH);
        w.nevents = 0;
    }
    CHECK(w.crafts[ci].floating && splash == 1 && ((w.crafts[ci].been >> BODY_EARTH) & 1));   // a sea counts as been there
    CHECK(on(BODY_EARTH, GOAL_SPLASH) && !on(BODY_EARTH, GOAL_LAND));
    CHECK(on(BODY_MOON, GOAL_RETURN) && !on(BODY_MARS, GOAL_RETURN) && !on(BODY_EARTH, GOAL_RETURN));
    CHECK(!on(BODY_MOON, GOAL_LAND));
}

TEST(goals2_home_on_dry_land_and_not_without_going) {
    Craft bp;
    int ci;
    pod(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 1.5, 1, -0.5, 0.0);
    w.crafts[ci].restFrames = 0;
    tf_run(&w, 25.0);
    CHECK(on(BODY_EARTH, GOAL_LAND) && !on(BODY_MOON, GOAL_RETURN) && !on(BODY_EARTH, GOAL_SPLASH));
    w.crafts[ci].been |= 1u << BODY_MARS | 1u << BODY_EARTH;   // a ship that was at Mars touches down again
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 1.5, 1, -0.5, 0.0);
    w.crafts[ci].restFrames = 0;
    tf_run(&w, 25.0);
    CHECK(on(BODY_MARS, GOAL_RETURN) && !on(BODY_MOON, GOAL_RETURN) && !on(BODY_EARTH, GOAL_RETURN));
    // coming down on Mars is no homecoming from anywhere
    CHECK(goals_mark(&w, BODY_EARTH, GOAL_RETURN, 0) == 0);
    w.goals[BODY_VENUS] = 0;
    w.crafts[ci].been = 1u << BODY_VENUS;
    w.crafts[ci].soi = BODY_MARS;
    goals_landed(&w, ci, 0);
    CHECK(!on(BODY_VENUS, GOAL_RETURN) && on(BODY_MARS, GOAL_LAND) && ((w.crafts[ci].been >> BODY_MARS) & 1));
    // another player's ship, or debris, ticks nothing
    w.goals[BODY_VENUS] = 0;
    w.crafts[ci].soi = BODY_VENUS;
    w.crafts[ci].remote = 3;
    goals_landed(&w, ci, 0);
    CHECK(w.goals[BODY_VENUS] == 0);
    w.crafts[ci].remote = 0;
    w.crafts[ci].kind = CRAFT_DEBRIS;
    goals_landed(&w, ci, 0);
    CHECK(w.goals[BODY_VENUS] == 0);
}

static void port_ship(Craft *bp, int def) {
    int r;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, def);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    blueprint_attach(bp, P_TANK_1x1, r, ATT_BOTTOM, 0.0f, 0);
}

TEST(goals2_dock_at_the_body_it_happens_at) {
    static Craft a, b;
    Craft cb;
    int ia, ib;
    port_ship(&a, P_POD1);
    port_ship(&b, P_PROBE);
    ia = tf_spawn(&w, &a);
    blueprint_spawn(&b, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    tf_place(&w, ia, BODY_MOON, 0.4, 80000.0, 0, 0.0, circ(BODY_MOON, 80000.0));
    tf_place(&w, ib, BODY_MOON, 0.4, 80010.0, 0, 0.0, circ(BODY_MOON, 80010.0));
    w.crafts[ib].been = 1u << BODY_MARS;
    w.nevents = 0;
    CHECK(dock_merge(&w, ia, tf_find(&w.crafts[ia], P_DOCK_1), ib, tf_find(&w.crafts[ib], P_DOCK_1)) == 1);
    CHECK(on(BODY_MOON, GOAL_DOCK) && events(BODY_MOON, GOAL_DOCK) == 1 && !on(BODY_EARTH, GOAL_DOCK));
    CHECK((dock_ships_been(&w.crafts[ia], 0) >> BODY_MARS) & 1);   // the joined ship has been where its halves were
    ib = world_undock(&w, ia, -1);
    CHECK(ib >= 0 && ((w.crafts[ib].been >> BODY_MARS) & 1));
}

TEST(goals2_save_v7_and_old_file) {
    static World got;
    static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    long len;
    FILE *f;
    int ci, i, any = 0;
    static const unsigned char k_run[6] = { 3, 7, 0, 0, 0, 1 };   // the old ticks, Earth to Jupiter
    uint32_t sum;
    pod(&bp);
    ci = tf_spawn(&w, &bp);
    w.goals[BODY_EARTH] = (uint16_t)goals_possible(BODY_EARTH);   // DRIVE too: the v8 byte
    w.goals[BODY_MOON] = (uint16_t)goals_possible(BODY_MOON);
    w.crafts[ci].been = 0x1209u;
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "G", buf, n) == n && buf[4] == WSFMT_VERSION && WSFMT_VERSION >= 7);
    memset(&got, 0xA5, sizeof got);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(got.goals[BODY_EARTH] == goals_possible(BODY_EARTH) && got.goals[BODY_MOON] == goals_possible(BODY_MOON));
    CHECK(got.crafts[ci].been == 0x1209u);
    free(buf);
    // a file the version-6 game wrote: its three kinds stay ticked, nothing new is ticked
    f = fopen("tests/fixtures/goal_worldsave_v6.sav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)len);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len && buf[4] == 6);
    fclose(f);
    memset(&got, 0x5A, sizeof got);
    CHECK(wsfmt_decode(buf, (size_t)len, &got, &gbp, name) == WSF_OK);
    CHECK(got.goals[BODY_EARTH] == 3 && got.goals[BODY_MOON] == 7 && got.goals[BODY_JUPITER] == 1);
    CHECK(!got.crafts[0].ships[0].name[0]);   // "OLD BIRD" is in there, but nothing is docked any more
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        any |= got.crafts[i].been != 0 || got.crafts[i].rec.flown || got.crafts[i].rec.topAlt != 0.0;
    CHECK(any == 0);
    // the same old file with every bit set: only the three old kinds may come through
    for (i = len - 6, n = 0; i > WSH_SIZE && !n; i--)
        if (memcmp(buf + i, k_run, 6) == 0) n = (size_t)i;
    CHECK(n != 0);
    memset(buf + n, 0xFF, 6);
    for (i = WSH_SIZE, sum = 2166136261u; i < len; i++) sum = (sum ^ buf[i]) * 16777619u;
    for (i = 0; i < 4; i++) buf[24 + i] = (unsigned char)(sum >> (8 * i));
    CHECK(wsfmt_decode(buf, (size_t)len, &got, &gbp, name) == WSF_OK);
    CHECK(got.goals[BODY_EARTH] == (goals_possible(BODY_EARTH) & 7) && got.goals[BODY_MOON] == 7);
    free(buf);
}

// Multiplayer: the other player flies the joined ship; my half docked on his counts for me, a
// joint that is all his does not.
TEST(goals2_dock_counts_for_the_rider) {
    Craft bp;
    int ci, i;
    port_ship(&bp, P_POD1);
    ci = tf_spawn(&w, &bp);
    memset(w.goals, 0, sizeof w.goals);
    w.crafts[ci].remote = 2;
    w.crafts[ci].soi = BODY_MARS;
    for (i = 0; i < 3; i++) w.crafts[ci].parts[i].owner = 0;
    w.crafts[ci].parts[0].dockWith = 2;
    w.crafts[ci].parts[1].dockWith = 1;
    CHECK(goals_ride_docked(&w, ci, 1) == 0 && !on(BODY_MARS, GOAL_DOCK));
    w.crafts[ci].parts[2].owner = 1;                         // aboard, but the joint is his own
    CHECK(goals_ride_docked(&w, ci, 1) == 0 && !on(BODY_MARS, GOAL_DOCK));
    w.crafts[ci].parts[1].owner = 1;
    CHECK(goals_ride_docked(&w, ci, 1) == 1 && on(BODY_MARS, GOAL_DOCK));
    CHECK(goals_ride_docked(&w, ci, 1) == 0);
    w.goals[BODY_MARS] = 0;
    w.crafts[ci].parts[0].owner = 1;                         // two ships, both his: no joint with another player
    CHECK(goals_ride_docked(&w, ci, 1) == 0 && !on(BODY_MARS, GOAL_DOCK));
}
