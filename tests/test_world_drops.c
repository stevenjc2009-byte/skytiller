// test_world_drops.c - owner fixes 2026-12-02: a full world frees a far unmanned craft (or says
// WORLD FULL), nearest-craft lookup for the crash menu, clearing debris, the flag limit result,
// pieces keep flying while they hold a command part, EVA from a chosen pod.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/staging.h"

// Fill every free slot with a copy of the active craft turned into `kind`, crew as given,
// each 100 m farther from the active craft than the one before.
static void fill_world(World *w, int a, CraftKind kind, int crew) {
    Craft c = w->crafts[a];
    int i;
    c.kind = kind;
    c.crew = crew;
    for (i = 1; i < WORLD_MAX_CRAFTS; i++) {
        c.pos = v2d_add(w->crafts[a].pos, v2d(100.0 * i, 0.0));
        CHECK(world_add_craft(w, &c) >= 0);
    }
}

TEST(world_full_drops_far_unmanned_craft) {
    static World w;
    Craft bp;
    int a, i, far, got;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    fill_world(&w, a, CRAFT_ROCKET, 0);
    w.crafts[WORLD_MAX_CRAFTS - 1].crew = 1;   // the farthest one has a crew: must be kept
    far = WORLD_MAX_CRAFTS - 2;                // farthest unmanned one
    got = world_add_craft(&w, &w.crafts[a]);
    CHECK_MSG(got == far, "new craft got slot %d, farthest unmanned was %d", got, far);
    CHECK(w.crafts[WORLD_MAX_CRAFTS - 1].alive && w.crafts[WORLD_MAX_CRAFTS - 1].crew == 1);
    CHECK(tf_events(&w, EV_CRAFT_DROPPED, 0) == 1);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) CHECK(w.crafts[i].alive);
    CHECK(w.active == a);
}

TEST(world_full_prefers_debris_over_unmanned_rocket) {
    static World w;
    Craft bp;
    int a, idx;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    fill_world(&w, a, CRAFT_ROCKET, 0);
    w.crafts[3].kind = CRAFT_DEBRIS;           // near, but debris goes first
    idx = world_add_craft(&w, &w.crafts[a]);
    CHECK_MSG(idx == 3, "debris slot 3 should be reused, got %d", idx);
    CHECK(tf_events(&w, EV_CRAFT_DROPPED, 0) == 0);
}

TEST(world_full_nothing_free_says_world_full) {
    static World w;
    static Craft src;
    Craft bp;
    int a, t1, d, t2, p, i, before;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    fill_world(&w, a, CRAFT_ROCKET, 1);        // everything crewed: nothing can be freed
    blueprint_clear(&src);
    p = blueprint_place_root(&src, P_PROBE);
    t1 = blueprint_attach(&src, P_TANK_1x2, p, ATT_BOTTOM, 0.0f, 0);
    d = blueprint_attach(&src, P_DECOUPLER_1, t1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(&src, P_TANK_1x2, d, ATT_BOTTOM, 0.0f, 0);
    CHECK(p >= 0 && t1 >= 0 && d >= 0 && t2 >= 0);
    blueprint_spawn(&src, &w.crafts[a], 0.0, 0, 0);   // the active craft becomes the probe stack
    w.crafts[a].alive = 1;
    w.crafts[a].uid = 1;
    w.crafts[a].parts[d].state |= PS_DESTROYED;
    w.crafts[a].needSplit = 1;
    before = tf_count(&w, -1);
    tf_events(&w, EV_WORLD_FULL, 1);
    world_split(&w, a, NULL);
    CHECK(tf_events(&w, EV_WORLD_FULL, 0) == 1);
    CHECK(tf_count(&w, -1) == before);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) CHECK(w.crafts[i].alive);
}

TEST(world_nearest_craft_picks_closest_live_non_debris) {
    static World w;
    Craft bp, c;
    int a, near, far, deb, wreck;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    CHECK(world_nearest_craft(&w) == -1);
    c = w.crafts[a];
    c.pos = v2d_add(c.pos, v2d(5000.0, 0.0));
    far = world_add_craft(&w, &c);
    c.pos = v2d_add(w.crafts[a].pos, v2d(300.0, 0.0));
    c.kind = CRAFT_DEBRIS;
    deb = world_add_craft(&w, &c);
    c.kind = CRAFT_ROCKET;
    c.pos = v2d_add(w.crafts[a].pos, v2d(200.0, 0.0));
    c.destroyedFlag = 1;
    wreck = world_add_craft(&w, &c);
    c.destroyedFlag = 0;
    c.pos = v2d_add(w.crafts[a].pos, v2d(900.0, 0.0));
    near = world_add_craft(&w, &c);
    CHECK(far >= 0 && deb >= 0 && wreck >= 0 && near >= 0);
    CHECK_MSG(world_nearest_craft(&w) == near, "nearest = %d, want %d", world_nearest_craft(&w), near);
    w.crafts[a].alive = 0;                     // the active craft was destroyed: still works
    CHECK(world_nearest_craft(&w) == near);
    w.crafts[near].alive = 0;
    CHECK(world_nearest_craft(&w) == far);
}

TEST(world_clear_debris_removes_only_debris) {
    static World w;
    Craft bp, c;
    int a, i, n, rockets;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    c = w.crafts[a];
    for (i = 0; i < 6; i++) {
        c.kind = i < 4 ? CRAFT_DEBRIS : CRAFT_ROCKET;
        if (i < 4) {   // junk has nobody aboard (a crewed craft is never swept, whatever its kind)
            int k;
            c.crew = 0;
            for (k = 0; k < c.nparts; k++) c.parts[k].seated = 0;
        }
        c.pos = v2d_add(w.crafts[a].pos, v2d(10.0 * (i + 1), 0.0));
        CHECK(world_add_craft(&w, &c) >= 0);
    }
    n = world_clear_debris(&w);
    rockets = tf_count(&w, CRAFT_ROCKET);
    CHECK_MSG(n == 4, "cleared %d debris, wanted 4", n);
    CHECK(tf_count(&w, CRAFT_DEBRIS) == 0);
    CHECK_MSG(rockets == 3 && w.crafts[a].alive && w.active == a, "rockets %d", rockets);
    CHECK(world_clear_debris(&w) == 0);
}

TEST(world_flag_limit_is_its_own_answer) {
    static World w;
    Craft bp;
    int a, astro;
    tf_ref2(&bp);
    a = tf_spawn(&w, &bp);
    CHECK(a >= 0);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    w.crafts[astro].grounded = 0;
    CHECK(world_plant_flag(&w) == 0);          // in the air: not on the ground
    w.crafts[astro].grounded = 1;
    w.nflags = WORLD_MAX_FLAGS - 1;
    CHECK(world_plant_flag(&w) == 1);
    CHECK(w.nflags == WORLD_MAX_FLAGS);
    CHECK(world_plant_flag(&w) == -1);         // the 17th
    CHECK(w.nflags == WORLD_MAX_FLAGS);
    w.crafts[astro].grounded = 0;
    CHECK(world_plant_flag(&w) == 0);          // not grounded still wins its own message
}

// Pod (root) / tank / decoupler / probe / tank: cut the decoupler and the probe half flies on.
TEST(split_piece_with_probe_stays_rocket) {
    static World w;
    static Craft bp;
    int pod, t1, d, pr, t2, ci, i, rockets = 0, debris = 0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t1 = blueprint_attach(&bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    d = blueprint_attach(&bp, P_DECOUPLER_1, t1, ATT_BOTTOM, 0.0f, 0);
    pr = blueprint_attach(&bp, P_PROBE, d, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(&bp, P_TANK_1x2, pr, ATT_BOTTOM, 0.0f, 0);
    CHECK(pod >= 0 && t1 >= 0 && d >= 0 && pr >= 0 && t2 >= 0);
    if (t2 < 0) return;
    ci = tf_spawn(&w, &bp);
    w.crafts[ci].parts[d].state |= PS_DESTROYED;
    w.crafts[ci].needSplit = 1;
    world_split(&w, ci, NULL);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        if (!w.crafts[i].alive) continue;
        if (w.crafts[i].kind == CRAFT_ROCKET) rockets++;
        if (w.crafts[i].kind == CRAFT_DEBRIS) debris++;
    }
    CHECK_MSG(rockets == 2 && debris == 0, "rockets %d debris %d (probe piece must stay a rocket)",
              rockets, debris);
    CHECK(tf_events(&w, EV_NO_COMMAND, 0) == 0);
}

// The only pod is shot off: the stump (tank) is debris, the player is told why.
TEST(split_last_command_gone_says_so) {
    static World w;
    static Craft bp;
    int pod, t1, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t1 = blueprint_attach(&bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    CHECK(pod >= 0 && t1 >= 0);
    ci = tf_spawn(&w, &bp);
    w.crafts[ci].parts[pod].state |= PS_DESTROYED;
    w.crafts[ci].needSplit = 1;
    world_split(&w, ci, NULL);
    CHECK(w.crafts[ci].kind == CRAFT_DEBRIS);
    CHECK(w.crafts[ci].destroyedFlag == 1);
    CHECK(tf_events(&w, EV_NO_COMMAND, 0) == 1);
}

// Two crewed pods: EVA leaves from the chosen one; a stale choice falls back to the first.
TEST(eva_leaves_from_the_chosen_pod) {
    static World w;
    static Craft bp;
    int pod1, t1, pod2, ci, ast, n;
    double d1, d2;
    blueprint_clear(&bp);
    pod1 = blueprint_place_root(&bp, P_POD1);
    t1 = blueprint_attach(&bp, P_TANK_2x8, pod1, ATT_BOTTOM, 0.0f, 0);
    pod2 = blueprint_attach(&bp, P_POD1, t1, ATT_BOTTOM, 0.0f, 0);
    CHECK(pod1 >= 0 && t1 >= 0 && pod2 >= 0);
    if (pod2 < 0) return;
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 200000.0, 0, 0.0,
             sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 200000.0)));
    w.crafts[ci].crew = 2;
    n = world_pod_count(&w.crafts[ci]);
    CHECK(n == 2 && world_pod_nth(&w.crafts[ci], 0) == pod1 && world_pod_nth(&w.crafts[ci], 1) == pod2);
    CHECK(world_pod_nth(&w.crafts[ci], 2) == -1);
    ast = world_eva_pod(&w, pod2);
    CHECK(ast >= 0);
    if (ast < 0) return;
    {
        const Craft *c = &w.crafts[ci];
        Vec2d a = w.crafts[ast].pos;
        d1 = v2d_len(v2d_sub(a, craft_local_to_world(c, v2f(c->parts[pod1].x, c->parts[pod1].y))));
        d2 = v2d_len(v2d_sub(a, craft_local_to_world(c, v2f(c->parts[pod2].x, c->parts[pod2].y))));
    }
    CHECK_MSG(d2 < 3.0 && d1 > 6.0, "astronaut %.1f m from pod2, %.1f m from pod1", d2, d1);
    CHECK(w.crafts[ci].crew == 1);
    // back in, then a stale index (not a pod) falls back to the first pod
    world_set_active(&w, ci);
    w.crafts[ci].crew = 2;
    w.crafts[ast].alive = 0;
    ast = world_eva_pod(&w, t1);
    CHECK(ast >= 0);
    if (ast < 0) return;
    {
        const Craft *c = &w.crafts[ci];
        Vec2d a = w.crafts[ast].pos;
        d1 = v2d_len(v2d_sub(a, craft_local_to_world(c, v2f(c->parts[pod1].x, c->parts[pod1].y))));
    }
    CHECK_MSG(d1 < 3.0, "fallback pod: astronaut %.1f m from pod1", d1);
}

// Nobody flies it any more: no control input may stay on (RCS push included).
TEST(world_release_controls_lets_go_of_everything) {
    static World w;
    world_init(&w);
    w.active = 0;
    Craft *c = &w.crafts[0];
    c->alive = 1;
    c->rcsX = 1.0f; c->rcsY = -1.0f; c->rotInput = 0.5f; c->evaWalkDir = 1; c->evaClimb = 1.0f;
    world_release_controls(&w);
    CHECK(c->rcsX == 0.0f && c->rcsY == 0.0f && c->rotInput == 0.0f && c->evaWalkDir == 0 && c->evaClimb == 0.0f);
}

TEST(world_init_gives_each_world_its_own_number) {
    static World a, b;
    world_init(&a);
    world_init(&b);
    CHECK(a.serial != b.serial && a.serial > 0);
}
