// test_dock_pick.c - three ships docked: the list of pairs, and who may undock which.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_pick.h"
#include "sim/remote.h"

// ANN's ship with two ports; BOB and CY dock their ships to it; DEE flies alone.
static NtSim *stack3(int u[4], unsigned seed) {
    static Craft bp[4];
    static const char *const name[4] = { "HUB", "BOBSHIP", "CYSHIP", "DEESHIP" };
    NtSim *n = nt_newk(4, 50, 20, seed & 1 ? 8 : 0, 900u + seed);
    int k;
    CHECK(nt_join(n));
    for (k = 0; k < 4; k++) {
        nm_ship(&bp[k], k ? 1 : 2);
        snprintf(bp[k].name, sizeof bp[k].name, "%s", name[k]);
        u[k] = n->w[k]->crafts[nt_orbit(n, k, &bp[k], BODY_EARTH, 0.4 + 0.5 * k, 3e5)].uid;
    }
    CHECK(nt_know(n, 4));
    CHECK(nm_dock(n, 1, u[0], 0, u[1], 3));
    CHECK(nm_dock(n, 2, u[0], 1, u[2], 2));
    nt_run(n, 3.0);
    CHECK(netsync_riding(n->s[1]) >= 0 && netsync_riding(n->s[2]) >= 0);
    return n;
}

// The pair console k sees between players a and b, -1 = none.
static int pair_of(NtSim *n, int k, int uid, int a, int b) {
    DockPick p[4];
    int slot = world_find_uid(n->w[k], uid), i, m;
    if (slot < 0) return -1;
    m = dock_pick_list(&n->w[k]->crafts[slot], p, 4);
    for (i = 0; i < m; i++)
        if ((p[i].ownerA == a && p[i].ownerB == b) || (p[i].ownerA == b && p[i].ownerB == a)) return p[i].port;
    return -1;
}

static void settle(NtSim *n, int crafts) {
    int k;
    for (k = 0; k < 20 && (nt_count(n->w[3], 2) != crafts || nt_agree(n)); k++) nt_run(n, 1.0);
}

TEST(dock_pick_lists_every_pair_with_names) {
    int u[4], i, m, k;
    NtSim *n = stack3(u, 0);
    for (k = 0; k < 3; k++) {                       // the pilot and both riders see the same list
        DockPick p[4];
        int slot = world_find_uid(n->w[k], u[0]), bob = 0, cy = 0;
        CHECK(slot >= 0);
        m = dock_pick_list(&n->w[k]->crafts[slot], p, 4);
        CHECK_MSG(m == 2 && m == dock_pairs(&n->w[k]->crafts[slot]), "console %d: %d pairs", k, m);
        for (i = 0; i < m; i++) {
            const char *hub = p[i].ownerA == 1 ? p[i].shipA : p[i].shipB;
            const char *far = p[i].ownerA == 1 ? p[i].shipB : p[i].shipA;
            int other = p[i].ownerA == 1 ? p[i].ownerB : p[i].ownerA;
            CHECK_MSG(strcmp(hub, "HUB") == 0, "console %d pair %d: hub side '%s'", k, i, hub);
            if (other == 2) bob = strcmp(far, "BOBSHIP") == 0;
            if (other == 3) cy = strcmp(far, "CYSHIP") == 0;
        }
        CHECK_MSG(bob && cy, "console %d: bob %d cy %d", k, bob, cy);
        CHECK(dock_pick_list(&n->w[k]->crafts[slot], p, 1) == 1);        // never more than asked for
    }
    nt_free(n);
}

// CY has no part in the pair ANN - BOB and takes it apart: BOB gets off, CY stays on.
TEST(netsync_third_player_undocks_a_pair_not_his) {
    unsigned seed;
    for (seed = 0; seed < 4; seed++) {
        int u[4], port;
        NtSim *n = stack3(u, 10u + seed);
        port = pair_of(n, 2, u[0], 1, 2);
        CHECK(port >= 0);
        CHECK(netsync_request_undock(n->s[2], (uint32_t)u[0], (uint16_t)port));
        settle(n, 3);
        CHECK_MSG(nt_count(n->w[3], 2) == 3 && nt_agree(n) == NULL, "seed %u: %d crafts", seed, nt_count(n->w[3], 2));
        CHECK_MSG(netsync_riding(n->s[1]) < 0 && nm_mine(n, 1) >= 0, "seed %u: BOB did not get off", seed);
        CHECK_MSG(netsync_riding(n->s[2]) >= 0, "seed %u: CY left too", seed);
        CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
        nt_free(n);
    }
}

// A port that is no longer docked takes nothing apart, and neither does a player with no ship in the stack.
TEST(netsync_undock_stale_port_and_outsider_do_nothing) {
    int u[4], port, before, slot, i, loose = -1;
    NtSim *n = stack3(u, 20u);
    before = nt_count(n->w[0], 2);
    port = pair_of(n, 3, u[0], 1, 2);
    CHECK(port >= 0 && netsync_request_undock(n->s[3], (uint32_t)u[0], (uint16_t)port));     // DEE: no ship in it
    nt_run(n, 6.0);
    CHECK_MSG(nt_count(n->w[0], 2) == before, "the outsider undocked: %d crafts", nt_count(n->w[0], 2));
    slot = world_find_uid(n->w[2], u[0]);
    CHECK(slot >= 0);
    for (i = 0; i < n->w[2]->crafts[slot].nparts && loose < 0; i++)
        if (!dock_is_docked(&n->w[2]->crafts[slot], i)) loose = i;
    CHECK(loose >= 0 && netsync_request_undock(n->s[2], (uint32_t)u[0], (uint16_t)loose));   // CY, not a docked port
    nt_run(n, 6.0);
    CHECK_MSG(nt_count(n->w[0], 2) == before, "a stale port undocked something: %d crafts", nt_count(n->w[0], 2));
    nt_free(n);
}
