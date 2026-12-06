// test_paint_sync.c - rocket paint (NEW-9) over the line: a painted craft arrives painted, and a
// paint change alone sends the craft again.
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "net/net_proto.h"
#include "sim/bodies.h"
#include "sim/paint.h"
#include "sim/remote.h"

TEST(paint_sync_other_player_sees_paint_and_changes) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 21);
    int i0, j, u;
    tf_ref2(&bp);
    bp.parts[0].paint = 2 | PAINT_STRIPE;
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    CHECK(i0 >= 0);
    if (i0 < 0) { nt_free(n); return; }
    u = n->w[0]->crafts[i0].uid;
    nt_run(n, 2.0);
    j = world_find_uid(n->w[1], u);
    CHECK(j >= 0 && n->w[1]->crafts[j].parts[0].paint == (2 | PAINT_STRIPE));
    // a new name sends the whole craft, so the slow 5 s refresh is far off when the paint changes
    strcpy(n->w[0]->crafts[i0].name, "REPAINT");
    nt_run(n, 1.0);
    j = world_find_uid(n->w[1], u);
    CHECK(j >= 0 && strcmp(n->w[1]->crafts[j].name, "REPAINT") == 0);
    n->w[0]->crafts[i0].parts[0].paint = 5;
    nt_run(n, 1.5);
    j = world_find_uid(n->w[1], u);
    CHECK_MSG(j >= 0 && n->w[1]->crafts[j].parts[0].paint == 5, "paint on the other console: %d",
              j >= 0 ? n->w[1]->crafts[j].parts[0].paint : -1);
    nt_free(n);
}
