// test_world_slots.c - craft slots and control hand-over: a full world makes room by
// dropping far debris, the dead active slot is not reused, held controls are released
// when control moves, and after a split control stays with the crewed pod.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/staging.h"

TEST(world_full_drops_far_debris) {
    static World w;
    Craft bp, deb;
    int a, i, idx, far = -1, ndeb = 0;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    deb = w.crafts[a];
    deb.kind = CRAFT_DEBRIS;
    deb.crew = 0;
    for (i = 1; i < WORLD_MAX_CRAFTS; i++) {
        deb.pos = v2d_add(w.crafts[a].pos, v2d(100.0 * i, 0.0));
        idx = world_add_craft(&w, &deb);
        CHECK(idx >= 0);
        far = idx;
    }
    deb.kind = CRAFT_ROCKET;   // a separating lander: must not be refused
    idx = world_add_craft(&w, &deb);
    CHECK_MSG(idx == far, "full world: lander got slot %d, farthest debris was %d", idx, far);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive && w.crafts[i].kind == CRAFT_DEBRIS) ndeb++;
    CHECK(ndeb == WORLD_MAX_CRAFTS - 2);
    CHECK(w.active == a);
}

TEST(world_dead_active_slot_not_reused) {
    static World w;
    Craft bp, c2;
    int a, b, c;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    c2 = w.crafts[a];
    b = world_add_craft(&w, &c2);
    w.crafts[a].alive = 0;            // the active craft was destroyed
    c = world_add_craft(&w, &c2);
    CHECK(b >= 0 && c >= 0);
    CHECK_MSG(c != a, "new craft took the dead active slot %d", a);
}

TEST(world_control_switch_releases_inputs) {
    static World w;
    Craft bp;
    int rocket, astro;
    tf_ref2(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    w.crafts[rocket].rotInput = 1.0f;      // stick held while tapping EVA
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    CHECK(w.crafts[rocket].rotInput == 0.0f);
    w.crafts[astro].evaWalkDir = 1;        // walking, jetpack on, then switch away
    w.crafts[astro].throttle = 1.0f;
    w.crafts[astro].rotInput = -1.0f;
    world_set_active(&w, rocket);
    CHECK(w.active == rocket);
    CHECK(w.crafts[astro].evaWalkDir == 0 && w.crafts[astro].throttle == 0.0f &&
          w.crafts[astro].rotInput == 0.0f);
}

// Probe core (index 0) / tank / decoupler / pod: when the decoupler goes, the crewed pod
// piece keeps control, not the probe stage that happens to have the lower part index.
TEST(world_split_control_stays_with_crew) {
    static World w;
    static Craft bp;
    int probe, tank, dec, pod, ci, i, podCraft = -1;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    tank = blueprint_attach(&bp, P_TANK_1x2, probe, ATT_BOTTOM, 0.0f, 0);
    dec = blueprint_attach(&bp, P_DECOUPLER_1, tank, ATT_BOTTOM, 0.0f, 0);
    pod = blueprint_attach(&bp, P_POD1, dec, ATT_BOTTOM, 0.0f, 0);
    CHECK_MSG(probe == 0 && tank >= 0 && dec >= 0 && pod >= 0, "build %d %d %d %d", probe, tank, dec, pod);
    if (pod < 0) return;
    ci = tf_spawn(&w, &bp);
    w.crafts[ci].crew = 1;
    tf_place(&w, ci, BODY_EARTH, 0.3, 200000.0, 0, 0.0,
             sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 200000.0)));
    w.crafts[ci].parts[dec].state |= PS_DESTROYED;
    w.crafts[ci].needSplit = 1;
    world_split(&w, ci, NULL);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive && w.crafts[i].crew > 0) podCraft = i;
    CHECK(podCraft >= 0);
    CHECK_MSG(w.active == podCraft, "control on craft %d, crew on craft %d", w.active, podCraft);
}

// Parts hot from a skimming pass cool down during time warp (on rails, no heat_step).
TEST(world_rails_warp_cools_parts) {
    static World w;
    Craft bp;
    int a, i;
    double alt = 200000.0;
    float t0;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    tf_place(&w, a, BODY_EARTH, 0.3, alt, 0, 0.0,
             sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + alt)));
    for (i = 0; i < w.crafts[a].nparts; i++) w.crafts[a].parts[i].temp = 1100.0f;
    t0 = w.crafts[a].parts[0].temp;
    for (i = 0; i < 20; i++) {   // ~10 h of warp
        w.warpIndex = 10;
        world_step(&w, TF_DT);
    }
    printf("  pod temp %.0f K -> %.0f K after %.0f s warp\n", (double)t0,
           (double)w.crafts[a].parts[0].temp, w.time);
    CHECK(w.time > 30000.0);
    CHECK_MSG(w.crafts[a].parts[0].temp < 400.0f, "pod still %.0f K", (double)w.crafts[a].parts[0].temp);
}

// A crash flood of part explosions leaves room for the events the player must see.
TEST(world_events_keep_room_after_crash) {
    static World w;
    int i;
    world_init(&w);
    for (i = 0; i < 48; i++) world_push_event(&w, EV_EXPLODE, v2d(0, 0), v2d(0, 0), 1.0f, 0, 0);
    world_push_event(&w, EV_LANDED, v2d(0, 0), v2d(0, 0), 0.0f, 0, 0);
    CHECK(w.nevents > 0 && w.events[w.nevents - 1].type == EV_LANDED);
}

// A free-flying (not parked, not on rails) non-active craft must join the rails before a
// rails warp advances w->time; otherwise it stays put while the clock jumps.
TEST(world_rails_warp_takes_free_flying_craft) {
    static World w;
    Craft bp, c2;
    int a, b;
    double alt = 200000.0, vt = sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + alt));
    Vec2d p0, p1;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    tf_place(&w, a, BODY_EARTH, 0.3, alt, 0, 0.0, vt);
    c2 = w.crafts[a];
    b = world_add_craft(&w, &c2);
    CHECK(b >= 0 && b != a);
    tf_place(&w, b, BODY_EARTH, 1.5, alt, 0, 0.0, vt);
    CHECK(!w.crafts[b].onRails && !w.crafts[b].parked);
    p0 = w.crafts[b].pos;
    w.warpIndex = 8;
    CHECK(world_clamp_warp(&w, 8) == 8);
    world_step(&w, TF_DT);
    p1 = w.crafts[b].pos;
    CHECK_MSG(w.crafts[b].onRails, "second craft never put on rails");
    CHECK_MSG(v2d_len(v2d_sub(p1, p0)) > 1000.0, "second craft moved only %.1f m in a 1000x step",
              v2d_len(v2d_sub(p1, p0)));
}

// World full, the craft being split is the farthest debris: eviction must not pick it.
TEST(world_split_never_evicts_source) {
    static World w;
    Craft bp, deb, src;
    int a, i, t1, d, t2, si, uid;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    deb = w.crafts[a];
    deb.kind = CRAFT_DEBRIS;
    deb.crew = 0;
    for (i = 1; i < WORLD_MAX_CRAFTS - 1; i++) {
        deb.pos = v2d_add(w.crafts[a].pos, v2d(100.0 * i, 0.0));
        CHECK(world_add_craft(&w, &deb) >= 0);
    }
    blueprint_clear(&src);
    t1 = blueprint_place_root(&src, P_TANK_2x2);
    d = blueprint_attach(&src, P_DECOUPLER_2, t1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(&src, P_TANK_2x2, d, ATT_BOTTOM, 0.0f, 0);
    CHECK(t1 >= 0 && d >= 0 && t2 >= 0);
    src.kind = CRAFT_DEBRIS;
    src.pos = v2d_add(w.crafts[a].pos, v2d(1.0e5, 0.0));   // farthest of all
    si = world_add_craft(&w, &src);
    CHECK(si >= 0);
    CHECK(tf_count(&w, -1) == WORLD_MAX_CRAFTS);
    w.crafts[si].kind = CRAFT_DEBRIS;
    uid = w.crafts[si].uid;
    w.crafts[si].parts[d].state |= PS_DESTROYED;
    w.crafts[si].needSplit = 1;
    world_split(&w, si, NULL);
    CHECK_MSG(w.crafts[si].alive && w.crafts[si].uid == uid, "source craft was evicted / overwritten");
    CHECK(w.crafts[si].nparts == 1);
    CHECK(tf_count(&w, -1) == WORLD_MAX_CRAFTS);
}
