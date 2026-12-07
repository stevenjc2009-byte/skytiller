// test_eva_board.c - boarding goes through a hatch only (a pod part): an astronaut at the foot
// of a tall rocket touches tanks and engines but cannot board; next to the pod it can.
// (Replaces the 2026-11-30 "any part boards" rule, owner GAME-4 2026-12-02.)
#include <math.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_eva_util.h"

TEST(eva_board_only_through_a_pod) {
    static World w;
    Craft bp;
    int rocket, astro, boarded = 0, i, pod;
    tf_ref2(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    te_stand_on_ground(&w, astro);   // the hatch is high up and the fall would kill him (test_eva_pad.c)
    for (i = 0; i < 900 && !w.crafts[astro].grounded; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[astro].grounded);
    double h = (double)w.crafts[rocket].halfExtent;
    CHECK_MSG(h > 8.0, "rocket half extent %.1f m: not a tall rocket", h);
    for (i = 0; i < 300 && !boarded; i++) {   // standing at the foot, against tanks / engine
        w.crafts[astro].evaWalkDir = 0;
        world_step(&w, TF_DT);
        w.nevents = 0;
        boarded = world_board(&w);
    }
    CHECK_MSG(!boarded, "boarded through a tank / engine at the foot of the rocket");
    CHECK(w.crafts[rocket].crew == 0);
    // Put the astronaut right beside the pod: now the hatch is in reach.
    {
        Craft *c = &w.crafts[rocket];
        pod = world_pod_nth(c, 0);
        CHECK(pod >= 0);
        if (pod < 0) return;
        w.crafts[astro].pos = craft_local_to_world(c, v2f(c->parts[pod].x + 1.6f, c->parts[pod].y));
        w.crafts[astro].vel = c->vel;
    }
    CHECK(world_board(&w) == 1);
    CHECK(w.active == rocket && w.crafts[rocket].crew == 1);
}
