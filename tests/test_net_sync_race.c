// test_net_sync_race.c - races as the consoles see them: who may win, by which craft, after a lost connection.
#include <math.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_flight_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/terrain.h"
#include "sim/world_int.h"

static int in_state(NtSim *n, int state) {
    int k;
    for (k = 0; k < n->nk; k++) if (!n->cut[k] && !n->frozen[k] && netsync_race(n->s[k])->state != state) return 0;
    return 1;
}
static int running(NtSim *n) { return in_state(n, NET_RACE_RUN); }
static int over(NtSim *n) { return in_state(n, NET_RACE_DONE); }

static int pad(NtSim *n, int k) {                  // a craft on the ground, flown (0.6 and 0.7 are steep slopes)
    static Craft bp;
    nm_ship(&bp, 1);
    return n->w[k]->crafts[nt_ground(n, k, &bp, 0.3 + 0.02 * k)].uid;
}

// The craft uid of console k jumps into a circular orbit (what a real flight does in minutes), at vf times its speed.
static void lift(NtSim *n, int k, int uid, int body, double alt, double vf) {
    tf_place(n->w[k], world_find_uid(n->w[k], uid), body, 1.0 + k, alt, 0, 0.0, vf * sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)));
}

static void start(NtSim *n, int kind) {
    int k;
    CHECK(netsync_race_op(n->s[0], NET_RACE_OP_OPEN, kind));
    nt_run(n, 1.0);
    for (k = 1; k < n->nk; k++) CHECK(netsync_race_op(n->s[k], NET_RACE_OP_JOIN, kind));
    CHECK(nt_until(n, 3.0, running));
    nt_run(n, NET_RACE_COUNTDOWN + 1.0);
}

TEST(netsync_race_orbit) {
    NtSim *n = nt_newk(3, 60, 20, 5, 700);
    const NetRace *q;
    int u[3], k;
    CHECK(nt_join(n));
    for (k = 0; k < 3; k++) u[k] = pad(n, k);
    nt_run(n, 4.0);
    start(n, NET_RACE_ORBIT);
    nt_run(n, 5.0);
    CHECK(running(n));                                         // on the pad nobody wins
    lift(n, 1, u[1], BODY_EARTH, 2e5, 1.0);
    nt_run(n, 4.0);
    for (k = 0; k < 3; k++) {
        q = netsync_race(n->s[k]);
        CHECK(q->state == NET_RACE_RUN && q->winner == 2 && q->finish[2] > q->start && q->finish[1] == 0.0);
        CHECK_MSG(q->finish[2] - q->start > 4.0 && q->finish[2] - q->start < 14.0, "%.1f s", q->finish[2] - q->start);
    }
    lift(n, 2, u[2], BODY_EARTH, 3e5, 1.0);
    CHECK(nt_until(n, 6.0, over));                             // one is left: over
    q = netsync_race(n->s[0]);
    CHECK(q->winner == 2 && q->finish[3] > q->finish[2] && q->finish[1] == 0.0);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// Which crafts count: not what was up there before, not a piece of it, and not somebody else's.
TEST(netsync_race_old_ships_do_not_win) {
    static Craft bp;
    NtSim *n = nt_newk(2, 50, 20, 5, 710);
    const NetRace *q;
    int up, u1, k;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    up = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    u1 = pad(n, 1);
    nt_run(n, 4.0);
    start(n, NET_RACE_ORBIT);
    nt_run(n, 4.0);
    q = netsync_race(n->s[0]);
    CHECK(q->state == NET_RACE_RUN && q->winner == 0);
    n->cut[0] = 1;                                             // a lost connection does not make it new
    nt_run(n, 12.0);
    n->cut[0] = 0;
    for (k = 0; k < 30 && !netsync_ready(n->s[0]); k++) nt_run(n, 1.0);
    nt_run(n, 5.0);
    q = netsync_race(n->s[0]);
    CHECK(q->state == NET_RACE_RUN && q->winner == 0);
    CHECK(world_find_uid(n->w[0], up) >= 0);
    lift(n, 1, u1, BODY_EARTH, 2e5, 1.0);
    CHECK(nt_until(n, 6.0, over));
    CHECK(netsync_race(n->s[0])->winner == 2);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

TEST(netsync_race_lands_and_is_new_again) {
    static Craft bp;
    NtSim *n = nt_newk(2, 50, 20, 0, 720);
    World *w = n->w[0];
    double ground;
    int up, i;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    up = pad(n, 0);
    nt_run(n, 4.0);
    ground = v2d_len(v2d_sub(w->crafts[world_find_uid(w, up)].pos, body_pos(BODY_EARTH, w->time))) - g_bodies[BODY_EARTH].radius -
             terrain_height(BODY_EARTH, 0.3);
    lift(n, 0, up, BODY_EARTH, 3e5, 1.0);
    pad(n, 1);
    nt_run(n, 4.0);
    start(n, NET_RACE_MOON_ORBIT);
    lift(n, 0, up, BODY_MOON, 1e5, 1.0);                            // it was in space already
    nt_run(n, 5.0);
    CHECK(netsync_race(n->s[0])->winner == 0);
    tf_place(w, world_find_uid(w, up), BODY_EARTH, 0.3, ground + 0.3, 1, 0.0, 0.0);     // the same ship stands on Earth again ...
    nt_run(n, 8.0);
    i = world_find_uid(w, up);
    CHECK(i >= 0 && w->crafts[i].soi == BODY_EARTH && (w->crafts[i].grounded || w->crafts[i].parked));
    CHECK(netsync_race(n->s[0])->winner == 0);
    lift(n, 0, up, BODY_MOON, 1e5, 1.0);                            // ... and flies there
    CHECK(nt_until(n, 6.0, over));
    CHECK(netsync_race(n->s[1])->winner == 1);
    nt_free(n);
}

// A suborbital hop is no orbit; the Moon's orbit is not Earth's; a landing is not an orbit.
TEST(netsync_race_goal_is_exact) {
    NtSim *n = nt_newk(2, 40, 10, 0, 730);
    int u, i;
    CHECK(nt_join(n));
    u = pad(n, 0);
    pad(n, 1);
    nt_run(n, 4.0);
    start(n, NET_RACE_ORBIT);
    lift(n, 0, u, BODY_EARTH, 2e5, 0.7);                           // falls back
    nt_run(n, 3.0);
    CHECK(netsync_race(n->s[0])->winner == 0);
    lift(n, 0, u, BODY_MOON, 1e5, 1.0);
    nt_run(n, 3.0);
    CHECK(netsync_race(n->s[0])->winner == 0);
    lift(n, 0, u, BODY_EARTH, 2e5, 1.6);                           // flies away for good
    nt_run(n, 3.0);
    CHECK(netsync_race(n->s[0])->winner == 0);
    lift(n, 0, u, BODY_EARTH, 2e5, 1.0);
    for (i = 0; i < 8 && !over(n); i++) nt_run(n, 1.0);
    CHECK(netsync_race(n->s[1])->winner == 1);
    nt_free(n);
}

// Mid-race: one leaves, one loses the connection for good, the last one has won.
TEST(netsync_race_leaving) {
    NtSim *n = nt_newk(4, 50, 20, 5, 740);
    const NetRace *q;
    int k;
    CHECK(nt_join(n));
    for (k = 0; k < 4; k++) pad(n, k);
    nt_run(n, 4.0);
    start(n, NET_RACE_MOON_LAND);
    CHECK(netsync_race_op(n->s[2], NET_RACE_OP_LEAVE, 0));
    nt_run(n, 2.0);
    q = netsync_race(n->s[0]);
    CHECK(q->state == NET_RACE_RUN && q->left == 4);
    n->cut[3] = 1;
    nt_run(n, 30.0);
    CHECK(netsync_race(n->s[0])->left == 4);                   // a minute to come back
    n->cut[3] = 0;
    nt_run(n, 20.0);
    CHECK(netsync_race(n->s[0])->left == 4 && netsync_race(n->s[3])->state == NET_RACE_RUN);
    n->cut[3] = 1;
    nt_run(n, 100.0);   // RL_LIVE_MS before the relay drops him, then the minute
    CHECK(netsync_race(n->s[0])->left == 12 && netsync_race(n->s[0])->state == NET_RACE_RUN);
    CHECK(netsync_race_op(n->s[1], NET_RACE_OP_LEAVE, 0));
    CHECK(nt_until(n, 4.0, over));
    CHECK(netsync_race(n->s[0])->winner == 1 && netsync_race(n->s[0])->finish[1] == 0.0);
    n->cut[3] = 0;
    nt_run(n, 20.0);
    CHECK(netsync_race(n->s[3])->state == NET_RACE_DONE);      // who comes back late sees it
    CHECK(netsync_race_op(n->s[3], NET_RACE_OP_OPEN, NET_RACE_ORBIT));
    nt_run(n, 2.0);
    CHECK(in_state(n, NET_RACE_OPEN) && netsync_race(n->s[0])->host == 4 && netsync_race(n->s[0])->joined == 8);
    CHECK(n->badWorld == 0);
    nt_free(n);
}
