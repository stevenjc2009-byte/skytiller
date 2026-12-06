// test_death_why.c - the line under CRAFT DESTROYED (game/death_why.c) from real simulated losses:
// a hard fall on dry ground and into the sea, burning up, flying into another craft, sinking into
// a gas giant; and nothing stale from a break the craft survived.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "game/death_why.c"
#include "sim/staging.h"
#include "sim/terrain.h"

static void probe_bp(Craft *bp) {
    int p;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Steps until craft ci (the one flown) is gone, noting every step as flight.c does. 1 = gone.
static int until_lost(World *w, int ci, double maxT) {
    double t;
    for (t = 0.0; t < maxT; t += TF_DT) {
        world_step(w, TF_DT);
        death_why_note(w);
        w->nevents = 0;
        if (!w->crafts[ci].alive || w->crafts[ci].destroyedFlag) {
            int k;
            for (k = 0; k < 60; k++) { world_step(w, TF_DT); death_why_note(w); w->nevents = 0; }
            return 1;
        }
    }
    return 0;
}

static int drop(World *w, int body, double ang, double alt, double vr) {
    static Craft bp;
    int ci;
    probe_bp(&bp);
    ci = tf_spawn(w, &bp);
    w->time = 1000.0;
    tf_place(w, ci, body, ang, alt, 1, vr, 0.0);
    w->active = ci;
    return ci;
}

static void expect(const char *start) {
    char b[48];
    int got = death_why_line(b, sizeof b);
    CHECK_MSG(got == 1 && strncmp(b, start, strlen(start)) == 0, "wanted '%s...', got '%s'", start, b);
}

static int speed_of(void) {
    char b[48];
    const char *p;
    death_why_line(b, sizeof b);
    p = strstr(b, " AT ");
    return p ? atoi(p + 4) : -1;
}

TEST(deathwhy_hard_ground_hit_with_speed) {
    static World w;
    int ci = drop(&w, BODY_MOON, 1.0, 5.0, -60.0);
    CHECK(until_lost(&w, ci, 20.0));
    expect("HIT GROUND AT ");
    CHECK_MSG(speed_of() >= 58 && speed_of() <= 64, "speed %d", speed_of());
    ci = drop(&w, BODY_MOON, 1.0, 5.0, -150.0);
    CHECK(until_lost(&w, ci, 20.0));
    CHECK_MSG(speed_of() >= 146 && speed_of() <= 156, "speed %d", speed_of());
}

static double sea_spot(void) {
    double a, sea = terrain_sea_level(BODY_EARTH);
    for (a = 0.0; a < 6.28; a += 0.001)
        if (sea - terrain_height(BODY_EARTH, a) > 20.0) return a;
    return -1.0;
}

TEST(deathwhy_hard_water_hit) {
    static World w;
    double a = sea_spot(), sea = terrain_sea_level(BODY_EARTH);
    int ci;
    CHECK(a >= 0.0);
    ci = drop(&w, BODY_EARTH, a, sea - terrain_height(BODY_EARTH, a) + 8.0, -80.0);
    CHECK(until_lost(&w, ci, 30.0));
    expect("HIT WATER AT ");
    CHECK_MSG(speed_of() > 40 && speed_of() < 90, "speed %d", speed_of());
}

TEST(deathwhy_burn_up) {
    static World w;
    int ci = drop(&w, BODY_EARTH, 1.0, 100.0, 0.0), i;
    for (i = 0; i < w.crafts[ci].nparts; i++) w.crafts[ci].parts[i].temp = 20000.0f;
    CHECK(until_lost(&w, ci, 5.0));
    expect("OVERHEATED");
}

TEST(deathwhy_gas_giant) {
    static World w;
    int ci = drop(&w, BODY_JUPITER, 1.0, 50.0, -400.0);
    CHECK(until_lost(&w, ci, 60.0));
    char b[48];
    death_why_line(b, sizeof b);
    CHECK_MSG(strcmp(b, "SANK INTO JUPITER") == 0, "got '%s'", b);
}

TEST(deathwhy_another_craft) {
    static World w;
    static Craft bp;
    int a, b;
    Vec2d off;
    probe_bp(&bp);
    a = tf_spawn(&w, &bp);
    b = world_add_craft(&w, &w.crafts[a]);
    CHECK(a != b && b >= 0);
    w.time = 1000.0;
    tf_place(&w, a, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 2000.0);
    tf_place(&w, b, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 2000.0);
    off = v2d_norm(v2d_sub(w.crafts[a].pos, body_pos(BODY_EARTH, w.time)));
    w.crafts[b].pos = v2d_add(w.crafts[a].pos, v2d_scale(off, 20.0));
    w.crafts[b].vel = v2d_sub(w.crafts[a].vel, v2d_scale(off, 200.0));
    w.active = a;
    CHECK(until_lost(&w, a, 10.0));
    expect("HIT ANOTHER CRAFT");
}

TEST(deathwhy_forgets_a_break_it_survived_and_a_new_world) {
    static World w;
    char b[48];
    int ci = drop(&w, BODY_MOON, 1.0, 5.0, -60.0);
    CHECK(until_lost(&w, ci, 20.0));
    CHECK(death_why_line(b, sizeof b) == 1);
    ci = drop(&w, BODY_MOON, 1.0, 200.0, 0.0);   // tf_spawn starts a world over (revert)
    death_why_note(&w);
    CHECK_MSG(death_why_line(b, sizeof b) == 0 && b[0] == 0, "stale '%s'", b);
    // a part burns off, the craft flies on past WHY_KEEP: later losses must not be blamed on it
    w.events[0].type = EV_BURNUP;
    w.events[0].craft = ci;
    w.nevents = 1;
    death_why_note(&w);
    CHECK(death_why_line(b, sizeof b) == 1);
    w.nevents = 0;
    w.time += WHY_KEEP - 1.0;
    death_why_note(&w);
    CHECK(death_why_line(b, sizeof b) == 1);
    w.time += 2.0;
    death_why_note(&w);
    CHECK(death_why_line(b, sizeof b) == 0);
}

// Under physics warp several ticks pass before the events are read: still the ground, not "another craft".
TEST(deathwhy_ground_hit_under_physics_warp) {
    static World w;
    double alt;
    for (alt = 5.0; alt < 9.0; alt += 0.37) {   // the hit lands on different ticks of the warped step
        int ci = drop(&w, BODY_MOON, 1.0, alt, -60.0);
        w.warpIndex = WORLD_PHYS_WARP_MAX;
        CHECK(until_lost(&w, ci, 20.0));
        CHECK(w.warpIndex <= WORLD_PHYS_WARP_MAX);
        expect("HIT GROUND AT ");
    }
}

// ASK-A5: Titan takes the pod of a bare capsule below every part's crash limit - still the ground.
TEST(deathwhy_titan_capsule_without_a_chute) {
    static World w;
    static Craft bp;
    int p, ci, k, saw = 0;
    char b[48] = "";
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    CHECK(blueprint_attach(&bp, P_HEATSHIELD_1, p, ATT_BOTTOM, 0.0f, 0) >= 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    w.time = 1000.0;
    tf_place(&w, ci, BODY_TITAN, 0.4, 3.0, 1, -4.0, 0.0);
    w.active = ci;
    for (k = 0; k < 600; k++) {
        int e;
        world_step(&w, TF_DT);
        for (e = 0; e < w.nevents; e++)
            if (w.events[e].type == EV_EXPLODE && w.events[e].craft == ci) saw = 1;
        death_why_note(&w);
        w.nevents = 0;
        if (saw) break;
    }
    CHECK_MSG(saw, "the pod did not break");
    CHECK(death_why_line(b, sizeof b) == 1);
    expect("HIT GROUND AT ");
    CHECK_MSG(speed_of() >= 3 && speed_of() <= 6, "speed %d", speed_of());
}
