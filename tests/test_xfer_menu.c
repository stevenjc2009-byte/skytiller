// test_xfer_menu.c - the TRANSFER FUEL submenu (sim/dock_xfer.c): which way each button moves fuel,
// that the buttons fit the bottom screen without overlapping, that the menu exists only while docked,
// that tapping the running way again stops it, and that no kilogram is made or lost on the way.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/dock_xfer.h"

static World w;

static void ship(Craft *bp, int tank) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
}

// Ship A (active, holds part 0, 1x2 tank) docked to B (1x4 tank). Fuel as fractions of the tanks.
// *single (optional) = A's index before the dock, for the "not docked" checks.
static int docked(double fa, double fb, int dock) {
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
    w.crafts[ia].parts[tf_find(&w.crafts[ia], P_TANK_1x2)].fuel *= (float)fa;
    w.crafts[ib].parts[tf_find(&w.crafts[ib], P_TANK_1x4)].fuel *= (float)fb;
    craft_recompute(&w.crafts[ia]);
    craft_recompute(&w.crafts[ib]);
    if (dock && !dock_merge(&w, ia, pa, ib, pb)) return -1;
    w.active = ia;
    return ia;
}

static double tank(const Craft *c, int def) {
    int i = tf_find(c, def);
    return i < 0 ? -1.0 : (double)c->parts[i].fuel;
}

// CURRENT -> DOCKED takes fuel out of the part-0 ship's tank and puts it in the other one; DOCKED -> CURRENT
// the reverse. The sum stays.
TEST(xfer_menu_direction_mapping_and_total) {
    int ia = docked(0.5, 0.5, 1);
    Craft *c = &w.crafts[ia];
    const char *why;
    double a0 = tank(c, P_TANK_1x2), b0 = tank(c, P_TANK_1x4), a1, b1;
    CHECK(ia >= 0 && dock_xfer_available(c));
    CHECK(dock_xfer_press(c, XFER_BTN_OUT, 0, &why) == 0 && why == NULL && c->fuelMove == FMOVE_OUT);
    tf_run(&w, 1.0);
    a1 = tank(c, P_TANK_1x2);
    b1 = tank(c, P_TANK_1x4);
    CHECK_MSG(a1 < a0 - 140.0 && b1 > b0 + 140.0, "OUT: this %g -> %g, docked %g -> %g", a0, a1, b0, b1);
    CHECK_MSG(fabs(a1 + b1 - a0 - b0) < 0.01, "sum off by %g", a1 + b1 - a0 - b0);
    dock_xfer_press(c, XFER_BTN_STOP, 0, &why);
    CHECK(c->fuelMove == FMOVE_OFF);
    a0 = a1;
    b0 = b1;
    dock_xfer_press(c, XFER_BTN_IN, 0, &why);
    CHECK(c->fuelMove == FMOVE_IN);
    tf_run(&w, 1.0);
    a1 = tank(c, P_TANK_1x2);
    b1 = tank(c, P_TANK_1x4);
    CHECK_MSG(a1 > a0 + 140.0 && b1 < b0 - 140.0, "IN: this %g -> %g, docked %g -> %g", a0, a1, b0, b1);
    CHECK_MSG(fabs(a1 + b1 - a0 - b0) < 0.01, "sum off by %g", a1 + b1 - a0 - b0);
}

TEST(xfer_menu_buttons_fit_the_screen_and_do_not_overlap) {
    int i, j;
    for (i = 0; i < XFER_BTN_N; i++) {
        XferRect a = dock_xfer_rect(i);
        // inside the SYSTEMS area (x 94.., y 136..236) of the 320 x 240 bottom screen, big enough to hit
        CHECK_MSG(a.x >= 94.0f && a.y >= 136.0f && a.x + a.w <= 320.0f && a.y + a.h <= 240.0f, "button %d off screen", i);
        CHECK_MSG(a.w >= 24.0f && a.h >= 24.0f, "button %d too small %gx%g", i, (double)a.w, (double)a.h);
        CHECK(dock_xfer_hit(a.x + a.w * 0.5f, a.y + a.h * 0.5f) == i);
        for (j = i + 1; j < XFER_BTN_N; j++) {
            XferRect b = dock_xfer_rect(j);
            int apart = a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
            CHECK_MSG(apart, "buttons %d and %d overlap", i, j);
        }
    }
    CHECK(dock_xfer_hit(10.0f, 10.0f) == -1 && dock_xfer_hit(100.0f, 140.0f) == -1);
}

TEST(xfer_menu_hidden_when_not_docked) {
    int ia = docked(0.5, 0.5, 0), other;
    Craft *c = &w.crafts[ia];
    const char *why;
    CHECK(ia >= 0 && !dock_xfer_available(c) && !dock_xfer_available(NULL));
    CHECK(dock_fuel_why_not(c, FMOVE_OUT, 0) != NULL);
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);
    CHECK_MSG(c->fuelMove == FMOVE_OFF && why && strcmp(why, "NOT DOCKED") == 0, "refused: %s", why ? why : "(none)");
    ia = docked(0.5, 0.5, 1);
    c = &w.crafts[ia];
    CHECK(dock_xfer_available(c));
    other = world_undock(&w, ia, -1);
    CHECK(other >= 0 && !dock_xfer_available(&w.crafts[ia]) && !dock_xfer_available(&w.crafts[other]));
}

TEST(xfer_menu_tap_active_again_stops) {
    int ia = docked(0.5, 0.5, 1);
    Craft *c = &w.crafts[ia];
    const char *why;
    double a;
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);
    CHECK(c->fuelMove == FMOVE_OUT);
    tf_run(&w, 0.5);
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);   // the running way again
    CHECK(c->fuelMove == FMOVE_OFF && why == NULL);
    a = tank(c, P_TANK_1x2);
    tf_run(&w, 1.0);
    CHECK(tank(c, P_TANK_1x2) == a);              // really stopped
    dock_xfer_press(c, XFER_BTN_IN, 0, &why);
    CHECK(c->fuelMove == FMOVE_IN);
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);   // the other way switches over, not stops
    CHECK(c->fuelMove == FMOVE_OUT);
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);
    CHECK(c->fuelMove == FMOVE_OFF);
    dock_xfer_press(c, XFER_BTN_IN, 0, &why);
    CHECK(dock_xfer_press(c, XFER_BTN_BACK, 0, &why) == 1 && c->fuelMove == FMOVE_IN);   // BACK leaves a move running
    CHECK(dock_xfer_press(c, XFER_BTN_STOP, 0, &why) == 0 && c->fuelMove == FMOVE_OFF);
}

TEST(xfer_menu_refusals_and_words) {
    int ia = docked(0.0, 1.0, 1), i;
    Craft *c = &w.crafts[ia];
    const char *why;
    char buf[40], hdr[40];
    int lit, refused, side[CRAFT_MAX_PARTS];
    // this ship's tank is empty: CURRENT -> DOCKED has nothing to give
    dock_xfer_status(c, XFER_BTN_OUT, 0, buf, (int)sizeof buf, &lit, &refused);
    CHECK_MSG(refused && !lit && strcmp(buf, "NO FUEL TO MOVE") == 0, "'%s'", buf);
    dock_xfer_press(c, XFER_BTN_OUT, 0, &why);
    CHECK(c->fuelMove == FMOVE_OFF && why != NULL);
    dock_xfer_status(c, XFER_BTN_IN, 0, buf, (int)sizeof buf, &lit, &refused);
    CHECK_MSG(!refused && !lit && strcmp(buf, "READY  SOURCE 100%") == 0, "'%s'", buf);
    dock_xfer_header(c, hdr, (int)sizeof hdr);
    CHECK_MSG(strcmp(hdr, "THIS 0%  DOCKED 100%") == 0, "'%s'", hdr);
    dock_xfer_press(c, XFER_BTN_IN, 0, &why);
    tf_run(&w, 1.0);
    dock_xfer_status(c, XFER_BTN_IN, 0, buf, (int)sizeof buf, &lit, &refused);
    CHECK_MSG(lit && !refused && strncmp(buf, "MOVING", 6) == 0, "'%s'", buf);
    // another player's fuel is never taken
    c->fuelMove = FMOVE_OFF;
    w.net.player = 1;
    dock_fuel_sides(c, side);
    for (i = 0; i < c->nparts; i++) c->parts[i].owner = (uint8_t)side[i];   // side 2 is player 2's
    dock_xfer_press(c, XFER_BTN_IN, w.net.player, &why);
    CHECK_MSG(c->fuelMove == FMOVE_OFF && why && strcmp(why, "NOT YOUR FUEL") == 0, "'%s'", why ? why : "(none)");
    w.net.player = 0;
}

// Taps in any order, with the clock running: total fuel stays constant to the float.
TEST(xfer_menu_total_conserved_over_random_taps) {
    int ia = docked(0.37, 0.61, 1), k;
    Craft *c = &w.crafts[ia];
    double sum = tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4), worst = 0.0;
    unsigned s = 12345u;
    for (k = 0; k < 400; k++) {
        const char *why;
        s = s * 1664525u + 1013904223u;
        dock_xfer_press(c, (int)((s >> 16) % 3u), 0, &why);   // OUT, IN or STOP
        tf_run(&w, 0.1 + (double)((s >> 8) & 7u) * 0.2);
        worst = fmax(worst, fabs(tank(c, P_TANK_1x2) + tank(c, P_TANK_1x4) - sum));
    }
    CHECK_MSG(worst < 0.02, "worst drift %g", worst);
}
