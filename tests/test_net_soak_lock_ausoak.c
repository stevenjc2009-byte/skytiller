// test_net_soak_lock_ausoak.c - regression for soak seed 2: a ship handed over for a dock is still mine here until the relay's OWN comes
// back. It must not dock on this console meanwhile, or the new owner merges it too and its parts exist twice.
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_net_sync_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"

TEST(ausoak_give_locks_dock) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 91);
    int i, uid;
    nm_ship(&bp, 1);
    if (!nt_join(n)) { CHECK_MSG(0, "console never joined"); nt_free(n); return; }   // a sabotaged relay must read red, not crash the guard (aunet2: no_reset arm exited 86 here)
    nt_orbit(n, 0, &bp, BODY_EARTH, 1.4, 8e5);
    i = nt_orbit(n, 1, &bp, BODY_EARTH, 0.4, 8e5);
    if (i < 0) { CHECK_MSG(0, "no craft placed"); nt_free(n); return; }
    uid = n->w[1]->crafts[i].uid;
    CHECK(nt_know(n, 2));
    CHECK(n->w[1]->crafts[i].dockLock <= 0.0f);
    CHECK(ns_give(n->s[1], (uint32_t)uid, 1) == 0);           // to console 0's player
    CHECK_MSG(n->w[1]->crafts[i].dockLock >= 4.9f, "dockLock %.2f s right after the hand over", (double)n->w[1]->crafts[i].dockLock);
    nt_free(n);
}
