// test_net_sync_restart.c - the server dies and starts again on an old save: nothing that flies may vanish.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"

static unsigned char s_save[400000];

// Ann and Bob fly one craft each, Ann launches a second after the save. Dies at 20 s (or 80 s).
static void restart_case(double before, int saved, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 5, seed);
    size_t len = 0;
    int u[3];
    double t;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    u[0] = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    u[1] = n->w[1]->crafts[nt_orbit(n, 1, &bp, BODY_EARTH, 0.6, 3e5)].uid;
    nt_run(n, before);
    if (saved) len = relay_save(n->relay, s_save, sizeof s_save);
    CHECK(!saved || len > 0);
    u[2] = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.8, 3e5)].uid;
    nt_run(n, 8.0);
    CHECK(nt_count(n->w[0], 2) == 3 && nt_count(n->w[1], 2) == 3);
    t = n->w[0]->time;
    nt_restart(n, s_save, len);
    nt_run(n, 40.0);
    CHECK_MSG(nt_count(n->w[0], 2) == 3, "Ann has %d crafts", nt_count(n->w[0], 2));
    CHECK_MSG(nt_count(n->w[1], 2) == 3, "Bob has %d crafts", nt_count(n->w[1], 2));
    CHECK(nt_count(n->w[0], 0) == 2 && nt_count(n->w[1], 0) == 1);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK(relay_crafts(n->relay) == 3 && n->badWorld == 0);
    (void)t; (void)u;
    nt_free(n);
}

TEST(netsync_restart_early_without_save) { restart_case(6.0, 0, 61); }
TEST(netsync_restart_early_old_save) { restart_case(6.0, 1, 62); }
TEST(netsync_restart_late_old_save) { restart_case(80.0, 1, 63); }
TEST(netsync_restart_late_without_save) { restart_case(80.0, 0, 64); }

// No crash: Ann was away, Bob lost her craft meanwhile. Then it is gone for her too.
TEST(netsync_restart_not_after_a_mere_absence) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 65);
    int u, k;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    u = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.6, 3e5);
    nt_run(n, 6.0);
    n->cut[0] = 1;
    nt_run(n, NT_DROP_S + 4.0);
    k = world_find_uid(n->w[1], u);
    CHECK(k >= 0 && !n->w[1]->crafts[k].remote);
    if (k >= 0) n->w[1]->crafts[k].alive = 0;
    nt_run(n, 4.0);
    n->cut[0] = 0;
    nt_run(n, 14.0);
    CHECK(world_find_uid(n->w[0], u) < 0);
    CHECK(nt_count(n->w[0], 2) == 1 && nt_count(n->w[1], 2) == 1);
    nt_free(n);
}
