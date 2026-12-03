// test_dock_fuel.c - moving fuel over a docked join (GAME-4): only when asked, the right way, no
// kilogram made or lost, stops by itself, and the two ships keep what they got after the undock.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/resources.h"

static World w;

static void ship(Craft *bp, int tank) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
}

// Ship A (active, 1x2 tank) docked with B (1x4 tank, station) in orbit. Fuel as fractions.
static int docked(double fa, double fb) {
    Craft bp, cb;
    Vec2f ta, na, tb, nb;
    Vec2d axis;
    int ia, ib, pa, pb;
    double R = g_bodies[BODY_EARTH].radius + 200000.0;
    ship(&bp, P_TANK_1x2);
    ia = tf_spawn(&w, &bp);
    ship(&bp, P_TANK_1x4);
    blueprint_spawn(&bp, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    tf_place(&w, ia, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    tf_place(&w, ib, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    pa = tf_find(&w.crafts[ia], P_DOCK_1);
    pb = tf_find(&w.crafts[ib], P_DOCK_1);
    if (!dock_face(&w.crafts[ia], pa, &ta, &na) || !dock_face(&w.crafts[ib], pb, &tb, &nb)) return -1;
    axis = v2d_rot(v2d(0.0, 1.0), w.crafts[ia].rot);
    w.crafts[ib].rot = w.crafts[ia].rot + SKY_PI;
    w.crafts[ib].pos = v2d_add(w.crafts[ia].pos, v2d_scale(axis, 12.0));
    strcpy(w.crafts[ia].name, "VISITOR");
    strcpy(w.crafts[ib].name, "STATION");
    w.crafts[ia].parts[tf_find(&w.crafts[ia], P_TANK_1x2)].fuel *= (float)fa;
    w.crafts[ib].parts[tf_find(&w.crafts[ib], P_TANK_1x4)].fuel *= (float)fb;
    craft_recompute(&w.crafts[ia]);
    craft_recompute(&w.crafts[ib]);
    if (!dock_merge(&w, ia, pa, ib, pb)) return -1;
    w.active = ia;
    return ia;
}

static double tank(const Craft *c, int def) {
    int i = tf_find(c, def);
    return i < 0 ? -1.0 : (double)c->parts[i].fuel;
}

TEST(dock_fuel_nothing_moves_by_itself) {
    int ia = docked(0.2, 1.0);
    double a, b;
    CHECK(ia >= 0);
    a = tank(&w.crafts[ia], P_TANK_1x2);
    b = tank(&w.crafts[ia], P_TANK_1x4);
    CHECK(dock_fuel_sides(&w.crafts[ia], NULL) && w.crafts[ia].fuelMove == FMOVE_OFF);
    tf_run(&w, 10.0);
    CHECK(tank(&w.crafts[ia], P_TANK_1x2) == a && tank(&w.crafts[ia], P_TANK_1x4) == b);
}

// IN fills the visitor from the station at 150 kg/s; OUT goes the other way; the sum stays.
TEST(dock_fuel_direction_rate_and_total) {
    int dir;
    for (dir = -1; dir <= 1; dir += 2) {
        int ia = docked(0.3, 0.4);
        Craft *c = &w.crafts[ia];
        double a0 = tank(c, P_TANK_1x2), b0 = tank(c, P_TANK_1x4), m0 = (double)c->mass, a1, b1;
        c->fuelMove = dir;
        tf_run(&w, 1.0);
        a1 = tank(c, P_TANK_1x2);
        b1 = tank(c, P_TANK_1x4);
        CHECK_MSG(fabs((a1 - a0) * dir - 150.0) < 3.0, "dir %d moved %g", dir, a1 - a0);
        CHECK_MSG(fabs(a1 + b1 - a0 - b0) < 0.01, "sum off by %g", a1 + b1 - a0 - b0);
        CHECK(c->fuelMove == dir && fabs((double)c->mass - m0) < 0.5);
    }
}

// Balance point: the mass really moves along the ship.
TEST(dock_fuel_moves_the_centre_of_mass) {
    int ia = docked(0.1, 1.0);
    Craft *c = &w.crafts[ia];
    float y0 = c->com.y;   // the station is docked on top of the visitor
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 3.0);
    CHECK_MSG(c->com.y < y0 - 0.01f, "com %g -> %g", (double)y0, (double)c->com.y);
}

TEST(dock_fuel_stops_full_and_stops_empty) {
    int ia = docked(0.5, 1.0);
    Craft *c = &w.crafts[ia];
    double cap = (double)g_parts[P_TANK_1x2].fuelMax, sum = tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4);
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 60.0);
    CHECK(c->fuelMove == FMOVE_OFF);
    CHECK_MSG(fabs(tank(c, P_TANK_1x2) - cap) < 0.05, "%g of %g", tank(c, P_TANK_1x2), cap);
    CHECK(fabs(tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4) - sum) < 0.05);
    ia = docked(0.5, 0.0);
    c = &w.crafts[ia];
    sum = tank(c, P_TANK_1x2);
    c->fuelMove = FMOVE_OUT;
    tf_run(&w, 60.0);
    CHECK(c->fuelMove == FMOVE_OFF && tank(c, P_TANK_1x2) < 0.05);
    CHECK(fabs(tank(c, P_TANK_1x4) - sum) < 0.05);
}

TEST(dock_fuel_after_undock_each_keeps_its_own) {
    int ia = docked(0.2, 1.0), other;
    Craft *c = &w.crafts[ia];
    double a, b;
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 2.0);
    a = tank(c, P_TANK_1x2);
    b = tank(c, P_TANK_1x4);
    other = world_undock(&w, ia, -1);
    CHECK(other >= 0 && w.crafts[ia].fuelMove == FMOVE_OFF && w.crafts[other].fuelMove == FMOVE_OFF);
    CHECK(strcmp(w.crafts[other].name, "STATION") == 0);
    tf_run(&w, 2.0);
    CHECK(tank(&w.crafts[ia], P_TANK_1x2) == a && tank(&w.crafts[other], P_TANK_1x4) == b);
    CHECK(a > 0.2 * (double)g_parts[P_TANK_1x2].fuelMax + 250.0);
    CHECK(!dock_fuel_sides(&w.crafts[ia], NULL));
    w.crafts[ia].fuelMove = FMOVE_IN;   // a new joint never starts moving fuel by itself
    CHECK(dock_merge(&w, ia, tf_find(&w.crafts[ia], P_DOCK_1), other, tf_find(&w.crafts[other], P_DOCK_1)) && w.crafts[ia].fuelMove == FMOVE_OFF);
}

// On rails (long time warp) and left behind: goes on, ends full, nothing lost.
TEST(dock_fuel_goes_on_in_big_steps) {
    int ia = docked(0.2, 1.0), k;
    Craft *c = &w.crafts[ia];
    double sum = tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4);
    c->fuelMove = FMOVE_IN;
    for (k = 0; k < 40; k++) res_idle_step(&w, ia, 7.0);
    CHECK(c->fuelMove == FMOVE_OFF);
    CHECK(fabs(tank(c, P_TANK_1x2) - (double)g_parts[P_TANK_1x2].fuelMax) < 0.05);
    CHECK(fabs(tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4) - sum) < 0.05);
}

// Tiny steps with odd numbers for a long time: rounding does not make or lose fuel.
TEST(dock_fuel_rounding_never_adds_up) {
    int ia = docked(0.37, 0.91), k;
    Craft *c = &w.crafts[ia];
    double sum = tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4), worst = 0.0;
    for (k = 0; k < 20000; k++) {
        double s;
        if (c->fuelMove == FMOVE_OFF) c->fuelMove = k & 64 ? FMOVE_OUT : FMOVE_IN;
        dock_fuel_step(c, 0.00137, 0);
        s = fabs(tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4) - sum);
        if (s > worst) worst = s;
    }
    CHECK_MSG(worst < 0.01, "worst %g", worst);
}

// Multiplayer ride: docking tags the parts of BOTH ships with who brought them. The parts another player
// brought never give, but may be given to; what I brought myself gives.
TEST(dock_fuel_other_players_parts_never_give) {
    int ia = docked(0.5, 0.5), i, side[CRAFT_MAX_PARTS];
    Craft *c = &w.crafts[ia];
    double a = tank(c, P_TANK_1x2), b;
    w.net.player = 1;
    dock_fuel_sides(c, side);
    for (i = 0; i < c->nparts; i++) c->parts[i].owner = (uint8_t)side[i];   // side 1 is mine, side 2 is player 2's
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 1.0);
    CHECK(c->fuelMove == FMOVE_OFF && tank(c, P_TANK_1x2) == a);
    c->fuelMove = FMOVE_OUT;
    tf_run(&w, 1.0);
    CHECK(tank(c, P_TANK_1x2) < a - 140.0);
    // player 2 has the stick now (HAND OVER): the other way round
    w.net.player = 2;
    a = tank(c, P_TANK_1x2);
    b = tank(c, P_TANK_1x4);
    c->fuelMove = FMOVE_OUT;
    tf_run(&w, 1.0);
    CHECK(c->fuelMove == FMOVE_OFF && tank(c, P_TANK_1x2) == a);
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 1.0);
    CHECK(tank(c, P_TANK_1x4) < b - 100.0);
    w.net.player = 0;
}

// Mono, gas and solid fuel stay where they are.
TEST(dock_fuel_only_liquid_tanks) {
    int ia = docked(0.2, 1.0), i, other = 0;
    Craft *c = &w.crafts[ia];
    float before[CRAFT_MAX_PARTS];
    ResTotals r0, r1;
    res_totals(c, &r0);
    for (i = 0; i < c->nparts; i++) before[i] = c->parts[i].fuel;
    c->fuelMove = FMOVE_IN;
    tf_run(&w, 1.0);
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].def != P_POD1 && c->parts[i].def != P_TANK_1x2 && c->parts[i].def != P_TANK_1x4 && c->parts[i].fuel != before[i]) other++;
    res_totals(c, &r1);
    CHECK(other == 0 && r1.mono == r0.mono && r1.gas == r0.gas && fabs((double)(r1.fuel - r0.fuel)) < 0.01);
}
