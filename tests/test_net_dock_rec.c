// test_net_dock_rec.c - what a ship has done (records, bodies visited, the ships docked on) goes with it
// to the other consoles and back: rejoin, ride and undock, server restart, and player 4 as a rider (D4).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_flight_util.h"
#include "test_net_craft_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/flightlog.h"
#include "sim/goals.h"
#include "sim/remote.h"

static unsigned char s_save[400000];

static void done(Craft *c, int k) {   // what console k's ship has done so far
    c->been |= 1u << (BODY_MARS + k);
    c->rec.flown = 1;
    c->rec.topSpeed = 50000.0 + k;
    c->rec.topAlt = 9e9 + k;
    c->rec.farLand = 777.0 + k;
}

static int has(const Craft *c, int k) {
    uint32_t mine = 1u << (BODY_MARS + k), both = 3u << BODY_MARS;
    return (c->been & both) == mine && c->rec.flown && c->rec.topSpeed == 50000.0 + k && c->rec.topAlt == 9e9 + k && c->rec.farLand == 777.0 + k;
}

static void pair(NtSim *n, int u[2]) {
    static Craft bp;
    int k;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    for (k = 0; k < 2; k++) {
        int i = nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + k, 8e5);
        u[k] = n->w[k]->crafts[i].uid;
        strcpy(n->w[k]->crafts[i].name, k ? "BOBS" : "ANNS");
        done(&n->w[k]->crafts[i], k);
    }
    CHECK(nt_know(n, 2));
}

static void reborn(NtSim *n, int k) {   // console k starts again from nothing
    netsync_free(n->s[k]);
    world_init(n->w[k]);
    n->w[k]->active = -1;
    n->s[k] = netsync_new(k ? "BOB" : "ANN", "", (uint32_t)(1000 + k));
    netsync_attach(n->s[k], n->w[k]);
    netsync_scene(n->s[k], NET_SCENE_FLY);
}

TEST(netrec_rejoin_keeps_records) {
    NtSim *n = nt_new(40, 10, 5, 811);
    int u[2], i;
    pair(n, u);
    nt_run(n, 25.0);
    n->frozen[1] = 1;
    nt_run(n, NT_DROP_S + 10.0);   // dropped by the relay, then Ann has had 10 s to take over
    i = world_find_uid(n->w[0], u[1]);
    CHECK(i >= 0 && !n->w[0]->crafts[i].remote && has(&n->w[0]->crafts[i], 1));   // Ann looks after it
    reborn(n, 1);
    n->frozen[1] = 0;
    nt_run(n, 15.0);
    i = world_find_uid(n->w[1], u[1]);
    CHECK(i >= 0 && !n->w[1]->crafts[i].remote);
    if (i >= 0) CHECK_MSG(has(&n->w[1]->crafts[i], 1), "been 0x%x speed %g", (unsigned)n->w[1]->crafts[i].been, n->w[1]->crafts[i].rec.topSpeed);
    nt_free(n);
}

// Ann looks after Bob's ship: what it has done is no record of hers, and lands her no HOME FROM MARS.
TEST(netrec_not_the_keepers) {
    static FlightLog L;
    NtSim *n = nt_new(40, 10, 0, 812);
    int u[2], i;
    pair(n, u);
    nt_run(n, 25.0);
    n->frozen[1] = 1;
    nt_run(n, NT_DROP_S + 10.0);   // dropped by the relay, then Ann has had 10 s to take over
    memset(&L, 0, sizeof L);
    i = world_find_uid(n->w[0], u[1]);
    CHECK(i >= 0 && !n->w[0]->crafts[i].remote);
    flog_from_world(&L, n->w[0]);
    CHECK_MSG(L.n == 1 && strcmp(L.row[0].name, "ANNS") == 0 && L.best[FLOG_SPEED].v[FLOG_SPEED] == 50000.0,
              "%d rows, first %s", L.n, L.row[0].name);
    if (i >= 0) {
        memset(n->w[0]->goals, 0, sizeof n->w[0]->goals);
        goals_landed(n->w[0], i, 0);
        CHECK(!goals_done(n->w[0], BODY_MARS + 1, GOAL_RETURN));
        goals_landed(n->w[0], world_find_uid(n->w[0], u[0]), 0);
        CHECK(goals_done(n->w[0], BODY_MARS, GOAL_RETURN));
    }
    nt_free(n);
}

// Something new is told at once, not with the next full copy up to 20 s later.
TEST(netrec_told_at_once) {
    NtSim *n = nt_new(40, 10, 0, 816);
    int u[2], i, k;
    pair(n, u);
    nt_run(n, 25.0);
    for (k = 0; k < 4; k++) {   // four times, 2 s apart: no chance that the slow copy is just due
        i = world_find_uid(n->w[1], u[1]);
        n->w[1]->crafts[i].been |= 1u << (BODY_COUNT - 1 - k);
        nt_run(n, 2.0);
        i = world_find_uid(n->w[0], u[1]);
        CHECK_MSG(i >= 0 && (n->w[0]->crafts[i].been >> (BODY_COUNT - 1 - k) & 1), "time %d", k);
    }
    nt_free(n);
}

static int s_n;
static int apart(NtSim *n) { return nt_count(n->w[0], 2) == s_n && nt_count(n->w[1], 2) == s_n && nt_count(n->w[1], 0) == 1 && nt_agree(n) == NULL; }

TEST(netrec_ride_and_undock) {
    int seed;
    for (seed = 0; seed < 4; seed++) {
        NtSim *n = nt_new(60, 30, seed & 1 ? 10 : 0, 820u + (unsigned)seed);
        int u[2], k;
        pair(n, u);
        nt_run(n, 2.0);
        CHECK(nm_dock(n, 1, u[0], 0, u[1], 1));
        nt_run(n, 8.0);
        CHECK(netsync_request_undock(n->s[1], (uint32_t)u[0], 0xFFFF));
        s_n = 2;
        CHECK(nt_until(n, 25.0, apart));
        nt_run(n, 2.0);
        for (k = 0; k < 2; k++) {
            int i, at = -1;
            for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (n->w[k]->crafts[i].alive && !n->w[k]->crafts[i].remote) at = i;
            CHECK(at >= 0);
            if (at < 0) continue;
            CHECK_MSG(has(&n->w[k]->crafts[at], k), "console %d: been 0x%x speed %g", k, (unsigned)n->w[k]->crafts[at].been, n->w[k]->crafts[at].rec.topSpeed);
            CHECK_MSG(strcmp(n->w[k]->crafts[at].name, k ? "BOBS" : "ANNS") == 0, "console %d flies %s", k, n->w[k]->crafts[at].name);
        }
        nt_free(n);
    }
}

// The server starts again on its save, and both consoles were off.
TEST(netrec_server_restart) {
    NtSim *n = nt_new(40, 10, 0, 813);
    int u[2], k;
    size_t len;
    pair(n, u);
    nt_run(n, 25.0);
    len = relay_save(n->relay, s_save, sizeof s_save);
    CHECK(len > 0);
    n->frozen[0] = n->frozen[1] = 1;
    nt_restart(n, s_save, len);
    reborn(n, 0);
    reborn(n, 1);
    n->frozen[0] = n->frozen[1] = 0;
    nt_run(n, 20.0);
    for (k = 0; k < 2; k++) {
        int i = world_find_uid(n->w[k], u[k]);
        CHECK(i >= 0 && !n->w[k]->crafts[i].remote);
        if (i >= 0) CHECK_MSG(has(&n->w[k]->crafts[i], k), "console %d: been 0x%x", k, (unsigned)n->w[k]->crafts[i].been);
    }
    nt_free(n);
}

// Joined, and the server starts again: the one who rode still gets his own back.
TEST(netrec_server_restart_joined) {
    NtSim *n = nt_new(40, 10, 0, 814);
    int u[2], k;
    size_t len;
    pair(n, u);
    nt_run(n, 2.0);
    CHECK(nm_dock(n, 1, u[0], 0, u[1], 1));
    nt_run(n, 8.0);
    len = relay_save(n->relay, s_save, sizeof s_save);
    n->frozen[0] = n->frozen[1] = 1;
    nt_restart(n, s_save, len);
    reborn(n, 0);
    reborn(n, 1);
    n->frozen[0] = n->frozen[1] = 0;
    nt_run(n, 20.0);
    CHECK(nt_count(n->w[0], 2) == 1);
    CHECK(netsync_request_undock(n->s[1], (uint32_t)u[0], 0xFFFF));
    s_n = 2;
    CHECK(nt_until(n, 25.0, apart));
    nt_run(n, 2.0);
    for (k = 0; k < 2; k++) {
        int i = nm_mine(n, k), at = i > 0 ? world_find_uid(n->w[k], i) : -1;
        CHECK(at >= 0);
        if (at >= 0) CHECK_MSG(has(&n->w[k]->crafts[at], k) && strcmp(n->w[k]->crafts[at].name, k ? "BOBS" : "ANNS") == 0, "console %d: %s been 0x%x",
                               k, n->w[k]->crafts[at].name, (unsigned)n->w[k]->crafts[at].been);
    }
    nt_free(n);
}

// Who brought which part must hold for all four (D5): players 2, 3 and 4 dock on player 1, ride, get off and
// have their ship back; the host sees who his passenger is.
TEST(netrec_every_player_rides) {
    static Craft bp;
    int g, k, i;
    nm_ship(&bp, 1);
    for (g = 1; g < 4; g++) {
        NtSim *n = nt_newk(4, 40, 10, 0, 815u + (unsigned)g);
        int u[4];
        CHECK(nt_join(n));
        for (k = 0; k < 4; k++) u[k] = n->w[k]->crafts[nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + 0.5 * k, 8e5)].uid;
        CHECK(nt_know(n, 4));
        CHECK(nm_dock(n, g, u[0], 0, u[g], 3));
        nt_run(n, 8.0);
        CHECK(nm_owner(n, u[0]) == 0);
        CHECK_MSG(netsync_riding(n->s[g]) >= 0, "player %d is not riding", g + 1);
        for (k = 0; k < 4; k++) if (k != g) CHECK(netsync_riding(n->s[k]) < 0);
        CHECK_MSG(netsync_passenger(n->s[0]) == g + 1, "passenger %d, not %d", netsync_passenger(n->s[0]), g + 1);
        for (k = 0; k < 4; k++) {   // all four know whose parts they are
            int at = world_find_uid(n->w[k], u[0]), own[6] = { 0 };
            CHECK(at >= 0);
            for (i = 0; at >= 0 && i < n->w[k]->crafts[at].nparts; i++) own[n->w[k]->crafts[at].parts[i].owner]++;
            CHECK_MSG(own[1] > 0 && own[1] == own[g + 1] && own[0] == 0, "console %d: %d of nobody, %d of 1, %d of %d", k, own[0], own[1], own[g + 1], g + 1);
        }
        CHECK(netsync_request_undock(n->s[g], (uint32_t)u[0], 0xFFFF));
        for (k = 0; k < 20 && (nt_count(n->w[g], 2) != 4 || nt_agree(n)); k++) nt_run(n, 1.0);
        CHECK_MSG(nt_count(n->w[g], 2) == 4 && nt_count(n->w[g], 0) == 1 && nt_count(n->w[0], 0) == 1, "%d crafts, %d of player %d, %d of player 1",
                  nt_count(n->w[g], 2), nt_count(n->w[g], 0), g + 1, nt_count(n->w[0], 0));
        CHECK(netsync_riding(n->s[g]) < 0 && netsync_passenger(n->s[0]) == 0);
        nt_free(n);
    }
}
