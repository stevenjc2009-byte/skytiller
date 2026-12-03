// test_dock_ships.c - several ships docked into one: every one keeps its own name, records and list
// of bodies visited, and gets them back whichever port lets go first (D1, D2).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/staging.h"
#include "sim/dock.h"
#include "sim/goals.h"
#include "../source/game/worldsave_int.h"

static World w;
static int s_next;

// Pod with a port on top and one below: ports are parts 1 and 2.
static int ship(const char *name, double speed, uint32_t been) {
    Craft bp;
    Craft c;
    int r, i;
    blueprint_clear(&bp);
    r = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_DOCK_1, r, ATT_BOTTOM, 0.0f, 0);
    if (!s_next) i = tf_spawn(&w, &bp);
    else {
        blueprint_spawn(&bp, &c, 0.0, 70 + s_next, 0);
        i = world_add_craft(&w, &c);
    }
    tf_place(&w, i, BODY_EARTH, 0.4, 300000.0 + 40.0 * s_next++, 0, 0.0, 900.0);
    strcpy(w.crafts[i].name, name);
    w.crafts[i].been = been;
    w.crafts[i].rec.flown = 1;
    w.crafts[i].rec.topSpeed = speed;
    return i;
}

static int named(const char *name) {
    int i, at = -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive && strcmp(w.crafts[i].name, name) == 0) { CHECK_MSG(at < 0, "two called %s", name); at = i; }
    return at;
}

static void is(const char *name, double speed, uint32_t been) {
    int i = named(name);
    CHECK_MSG(i >= 0, "nobody is called %s", name);
    if (i < 0) return;
    CHECK_MSG(w.crafts[i].rec.topSpeed == speed, "%s has the record %g", name, w.crafts[i].rec.topSpeed);
    CHECK_MSG(w.crafts[i].been == been, "%s has been 0x%x", name, (unsigned)w.crafts[i].been);
}

// Undock the pair that port `i` of craft c is in.
static void off(int c, int i) {
    CHECK(world_undock(&w, c, i) >= 0);
}

static void three(int *a, int *pb, int *pc) {
    int b, c;
    s_next = 0;
    *a = ship("ALPHA", 100.0, 0x10);
    b = ship("BRAVO", 200.0, 0x20);
    c = ship("CHARLIE", 300.0, 0x40);
    CHECK(dock_merge(&w, *a, 1, b, 1) && dock_merge(&w, *a, 2, c, 1));
    *pb = 1;
    *pc = 2;
}

TEST(dock_ships_first_one_off) {
    int a, pb, pc;
    three(&a, &pb, &pc);
    off(a, pb);                        // B, docked first, leaves first
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
    CHECK(named("CHARLIE") < 0);       // still aboard
    off(named("ALPHA"), -1);
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
    is("CHARLIE", 300.0, 0x40);
}

TEST(dock_ships_last_one_off) {
    int a, pb, pc;
    three(&a, &pb, &pc);
    off(a, pc);
    is("ALPHA", 100.0, 0x10);
    is("CHARLIE", 300.0, 0x40);
    CHECK(named("BRAVO") < 0);
    off(named("ALPHA"), -1);
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
    is("CHARLIE", 300.0, 0x40);
}

// A-B-C in a row: C hangs on B. A lets go of B: B and C stay one ship, which is B with C docked on.
TEST(dock_ships_in_a_row) {
    int a, b, c, i;
    s_next = 0;
    a = ship("ALPHA", 100.0, 0x10);
    b = ship("BRAVO", 200.0, 0x20);
    c = ship("CHARLIE", 300.0, 0x40);
    CHECK(dock_merge(&w, a, 1, b, 1) && dock_merge(&w, a, 3 + 2, c, 1));
    off(a, 1);
    is("ALPHA", 100.0, 0x10);
    CHECK(named("BRAVO") >= 0 && named("CHARLIE") < 0);
    i = named("BRAVO");
    if (i < 0) return;
    CHECK(w.crafts[i].nparts == 6 && dock_pairs(&w.crafts[i]) == 1);
    off(i, -1);
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
    is("CHARLIE", 300.0, 0x40);
}

// Two ships that were joined already (A+B, C+D) meet.
TEST(dock_ships_pair_on_pair) {
    int a, b, c, d;
    s_next = 0;
    a = ship("ALPHA", 100.0, 0x10);
    b = ship("BRAVO", 200.0, 0x20);
    c = ship("CHARLIE", 300.0, 0x40);
    d = ship("DELTA", 400.0, 0x80);
    CHECK(dock_merge(&w, a, 1, b, 1) && dock_merge(&w, c, 1, d, 1) && dock_merge(&w, a, 2, c, 2));
    off(a, 2);
    CHECK(named("ALPHA") >= 0 && named("CHARLIE") >= 0 && named("BRAVO") < 0 && named("DELTA") < 0);
    off(named("ALPHA"), -1);
    off(named("CHARLIE"), -1);
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
    is("CHARLIE", 300.0, 0x40);
    is("DELTA", 400.0, 0x80);
}

// The port is torn off instead of let go: the far half is its own ship again, too.
TEST(dock_ships_port_broken) {
    int a, pb, pc;
    three(&a, &pb, &pc);
    w.crafts[a].parts[pb].state |= PS_DESTROYED;
    world_split(&w, a, NULL);
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
}

// A joint goes many times and nothing piles up.
TEST(dock_ships_again_and_again) {
    int a, b, k;
    s_next = 0;
    a = ship("ALPHA", 100.0, 0x10);
    b = ship("BRAVO", 200.0, 0x20);
    for (k = 0; k < 40; k++) {
        CHECK(dock_merge(&w, a, 1, b, 1));
        off(a, -1);
        a = named(k & 1 ? "ALPHA" : "BRAVO");   // the other one docks on next time
        b = named(k & 1 ? "BRAVO" : "ALPHA");
        if (a < 0 || b < 0) break;
        w.crafts[a].dockLock = w.crafts[b].dockLock = 0.0f;
    }
    is("ALPHA", 100.0, 0x10);
    is("BRAVO", 200.0, 0x20);
}

// D2: two ships meet in Earth orbit, one of them came from the Moon. Apart again, only that one ticks HOME FROM MOON.
TEST(dock_ships_home_from_moon_only_for_who_went) {
    int a, b;
    s_next = 0;
    a = ship("ALPHA", 100.0, 0);
    b = ship("BRAVO", 200.0, 1u << BODY_MOON);
    CHECK(dock_merge(&w, a, 1, b, 1));
    off(a, -1);
    a = named("ALPHA");
    b = named("BRAVO");
    if (a < 0 || b < 0) return;
    memset(w.goals, 0, sizeof w.goals);
    goals_landed(&w, a, 0);
    CHECK(!goals_done(&w, BODY_MOON, GOAL_RETURN));
    goals_landed(&w, b, 0);
    CHECK(goals_done(&w, BODY_MOON, GOAL_RETURN));
}

// Joined, the ship comes home from everywhere one of them was; and where they go together both have been.
TEST(dock_ships_go_together) {
    int a, b;
    s_next = 0;
    a = ship("ALPHA", 100.0, 0);
    b = ship("BRAVO", 200.0, 1u << BODY_MOON);
    CHECK(dock_merge(&w, a, 1, b, 1));
    memset(w.goals, 0, sizeof w.goals);
    w.crafts[a].soi = BODY_MARS;
    goals_landed(&w, a, 0);
    w.crafts[a].soi = BODY_EARTH;
    goals_landed(&w, a, 0);
    CHECK(goals_done(&w, BODY_MOON, GOAL_RETURN) && goals_done(&w, BODY_MARS, GOAL_RETURN));
    off(a, -1);
    is("ALPHA", 100.0, 1u << BODY_MARS | 1u << BODY_EARTH);
    is("BRAVO", 200.0, 1u << BODY_MARS | 1u << BODY_EARTH | 1u << BODY_MOON);
}

// A file from before every ship had its own place (v6: one name for the last one docked on) and one of this version.
static void save_as(int ver) {
    static World got;
    static Craft bp, gbp;
    unsigned char *b = (unsigned char *)malloc(1 << 20);
    WsIo s;
    memset(&bp, 0, sizeof bp);
    memset(&got, 0, sizeof got);
    memset(&gbp, 0, sizeof gbp);
    memset(&s, 0, sizeof s);
    s.p = b; s.cap = 1 << 20; s.ver = ver;
    wsio_payload(&s, &bp, &w);
    CHECK(!s.err);
    s.cap = s.n; s.n = 0; s.rd = 1;
    wsio_payload(&s, &gbp, &got);
    CHECK(!s.err && s.n == s.cap);
    wsio_upgrade(&gbp, &got, ver);
    free(b);
    w = got;
}

TEST(dock_ships_old_save_gives_the_name_back) {
    int ver;
    for (ver = 6; ver <= 7; ver++) {
        int a, b;
        s_next = 0;
        a = ship("ALPHA", 100.0, 1u << BODY_MOON);
        b = ship("BRAVO", 200.0, 1u << BODY_MARS);
        CHECK(dock_merge(&w, a, 1, b, 2));
        save_as(ver);
        b = world_undock(&w, a, -1);
        CHECK(b >= 0 && strcmp(w.crafts[a].name, "ALPHA") == 0);
        if (b < 0) continue;
        CHECK_MSG(strcmp(w.crafts[b].name, "BRAVO") == 0, "v%d: %s", ver, w.crafts[b].name);
        CHECK(w.crafts[b].been == (ver == 6 ? 0u : 1u << BODY_MARS) && w.crafts[b].rec.topSpeed == (ver == 6 ? 0.0 : 200.0));
        CHECK(!w.crafts[a].ships[0].name[0] && !w.crafts[b].ships[0].name[0]);
    }
}

// Only the ship that docked on has crew: control goes with it, so it keeps the place in the list and takes its own name.
TEST(dock_ships_crew_in_the_other_ship) {
    int a, b;
    s_next = 0;
    a = ship("ALPHA", 100.0, 1u << BODY_MOON);
    b = ship("BRAVO", 200.0, 1u << BODY_MARS);
    w.crafts[a].crew = 0;
    w.crafts[b].crew = 1;
    CHECK(dock_merge(&w, a, 1, b, 2));
    b = world_undock(&w, a, -1);
    CHECK(b >= 0 && w.crafts[a].crew == 1 && strcmp(w.crafts[a].name, "BRAVO") == 0);
    is("ALPHA", 100.0, 1u << BODY_MOON);
    is("BRAVO", 200.0, 1u << BODY_MARS);
}

// A part of a ship that cannot be (13, only 12 places) makes the file a damaged one.
TEST(dock_ships_junk_in_a_save) {
    static World got;
    static Craft bp, gbp;
    static unsigned char f1[1 << 17], f2[1 << 17];
    char name[WSFMT_NAME_LEN];
    size_t n, i, at = 0;
    uint32_t sum = 2166136261u;
    int a, b;
    s_next = 0;
    a = ship("ALPHA", 100.0, 1);
    b = ship("BRAVO", 200.0, 2);
    CHECK(dock_merge(&w, a, 1, b, 2));
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    n = wsfmt_encoded_size(&w, &bp);
    CHECK(n < sizeof f1 && wsfmt_encode(&w, &bp, "L", f1, n) == n);
    w.crafts[a].parts[0].ship = 1;   // the byte that now differs is that part's
    CHECK(wsfmt_encode(&w, &bp, "L", f2, n) == n);
    for (i = WSH_SIZE; i < n && !at; i++) if (f1[i] != f2[i]) at = i;
    CHECK(at > 0 && f1[at] == 0 && f2[at] == 1);
    f2[at] = CRAFT_SHIPS + 1;
    for (i = WSH_SIZE; i < n; i++) sum = (sum ^ f2[i]) * 16777619u;
    ws_put32(f2 + 24, sum);
    CHECK(wsfmt_decode(f1, n, &got, &gbp, name) == WSF_OK);
    CHECK(wsfmt_decode(f2, n, &got, &gbp, name) == WSF_RANGE);
}
