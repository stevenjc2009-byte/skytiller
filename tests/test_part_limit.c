// test_part_limit.c - a craft at the part limit (CRAFT_MAX_PARTS, raised 64 -> 120 on 2026-12-02):
// it builds, stages, splits into debris, saves and loads (design text and world save), and what a
// physics step costs at the limit against 64 parts.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/physics.h"
#include "sim/staging.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/game/demo.h"

// demo_big_rocket (game/demo.c, linked through test_flight_hud.c), autostaged.
static int big_rocket(Craft *bp, int want) {
    int n = demo_big_rocket(bp, want);
    blueprint_autostage(bp);
    return n;
}

static int alive_parts(const World *w) {
    int i, j, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        for (j = 0; j < c->nparts; j++) n += !(c->parts[j].state & PS_DESTROYED);
    }
    return n;
}

TEST(part_limit_max_rocket_builds) {
    static Craft bp;
    char msg[64];
    int i, mx;
    CHECK(CRAFT_MAX_PARTS >= 100 && CRAFT_MAX_PARTS <= 120);   // int8_t parent / stage (craft.h)
    CHECK(big_rocket(&bp, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    CHECK(blueprint_attach(&bp, P_BATT_1, 0, ATT_SIDE_R, 0.0f, 0) < 0);   // full
    CHECK(bp.nparts == CRAFT_MAX_PARTS);
    CHECK_MSG(blueprint_validate(&bp, msg, sizeof msg), "not launchable: %s", msg);
    mx = craft_max_stage(&bp);
    CHECK(mx >= 10 && mx < CRAFT_MAX_PARTS);
    for (i = 0; i < bp.nparts; i++) {
        CHECK(bp.parts[i].parent >= -1 && bp.parts[i].parent < i);
        CHECK(bp.parts[i].stage >= -1 && bp.parts[i].stage <= mx);
    }
    // The last part keeps its parent (an int8_t index above 64 survives).
    CHECK(bp.parts[CRAFT_MAX_PARTS - 1].parent == CRAFT_MAX_PARTS - 2);
}

// Every stage fired in turn: decoupled stages and boosters become their own crafts and no part
// is lost while the world has room (a full world evicts old debris, as before), and the pod
// keeps flying.
TEST(part_limit_max_rocket_stages_and_splits) {
    static World w;
    static Craft bp;
    int ci, s, mx, crafts = 0, i, checked = 0;
    CHECK(big_rocket(&bp, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    mx = craft_max_stage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 400000.0, 0, 0.0, 2300.0);
    CHECK(alive_parts(&w) == CRAFT_MAX_PARTS);
    for (s = 0; s <= mx; s++) {
        int room = WORLD_MAX_CRAFTS - 3;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) room -= w.crafts[i].alive;
        world_stage(&w);
        tf_run(&w, 0.25);
        if (room > 0) {
            checked = s + 1;
            CHECK_MSG(alive_parts(&w) == CRAFT_MAX_PARTS, "stage %d: %d parts", s, alive_parts(&w));
        }
    }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) crafts += w.crafts[i].alive;
    CHECK(checked >= 10);
    printf("  %d parts, %d stages -> %d crafts (no part lost over the first %d stages)\n",
           CRAFT_MAX_PARTS, mx + 1, crafts, checked);
    CHECK(crafts >= 12);
    CHECK(w.crafts[w.active].alive && w.crafts[w.active].kind == CRAFT_ROCKET);
    CHECK(tf_find(&w.crafts[w.active], P_POD1) >= 0);
}

TEST(part_limit_max_design_text_roundtrip) {
    static Craft a, b;
    const char *path = "build-host/test_part_limit_design.txt";
    int i, same = 1;
    CHECK(big_rocket(&a, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    CHECK(blueprint_save(&a, path) == 0);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK(b.nparts == CRAFT_MAX_PARTS);
    for (i = 0; i < a.nparts; i++)
        same &= a.parts[i].def == b.parts[i].def && a.parts[i].parent == b.parts[i].parent &&
                a.parts[i].stage == b.parts[i].stage && a.parts[i].attach == b.parts[i].attach;
    CHECK(same);
    remove(path);
}

TEST(part_limit_max_world_save_roundtrip) {
    static World w, w2;
    static Craft bp, bp2;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    int ci, i, same = 1;
    CHECK(big_rocket(&bp, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 400000.0, 0, 0.0, 2300.0);
    world_stage(&w);          // one booster pair off: the world holds a max craft and debris
    tf_run(&w, 0.25);
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(buf && wsfmt_encode(&w, &bp, "BIG ONE", buf, n) == n);
    CHECK(buf && wsfmt_decode(buf, n, &w2, &bp2, name) == WSF_OK);
    CHECK(bp2.nparts == CRAFT_MAX_PARTS && w2.active == w.active);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        same &= w2.crafts[i].alive == w.crafts[i].alive && w2.crafts[i].nparts == w.crafts[i].nparts;
        if (w.crafts[i].alive && w.crafts[i].nparts > 0)
            same &= w2.crafts[i].parts[w.crafts[i].nparts - 1].parent ==
                    w.crafts[i].parts[w.crafts[i].nparts - 1].parent;
    }
    CHECK(same);
    CHECK(alive_parts(&w2) == alive_parts(&w));
    free(buf);
}

// Physics step cost: the max rocket against a 64-part one, all first-stage engines burning in
// the lower atmosphere (aero sort, engines, resources, collide). Host us/step; the Old 3DS ratio
// is measured in the emulator (tools/emu/part_limit.txt).
static double step_us(int parts, int *got) {
    static World w;
    static Craft bp;
    int ci, i, n = 6000;
    clock_t t0;
    *got = big_rocket(&bp, parts);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 5000.0, 1, 200.0, 30.0);
    w.crafts[ci].rot += 0.1;
    world_stage(&w);
    w.crafts[ci].throttle = 1.0f;
    w.crafts[ci].sas = 1;
    t0 = clock();
    for (i = 0; i < n; i++) {
        physics_step(&w, ci, w.time, TF_DT);
        w.time += TF_DT;
        w.nevents = 0;
    }
    return (double)(clock() - t0) * 1e6 / CLOCKS_PER_SEC / n;
}

TEST(part_limit_physics_step_timing) {
    int n64, nmax;
    double u64 = step_us(64, &n64), umax = step_us(CRAFT_MAX_PARTS, &nmax);
    printf("  physics_step: %d parts %.2f us, %d parts %.2f us (x%.2f)\n", n64, u64, nmax, umax,
           u64 > 0.0 ? umax / u64 : 0.0);
    CHECK(n64 == 64 && nmax == CRAFT_MAX_PARTS);
    CHECK_MSG(umax < 80.0, "physics_step %.2f us at %d parts (target < 80)", umax, nmax);
}
