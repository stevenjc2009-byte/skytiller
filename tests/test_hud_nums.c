// test_hud_nums.c - the numbers behind the newer flight screen readouts (game/hud_nums.c):
// up / down speed, thrust to weight, delta-v left and the burn countdown.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "game/hud_nums.c"
#include "sim/staging.h"

TEST(hudnums_vertical_speed_says_which_way) {
    char b[24];
    CHECK(hudn_vert(12.4, b, sizeof b) == 1);
    CHECK_MSG(strcmp(b, "12 M/S") == 0, "got '%s'", b);
    CHECK(hudn_vert(-12.4, b, sizeof b) == -1);
    CHECK_MSG(strcmp(b, "12 M/S") == 0, "got '%s'", b);
    CHECK(hudn_vert(-3.26, b, sizeof b) == -1);
    CHECK_MSG(strcmp(b, "3.3 M/S") == 0, "got '%s'", b);
    CHECK(hudn_vert(0.3, b, sizeof b) == 0 && b[0] == 0);
    CHECK(hudn_vert(-0.3, b, sizeof b) == 0 && b[0] == 0);
    CHECK(hudn_vert((double)NAN, b, sizeof b) == 0 && b[0] == 0);
}

// Pod, 2x2 tank and one engine on the ground of body; the engine lit or not.
static Craft *rocket(World *w, int body, int engine, int lit) {
    static Craft bp;
    Craft *c;
    int p, i, ci;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    p = blueprint_attach(&bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, engine, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, body, 0.0, 5.0, 1, 0.0, 0.0);
    c = &w->crafts[ci];
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_ENGINE && lit) c->parts[i].state |= PS_ACTIVE;
    craft_recompute(c);
    return c;
}

static double ground_g(const World *w, const Craft *c) {
    double R = v2d_len(v2d_sub(c->pos, body_pos(c->soi, w->time)));
    return g_bodies[c->soi].gm / (R * R);
}

TEST(hudnums_thrust_to_weight) {
    static World w;
    const PartDef *e = &g_parts[P_ENG_LUMEN];
    Craft *c = rocket(&w, BODY_MOON, P_ENG_LUMEN, 1);
    double moon = hudn_twr(&w, c), want = (double)e->thrust / ((double)c->mass * ground_g(&w, c)), earth, wantE;
    CHECK_NEAR(moon, want, want * 1e-6);
    c = rocket(&w, BODY_EARTH, P_ENG_LUMEN, 1);   // thicker air and more gravity: much less
    earth = hudn_twr(&w, c);
    wantE = (double)e->thrust / ((double)c->mass * ground_g(&w, c)) * (double)e->ispSl / (double)e->ispVac;
    CHECK_NEAR(earth, wantE, wantE * 0.02);
    CHECK_MSG(earth < moon / 4.0, "earth %f moon %f", earth, moon);
    c = rocket(&w, BODY_MOON, P_ENG_LUMEN, 0);
    CHECK(hudn_twr(&w, c) == -1.0);
    c = rocket(&w, BODY_MOON, P_ENG_LUMEN, 1);
    for (int i = 0; i < c->nparts; i++) c->parts[i].fuel = 0.0f;
    CHECK(hudn_twr(&w, c) == -1.0);
}

TEST(hudnums_delta_v_left) {
    static World w;
    const PartDef *e = &g_parts[P_ENG_LUMEN];
    Craft *c = rocket(&w, BODY_MOON, P_ENG_LUMEN, 1);
    double fuel = 0.0, full, want, half;
    int i, t = -1;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_TANK) { fuel += (double)c->parts[i].fuel; t = i; }
    CHECK(fuel > 0.0 && t >= 0);
    full = hudn_dv(c);
    want = (double)e->ispVac * 9.80665 * log((double)c->mass / ((double)c->mass - fuel));   // rocket equation
    CHECK_MSG(fabs(full - want) < want * 0.02, "dv %f, rocket equation %f", full, want);
    CHECK(hudn_dv(rocket(&w, BODY_MOON, P_ENG_LUMEN, 0)) > 0.0);   // lit or not: it is what is in the tanks
    c = rocket(&w, BODY_MOON, P_ENG_LUMEN, 1);
    c->parts[t].fuel *= 0.5f;
    craft_recompute(c);
    half = hudn_dv(c);
    CHECK_MSG(half > 0.0 && half < full * 0.7, "half tank %f of %f", half, full);
    CHECK(hudn_dv(rocket(&w, BODY_EARTH, P_JET_S, 1)) == -1.0);   // jets only: no number
}

TEST(hudnums_twr_dv_texts) {
    char b[24];
    hudn_twr_text(1.523, b, sizeof b);
    CHECK_MSG(strcmp(b, "TWR 1.52") == 0, "got '%s'", b);
    hudn_twr_text(12.6, b, sizeof b);
    CHECK_MSG(strcmp(b, "TWR 13") == 0, "got '%s'", b);
    hudn_twr_text(-1.0, b, sizeof b);
    CHECK_MSG(strcmp(b, "TWR ---") == 0, "got '%s'", b);
    hudn_dv_text(3400.4, b, sizeof b);
    CHECK_MSG(strcmp(b, "DV 3400 M/S") == 0, "got '%s'", b);
    hudn_dv_text(-1.0, b, sizeof b);
    CHECK_MSG(strcmp(b, "DV ---") == 0, "got '%s'", b);
}

TEST(hudnums_burn_countdown) {
    char b[32];
    // node 100 s ahead, 10 s of burning: light the engine in 95 s (half before the node)
    CHECK_NEAR(hudn_burn_wait(1100.0, 10.0, 1000.0), 95.0, 1e-9);
    CHECK_NEAR(hudn_burn_wait(1100.0, (double)INFINITY, 1000.0), 100.0, 1e-9);
    CHECK(hudn_burn_wait(1000.0, 10.0, 1000.0) < 0.0);
    hudn_burn_text(65.0, 50.0, b, sizeof b);
    CHECK_MSG(strcmp(b, "BURN IN 1M 05S") == 0, "got '%s'", b);
    hudn_burn_text(7260.0, 50.0, b, sizeof b);
    CHECK_MSG(strcmp(b, "BURN IN 2H 01M") == 0, "got '%s'", b);
    hudn_burn_text(0.0, 123.4, b, sizeof b);
    CHECK_MSG(strcmp(b, "BURN NOW 123 M/S") == 0, "got '%s'", b);
    hudn_burn_text(-5.0, 4.25, b, sizeof b);
    CHECK_MSG(strcmp(b, "BURN NOW 4.2 M/S") == 0, "got '%s'", b);
}
