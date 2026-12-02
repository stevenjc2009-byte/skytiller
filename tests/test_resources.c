// test_resources.c - electricity, solar light and shadow, batteries, fuel cells, drills,
// refinery, RCS, SAS hold modes, solid boosters, open panels snapping in fast air, the
// builder power numbers. Crafts are put together part by part (no builder rules) so each
// test controls exactly where every part sits.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include "sim/physics.h"
#include "sim/bodies.h"

static void mk(Craft *c, int root) {
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->kind = CRAFT_ROCKET;
    c->soi = BODY_EARTH;
    c->nparts = 1;
    c->parts[0].def = (uint8_t)root;
    c->parts[0].parent = -1;
    c->parts[0].stage = -1;
    c->parts[0].temp = 290.0f;
    c->parts[0].fuel = part_start_fill(root);
    if (root == P_POD1) c->crew = 1;
}

// Part def at (x, y) hanging off the root; flip 1 = on the left side (faces -x).
static int add(Craft *c, int def, float x, float y, int flip) {
    Part *p = &c->parts[c->nparts];
    memset(p, 0, sizeof *p);
    p->def = (uint8_t)def;
    p->parent = 0;
    p->attach = (uint8_t)(x > 0.01f ? ATT_SIDE_R : x < -0.01f ? ATT_SIDE_L : ATT_BOTTOM);
    p->flip = (uint8_t)flip;
    p->x = x;
    p->y = y;
    p->stage = -1;
    p->temp = 290.0f;
    p->fuel = part_start_fill(def);
    return c->nparts++;
}

// 0 EC, 1 fuel, 2 mono, 3 ore (in doubles, carry included)
static double pool(const Craft *c, int which) {
    static const PartContent pc[4] = { PC_EC, PC_FUEL, PC_MONO, PC_ORE };
    double a, m;
    res_pool_get(c, pc[which], &a, &m);
    return a;
}

// World with craft c as the only, active craft at rest in space (time 0).
static int put(World *w, const Craft *c) {
    int ci;
    world_init(w);
    ci = world_add_craft(w, c);
    w->active = ci;
    craft_recompute(&w->crafts[ci]);
    return ci;
}

// Unit vector from Earth towards the Sun at t.
static Vec2d sun_dir(double t) {
    return v2d_norm(v2d_sub(body_pos(BODY_SUN, t), body_pos(BODY_EARTH, t)));
}

// Craft c at 400 km above Earth on the side `side` (+1 towards the Sun, -1 away).
static void at_earth(Craft *c, double side, double t) {
    c->soi = BODY_EARTH;
    c->pos = v2d_add(body_pos(BODY_EARTH, t),
                     v2d_scale(sun_dir(t), side * (g_bodies[BODY_EARTH].radius + 4e5)));
    c->vel = body_vel(BODY_EARTH, t);
}

// Rotation that points the craft's local +x at world direction d.
static double face_x(Vec2d d) { return atan2(d.y, d.x); }

TEST(res_solar_sun_shade_far_side_and_distance) {
    Craft c;
    double t = 0.0, sun, lit, away;
    Vec2d s = sun_dir(t);
    mk(&c, P_PROBE);
    add(&c, P_SOLAR_TILE, 0.6f, 0.0f, 0);   // right side: lit face points along local +x
    craft_recompute(&c);
    at_earth(&c, 1.0, t);
    sun = res_sunlight(BODY_EARTH, c.pos, t);
    CHECK_NEAR(sun, 1.0, 0.01);                       // Earth's distance: strength 1
    c.rot = face_x(s);
    lit = res_solar_ec(&c, t);
    CHECK_NEAR(lit, 0.35 * sun, 1e-3);                // tile square to the Sun: full 0.35 EC/s
    c.rot = face_x(v2d_scale(s, -1.0));
    away = res_solar_ec(&c, t);
    CHECK_NEAR(away, 0.0, 1e-6);                      // its lit face turned away: nothing
    c.rot = face_x(s) + SKY_PI / 3.0;
    CHECK_NEAR(res_solar_ec(&c, t), 0.35 * sun * 0.5, 1e-3);   // 60 deg off: cos = half
    // shade: behind Earth, facing the Sun direction
    at_earth(&c, -1.0, t);
    c.rot = face_x(s);
    CHECK_NEAR(res_sunlight(BODY_EARTH, c.pos, t), 0.0, 0.0);
    CHECK_NEAR(res_solar_ec(&c, t), 0.0, 0.0);
    // near the Moon but in Earth's shadow: the parent planet shades too
    {
        Vec2d behind = v2d_add(body_pos(BODY_EARTH, t), v2d_scale(s, -g_bodies[BODY_MOON].orbitRadius));
        Vec2d beside = v2d_add(behind, v2d_scale(v2d_perp(s), 3.0 * g_bodies[BODY_EARTH].radius));
        CHECK_NEAR(res_sunlight(BODY_MOON, behind, t), 0.0, 0.0);
        CHECK(res_sunlight(BODY_MOON, beside, t) > 0.9);
    }
    // 1 / r^2 from the Sun, clamped close in
    {
        Vec2d sp = body_pos(BODY_SUN, t);
        double d0 = 7.48e9;
        CHECK_NEAR(res_sunlight(BODY_SUN, v2d_add(sp, v2d(2.0 * d0, 0.0)), t), 0.25, 1e-9);
        CHECK_NEAR(res_sunlight(BODY_SUN, v2d_add(sp, v2d(0.0, -0.8 * d0)), t), 1.5625, 1e-9);
        CHECK_NEAR(res_sunlight(BODY_SUN, v2d_add(sp, v2d(0.1 * d0, 0.0)), t), RES_SUN_MAX, 0.0);
        CHECK_NEAR(res_sunlight(BODY_SUN, v2d_add(sp, v2d(0.4 * d0, 0.0)), t), RES_SUN_MAX, 0.0);
    }
    printf("  tile at Earth: lit %.3f, turned away %.3f EC/s; Mars-ish 2x distance 0.25\n", lit, away);
}

TEST(res_solar_wing_only_open) {
    Craft c;
    double t = 0.0;
    mk(&c, P_PROBE);
    add(&c, P_SOLAR_WING, 0.6f, 0.0f, 0);
    add(&c, P_SOLAR_DRUM, 0.0f, -1.0f, 0);   // stack band: lit from any side
    craft_recompute(&c);
    at_earth(&c, 1.0, t);
    c.rot = face_x(sun_dir(t));
    CHECK_NEAR(res_solar_ec(&c, t), 1.0, 0.01);          // folded wing: drum only
    c.parts[1].state |= PS_DEPLOYED;
    c.parts[1].anim = 0.5f;
    CHECK_NEAR(res_solar_ec(&c, t), 1.0, 0.01);          // still opening
    c.parts[1].anim = 1.0f;
    CHECK_NEAR(res_solar_ec(&c, t), 2.6, 0.02);          // open, square to the Sun
    c.rot += SKY_PI;
    CHECK_NEAR(res_solar_ec(&c, t), 1.0 + 0.16, 0.02);   // edge-on back side: 10%
}

TEST(res_battery_caps_and_rtg_charges) {
    static World w;
    Craft c;
    int ci;
    double e0, e1;
    mk(&c, P_PROBE);
    add(&c, P_BATT_PACK, 0.6f, 0.0f, 0);
    add(&c, P_RTG, -0.6f, 0.0f, 1);
    craft_recompute(&c);
    ci = put(&w, &c);
    at_earth(&w.crafts[ci], -1.0, 0.0);   // in shadow: the isotope core only
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    CHECK_NEAR(pool(&w.crafts[ci], 0), 0.0, 1e-6);
    e0 = pool(&w.crafts[ci], 0);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    e1 = pool(&w.crafts[ci], 0);
    CHECK_NEAR(e1 - e0, (0.75 - 0.02) * 10.0, 0.01);     // 0.75 in, probe idle 0.1 x 0.2 out
    CHECK_NEAR(w.crafts[ci].ecIn, 0.75, 1e-6);
    CHECK_NEAR(w.crafts[ci].ecOut, 0.02, 1e-6);
    for (int k = 0; k < 60 * 300; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(pool(&w.crafts[ci], 0), 130.0, 1e-3);      // probe 30 + pack 100: capped
    CHECK_NEAR(w.crafts[ci].parts[0].fuel, 30.0, 1e-3);   // every store full
    CHECK_NEAR(w.crafts[ci].parts[1].fuel, 100.0, 1e-3);
}

// A probe-only craft with no charge cannot turn; with charge it can; a crewed pod with no
// charge still counts as steerable (by hand) but its wheels and SAS do nothing.
TEST(res_probe_out_of_power_cannot_steer) {
    static World w;
    Craft c;
    int ci;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 1100.0);
    CHECK(res_can_steer(&w.crafts[ci]) && res_powered(&w.crafts[ci]));
    w.crafts[ci].sas = 0;
    w.crafts[ci].rotInput = 1.0f;
    tf_run(&w, 1.0);
    CHECK(w.crafts[ci].angv > 0.05);                     // powered: turns
    w.crafts[ci].angv = 0.0;
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    CHECK(!res_can_steer(&w.crafts[ci]) && !res_powered(&w.crafts[ci]));
    w.crafts[ci].rotInput = 1.0f;
    tf_run(&w, 1.0);
    CHECK_NEAR(w.crafts[ci].angv, 0.0, 1e-9);            // dead probe: no turn at all
    w.crafts[ci].sas = 1;
    w.crafts[ci].rotInput = 0.0f;
    w.crafts[ci].angv = 0.2;
    tf_run(&w, 2.0);
    CHECK_NEAR(w.crafts[ci].angv, 0.2, 1e-6);            // nor can SAS stop a spin
    // crewed pod, no charge
    mk(&c, P_POD1);
    add(&c, P_TANK_1x1, 0.0f, -1.2f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 1100.0);
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    CHECK(res_can_steer(&w.crafts[ci]) && !res_powered(&w.crafts[ci]));
    w.crafts[ci].sas = 1;
    w.crafts[ci].angv = 0.2;
    tf_run(&w, 2.0);
    CHECK_NEAR(w.crafts[ci].angv, 0.2, 1e-6);            // SAS needs charge
    w.crafts[ci].angv = 0.0;
    w.crafts[ci].rotInput = 1.0f;
    tf_run(&w, 1.0);
    CHECK_NEAR(w.crafts[ci].angv, 0.0, 1e-9);            // no charge: wheels give nothing
    // crewed pod, no charge, RCS armed with mono: hand turning works, SAS still does nothing
    mk(&c, P_POD1);
    add(&c, P_MONO_1, 0.0f, -1.2f, 0);
    add(&c, P_RCS_QUAD, 0.8f, 0.6f, 0);
    add(&c, P_RCS_QUAD, -0.8f, 0.6f, 1);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 1100.0);
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    w.crafts[ci].rcsOn = 1;
    w.crafts[ci].sas = 1;
    w.crafts[ci].angv = 0.2;
    tf_run(&w, 2.0);
    CHECK_NEAR(w.crafts[ci].angv, 0.2, 1e-6);            // SAS needs charge, even with RCS
    w.crafts[ci].sas = 0;
    w.crafts[ci].angv = 0.0;
    w.crafts[ci].rotInput = 1.0f;
    tf_run(&w, 0.5);
    CHECK(w.crafts[ci].angv > 0.01);                     // by hand, RCS turns it
}

TEST(res_fuelcell_burns_fuel) {
    static World w;
    Craft c;
    char why[32];
    int ci;
    double f0, e0;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    add(&c, P_FUELCELL, 0.0f, -2.0f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    at_earth(&w.crafts[ci], -1.0, 0.0);
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    f0 = pool(&w.crafts[ci], 1);
    for (int k = 0; k < 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(pool(&w.crafts[ci], 1), f0, 0.0);         // off: burns nothing
    CHECK(res_toggle(&w.crafts[ci], PK_FUELCELL, why, sizeof why) == 1);
    e0 = pool(&w.crafts[ci], 0);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(pool(&w.crafts[ci], 0) - e0, (1.5 - 0.02) * 10.0, 0.01);   // full output
    CHECK_NEAR(f0 - pool(&w.crafts[ci], 1), 1.5 * 10.0 * 0.01, 1e-3);     // 0.01 kg per EC
    CHECK(res_why(&w.crafts[ci], PK_FUELCELL) == NULL);
    // batteries full: the cell idles (only covers the use), says so
    for (int k = 0; k < 60 * 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    f0 = pool(&w.crafts[ci], 1);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(f0 - pool(&w.crafts[ci], 1), 0.02 * 10.0 * 0.01, 1e-4);
    // empty tank: refuses to switch on
    res_toggle(&w.crafts[ci], PK_FUELCELL, why, sizeof why);
    res_pool_add(&w.crafts[ci], PC_FUEL, -1e6);
    CHECK(res_toggle(&w.crafts[ci], PK_FUELCELL, why, sizeof why) == 0 && strcmp(why, "NO FUEL") == 0);
}

TEST(res_drill_only_landed) {
    static World w;
    Craft c;
    char why[40];
    int ci;
    double o0;
    mk(&c, P_PROBE);
    add(&c, P_ORE_1, 0.0f, -1.5f, 0);
    add(&c, P_DRILL_S, 0.6f, -1.5f, 0);
    add(&c, P_RTG, -0.6f, 0.0f, 1);
    add(&c, P_BATT_PACK, 0.6f, 0.0f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    w.crafts[ci].soi = BODY_MOON;
    w.crafts[ci].pos = v2d_add(body_pos(BODY_MOON, 0.0), v2d(0.0, g_bodies[BODY_MOON].radius + 5e4));
    CHECK(pool(&w.crafts[ci], 3) == 0.0);               // bins start empty
    CHECK(res_toggle(&w.crafts[ci], PK_DRILL, why, sizeof why) == 0);
    CHECK(strcmp(why, "DRILL NEEDS TO BE LANDED") == 0);
    w.crafts[ci].grounded = 1;
    CHECK(res_toggle(&w.crafts[ci], PK_DRILL, why, sizeof why) == 1);
    for (int k = 0; k < 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3), 0.0, 0.0);        // still opening (1.5 s)
    CHECK(res_why(&w.crafts[ci], PK_DRILL) && strcmp(res_why(&w.crafts[ci], PK_DRILL), "OPENING") == 0);
    for (int k = 0; k < 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3) - o0, 2.0 * 1.0 * 10.0, 1e-3);   // 2 kg/s x Moon 1.0
    CHECK(res_why(&w.crafts[ci], PK_DRILL) == NULL);
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);   // lifted off
    CHECK_NEAR(pool(&w.crafts[ci], 3), o0, 0.0);
    CHECK(res_why(&w.crafts[ci], PK_DRILL) && strcmp(res_why(&w.crafts[ci], PK_DRILL), "NOT LANDED") == 0);
    w.crafts[ci].soi = BODY_EARTH;                       // Earth ore: 0.2 x as rich
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3) - o0, 2.0 * 0.2 * 10.0, 1e-3);
    w.crafts[ci].soi = BODY_MOON;
    // no ore on gas giants or the Sun; richer moons
    CHECK(res_ore_richness(BODY_SUN) == 0.0f && res_ore_richness(BODY_JUPITER) == 0.0f);
    CHECK(res_ore_richness(BODY_MOON) > res_ore_richness(BODY_EARTH));
    // no charge: drilling stops
    {
        Craft *k = &w.crafts[ci];
        k->parts[3].state |= PS_DESTROYED;   // remove the isotope core
        craft_recompute(k);
        res_pool_add(k, PC_EC, -1e6);
        o0 = pool(k, 3);
        for (int j = 0; j < 120; j++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
        CHECK_NEAR(pool(k, 3), o0, 0.0);
        CHECK(res_why(k, PK_DRILL) && strcmp(res_why(k, PK_DRILL), "NO POWER") == 0);
    }
}

TEST(res_refinery_conserves_mass) {
    static World w;
    Craft c;
    char why[32];
    int ci;
    double m0, f0, mo0, o0;
    mk(&c, P_PROBE);
    add(&c, P_ORE_1, 0.0f, -1.5f, 0);
    add(&c, P_TANK_1x2, 0.0f, -3.0f, 0);
    add(&c, P_MONO_1, 0.0f, -4.5f, 0);
    add(&c, P_CONVERTER, 0.0f, -6.0f, 0);
    add(&c, P_RTG, -0.6f, 0.0f, 1);
    add(&c, P_BATT_2, 0.0f, -7.5f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    at_earth(&w.crafts[ci], -1.0, 0.0);
    CHECK(res_toggle(&w.crafts[ci], PK_CONVERTER, why, sizeof why) == 0 && strcmp(why, "NO ORE") == 0);
    res_pool_add(&w.crafts[ci], PC_ORE, 1000.0);
    CHECK(res_toggle(&w.crafts[ci], PK_CONVERTER, why, sizeof why) == 0 && strcmp(why, "TANKS FULL") == 0);
    res_pool_add(&w.crafts[ci], PC_FUEL, -300.0);
    res_pool_add(&w.crafts[ci], PC_MONO, -20.0);
    CHECK(res_toggle(&w.crafts[ci], PK_CONVERTER, why, sizeof why) == 1);
    craft_recompute(&w.crafts[ci]);
    m0 = w.crafts[ci].mass;
    f0 = pool(&w.crafts[ci], 1); mo0 = pool(&w.crafts[ci], 2); o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    {
        double df = pool(&w.crafts[ci], 1) - f0, dm = pool(&w.crafts[ci], 2) - mo0;
        double dor = o0 - pool(&w.crafts[ci], 3);
        printf("  refinery 10 s: ore -%.3f kg, fuel +%.3f, mono +%.3f, craft mass %.3f -> %.3f\n",
               dor, df, dm, m0, (double)w.crafts[ci].mass);
        CHECK_NEAR(dor, 40.0, 1e-3);                     // 4 kg/s
        CHECK_NEAR(df, 32.0, 1e-3);                      // 80%
        CHECK_NEAR(dm, 8.0, 1e-3);                       // 20%
        CHECK_NEAR(dor, df + dm, 1e-6);
        CHECK_NEAR(w.crafts[ci].mass, m0, 1e-2);
    }
    // mono full (12 kg room left): the rest goes to fuel, nothing made from nothing
    for (int k = 0; k < 60 * 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(w.crafts[ci].mass, m0, 0.05);
    CHECK_NEAR(pool(&w.crafts[ci], 2), g_parts[P_MONO_1].monoMax, 1e-3);
    // run until the tanks are full: it stops and says why
    for (int k = 0; k < 60 * 60; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);
    CHECK_NEAR(w.crafts[ci].mass, m0, 0.05);
    CHECK(res_why(&w.crafts[ci], PK_CONVERTER) && strcmp(res_why(&w.crafts[ci], PK_CONVERTER), "TANKS FULL") == 0);
    CHECK_NEAR(pool(&w.crafts[ci], 3), 1000.0 - 320.0, 0.05);   // 300 fuel + 20 mono made
}

TEST(res_rcs_direction_and_torque_sign) {
    Craft c;
    Vec2d f;
    double tq, th, m0;
    mk(&c, P_PROBE);
    add(&c, P_MONO_1, 0.0f, -1.0f, 0);
    add(&c, P_RCS_QUAD, 0.8f, 2.0f, 0);    // right side, above the com
    add(&c, P_RCS_QUAD, -0.8f, 2.0f, 1);   // left side
    craft_recompute(&c);
    CHECK(res_rcs(&c, 0.0, 0.1, 1.0, 0.0, 0.0, &f, &tq) == 0.0);   // RCS off: nothing
    c.rcsOn = 1;
    m0 = pool(&c, 2);
    th = res_rcs(&c, 0.0, 0.1, 1.0, 0.0, 0.0, &f, &tq);   // translate right
    CHECK(th > 0.0 && f.x > 900.0 && fabs(f.y) < 1e-9);  // the LEFT quad's outward nozzle
    CHECK_NEAR(m0 - pool(&c, 2), 1000.0 / (240.0 * 9.80665) * 0.1, 1e-4);   // mono by Isp
    res_rcs(&c, 0.0, 0.1, -1.0, 0.0, 0.0, &f, &tq);
    CHECK(f.x < -900.0);
    res_rcs(&c, 0.0, 0.1, 0.0, 1.0, 0.0, &f, &tq);       // translate forward (nose)
    CHECK(f.y > 1900.0 && fabs(f.x) < 1e-9 && fabs(tq) < 1e-6);   // both down nozzles: no turn
    res_rcs(&c, 0.0, 0.1, 0.0, -1.0, 0.0, &f, &tq);
    CHECK(f.y < -1900.0);
    res_rcs(&c, 0.0, 0.1, 0.0, 0.0, 1.0, &f, &tq);       // turn CCW
    CHECK(tq > 0.0);
    // quads above the com: CCW = right quad's up + inward (-x) nozzles, left quad's down one
    CHECK(f.x < -500.0 && fabs(f.y) < 1e-6);
    res_rcs(&c, 0.0, 0.1, 0.0, 0.0, -1.0, &f, &tq);
    CHECK(tq < 0.0);
    CHECK(res_rcs_torque_cap(&c, 0.0) > 0.0);
    // sea level: same mono flow, less push
    th = res_rcs(&c, 1.0, 0.1, 1.0, 0.0, 0.0, &f, &tq);
    CHECK_NEAR(f.x, 1000.0 * 100.0 / 240.0, 1e-6);
    // a single fires outward only: pushes the craft inward, never outward
    mk(&c, P_PROBE);
    add(&c, P_MONO_1, 0.0f, -1.0f, 0);
    add(&c, P_RCS_SINGLE, 0.8f, 0.0f, 0);
    craft_recompute(&c);
    c.rcsOn = 1;
    res_rcs(&c, 0.0, 0.1, -1.0, 0.0, 0.0, &f, &tq);
    CHECK(f.x < -500.0);
    CHECK(res_rcs(&c, 0.0, 0.1, 1.0, 0.0, 0.0, &f, &tq) == 0.0);
    CHECK(res_rcs(&c, 0.0, 0.1, 0.0, 1.0, 0.0, &f, &tq) == 0.0);
    // out of mono: nothing
    res_pool_add(&c, PC_MONO, -1e6);
    CHECK(res_rcs(&c, 0.0, 0.1, -1.0, 0.0, 0.0, &f, &tq) == 0.0);
}

// RCS through the physics step moves the craft the way it was told.
TEST(res_rcs_translates_in_flight) {
    static World w;
    Craft c;
    int ci, run, k;
    Vec2d v[2], dv;
    double m = 0.0, want;
    mk(&c, P_PROBE);
    add(&c, P_MONO_1, 0.0f, -1.0f, 0);
    add(&c, P_RCS_QUAD, 0.8f, -1.0f, 0);
    add(&c, P_RCS_QUAD, -0.8f, -1.0f, 1);
    craft_recompute(&c);
    for (run = 0; run < 2; run++) {   // run 0: RCS idle (gravity only), run 1: translate right
        ci = put(&w, &c);
        tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 0.0);
        w.crafts[ci].rot = 0.0;   // nose world +y, craft +x = world +x
        w.crafts[ci].sas = 0;
        w.crafts[ci].rcsOn = 1;
        w.crafts[ci].rcsX = run ? 1.0f : 0.0f;
        m = w.crafts[ci].mass;
        for (k = 0; k < 15; k++) { world_step(&w, TF_DT); w.nevents = 0; }   // 0.25 s
        v[run] = tf_rel_vel(&w, ci);
    }
    dv = v2d_sub(v[1], v[0]);
    want = 1000.0 / m * 0.25;
    printf("  RCS right 0.25 s: dv (%.4f, %.4f) m/s, F/m t = %.4f\n", dv.x, dv.y, want);
    CHECK(dv.x > 0.0);                                   // pushed right (world +x), not left
    CHECK_NEAR(dv.x, want, 0.1 * want);
    CHECK(fabs(dv.y) < 0.2 * dv.x);
}

// Each SAS mode turns the nose to its target and stops there: bounded time, no overshoot
// past a few degrees, no oscillation.
TEST(res_sas_modes_converge_without_overshoot) {
    static World w;
    Craft c;
    int m;
    for (m = SAS_HOLD; m < 2 * SAS_MODE_COUNT; m++) {
        int ci, k, done = -1, heavy = m >= SAS_MODE_COUNT, mode = m % SAS_MODE_COUNT;
        double tgt, e, e0, over = 0.0, worst = 0.0;
        if (heavy) {   // probe wheels (3000 N m) on a full 3x8 tank: slow to stop
            mk(&c, P_PROBE);
            add(&c, P_TANK_3x8, 0.0f, -4.5f, 0);
        } else {
            mk(&c, P_POD1);
            add(&c, P_TANK_2x2, 0.0f, -1.7f, 0);
        }
        craft_recompute(&c);
        ci = put(&w, &c);
        tf_place(&w, ci, BODY_EARTH, 0.7, 300000.0, 0, 30.0,
                 sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3e5)));
        w.crafts[ci].sas = 1;
        w.crafts[ci].sasMode = mode;
        if (mode == SAS_HOLD) {
            w.crafts[ci].angv = heavy ? 0.2 : 0.5;
            tf_run(&w, heavy ? 20.0 : 5.0);
            CHECK_MSG(fabs(w.crafts[ci].angv) < 1e-3, "HOLD: spin %.4f", w.crafts[ci].angv);
            continue;
        }
        tgt = res_sas_target(&w.crafts[ci], w.time);
        CHECK(!isnan(tgt));
        w.crafts[ci].rot = wrap_angle(tgt + 2.0);   // start 115 deg off
        e0 = wrap_angle(tgt - w.crafts[ci].rot);
        for (k = 0; k < 60 * 90; k++) {
            world_step(&w, TF_DT);
            w.nevents = 0;
            tgt = res_sas_target(&w.crafts[ci], w.time);
            e = wrap_angle(tgt - w.crafts[ci].rot);
            if (e * e0 < 0.0 && fabs(e) > over) over = fabs(e);   // past the target
            if (done < 0 && fabs(e) < 0.01) done = k;
            if (done >= 0 && fabs(e) > worst) worst = fabs(e);
        }
        printf("  SAS %s mode %d: within 0.6 deg after %.1f s, overshoot %.2f deg, later drift %.2f deg\n",
               heavy ? "heavy" : "light", mode, done / 60.0, over * 180.0 / SKY_PI, worst * 180.0 / SKY_PI);
        CHECK_MSG(done >= 0 && done < 60 * (heavy ? 60 : 20), "mode %d never settled", m);
        CHECK_MSG(over < 3.0 * SKY_PI / 180.0, "mode %d overshoot %.2f deg", m, over * 180.0 / SKY_PI);
        CHECK_MSG(worst < 1.0 * SKY_PI / 180.0, "mode %d wanders %.2f deg", m, worst * 180.0 / SKY_PI);
    }
    // prograde with almost no speed: no direction, SAS only stops the spin
    mk(&c, P_POD1);
    c.sas = 1;
    c.sasMode = SAS_PROGRADE;
    c.pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 10.0));
    c.vel = v2d_add(body_vel(BODY_EARTH, 0.0), v2d(0.5, 0.0));
    CHECK(isnan(res_sas_target(&c, 0.0)));
    c.vel = v2d_add(body_vel(BODY_EARTH, 0.0), v2d(5.0, 0.0));
    CHECK_NEAR(res_sas_target(&c, 0.0), -SKY_PI / 2.0, 1e-9);   // moving +x: nose right
    c.sasMode = SAS_RETROGRADE;
    CHECK_NEAR(res_sas_target(&c, 0.0), SKY_PI / 2.0, 1e-9);    // nose left
    c.sasMode = SAS_RADIAL_OUT;
    CHECK_NEAR(res_sas_target(&c, 0.0), 0.0, 1e-9);             // straight up
    c.sasMode = SAS_SURFACE_UP;
    CHECK_NEAR(res_sas_target(&c, 0.0), 0.0, 1e-9);
    c.sasMode = SAS_HOLD;
    CHECK(isnan(res_sas_target(&c, 0.0)));                      // hold: only stop the spin
    c.sasMode = SAS_RADIAL_IN;
    CHECK_NEAR(fabs(res_sas_target(&c, 0.0)), SKY_PI, 1e-9);    // straight down
}

// A probe-only craft without charge: SAS cannot turn it to its target.
TEST(res_sas_needs_power) {
    static World w;
    Craft c;
    int ci;
    double r0;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 1100.0);
    res_pool_add(&w.crafts[ci], PC_EC, -1e6);
    w.crafts[ci].sas = 1;
    w.crafts[ci].sasMode = SAS_RADIAL_IN;
    r0 = w.crafts[ci].rot;
    tf_run(&w, 5.0);
    CHECK_NEAR(w.crafts[ci].rot, r0, 1e-9);
}

TEST(res_srb_ignores_throttle_and_burns_out) {
    static World w;
    Craft c;
    int ci, s;
    double f0, burn;
    mk(&c, P_PROBE);
    s = add(&c, P_SRB_S, 0.0f, -3.0f, 0);
    c.parts[s].state |= PS_ACTIVE;   // lit
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 1100.0);
    w.crafts[ci].throttle = 0.0f;
    f0 = w.crafts[ci].parts[s].fuel;
    tf_run(&w, 1.0);
    CHECK_NEAR(w.crafts[ci].thrustNow, 60000.0, 1.0);    // full thrust at throttle 0 (vacuum)
    burn = f0 - (double)w.crafts[ci].parts[s].fuel;
    CHECK_NEAR(burn, 60000.0 / (210.0 * 9.80665), 0.5);  // own fuel at mdot = F / (Isp g0)
    w.crafts[ci].throttle = 1.0f;
    tf_run(&w, 1.0);
    CHECK_NEAR(w.crafts[ci].thrustNow, 60000.0, 1.0);    // throttle changes nothing
    tf_run(&w, 60.0);                                    // 1400 kg at 29 kg/s: ~48 s
    CHECK(w.crafts[ci].parts[s].fuel == 0.0f);
    CHECK(w.crafts[ci].parts[s].state & PS_FLAMEOUT);
    CHECK(w.crafts[ci].thrustNow == 0.0f);
}

// q = rho v^2 / 2. Open Sun Wing: snaps above 3000 Pa; open Sun Array: above 1200 Pa;
// folded ones never.
TEST(res_open_wing_breaks_above_q) {
    static World w;
    Craft c;
    int ci, k, n;
    struct { int def, open; double q; int breaks; } cs[] = {
        { P_SOLAR_WING, 1, 2500.0, 0 }, { P_SOLAR_WING, 1, 3500.0, 1 },
        { P_SOLAR_WING, 0, 50000.0, 0 }, { P_SOLAR_ARRAY, 1, 1000.0, 0 },
        { P_SOLAR_ARRAY, 1, 1500.0, 1 },
    };
    for (k = 0; k < (int)(sizeof cs / sizeof cs[0]); k++) {
        double alt = 2000.0, rho, v;
        mk(&c, P_PROBE);
        add(&c, cs[k].def, 0.6f, 0.0f, 0);
        if (cs[k].open) { c.parts[1].state |= PS_DEPLOYED; c.parts[1].anim = 1.0f; }
        craft_recompute(&c);
        ci = put(&w, &c);
        rho = g_bodies[BODY_EARTH].rho0 * exp(-alt / g_bodies[BODY_EARTH].scaleH);
        v = sqrt(2.0 * cs[k].q / rho);
        tf_place(&w, ci, BODY_EARTH, 0.3, alt, 1, 0.0, v);
        w.crafts[ci].rot += SKY_PI / 2.0;   // nose along the flight path
        world_step(&w, TF_DT);
        n = tf_events(&w, EV_EXPLODE, 1);
        printf("  %s %s at q %.0f Pa (v %.0f m/s): %s\n", g_parts[cs[k].def].name,
               cs[k].open ? "open" : "folded", cs[k].q, v, n ? "snapped" : "holds");
        CHECK_MSG((n > 0) == cs[k].breaks, "case %d: %d explosions", k, n);
        CHECK(w.crafts[w.active].nparts == (cs[k].breaks ? 1 : 2));
    }
}

TEST(res_toggle_refusals_and_builder_stats) {
    Craft c;
    char why[40];
    ResBuildStats s;
    mk(&c, P_PROBE);
    CHECK(res_toggle(&c, PK_DRILL, why, sizeof why) == -1);   // none on board
    add(&c, P_LIGHT_S, 0.6f, 0.0f, 0);
    add(&c, P_SOLAR_WING, -0.6f, 0.0f, 1);
    add(&c, P_BATT_1, 0.0f, -1.0f, 0);
    add(&c, P_RTG, 0.6f, -1.0f, 0);
    add(&c, P_FUELCELL, 0.0f, -2.0f, 0);
    add(&c, P_DRILL_S, -0.6f, -2.0f, 1);
    craft_recompute(&c);
    CHECK(res_toggle(&c, PK_LIGHT, why, sizeof why) == 1 && res_kind_on(&c, PK_LIGHT));
    CHECK(res_toggle(&c, PK_LIGHT, why, sizeof why) == 0 && !res_kind_on(&c, PK_LIGHT));
    res_pool_add(&c, PC_EC, -1e6);
    CHECK(res_toggle(&c, PK_LIGHT, why, sizeof why) == 0 && strcmp(why, "NO POWER") == 0);
    CHECK(res_toggle(&c, PK_SOLAR, why, sizeof why) == 1);    // panels open without charge
    res_build_stats(&c, &s);
    CHECK_NEAR(s.ecMax, 30.0 + 400.0 + 50.0, 1e-3);           // probe + battery + cell buffer
    CHECK_NEAR(s.ecSun, 1.6 + 0.75, 1e-4);
    CHECK_NEAR(s.ecShade, 0.75, 1e-6);
    CHECK_NEAR(s.ecCell, 1.5, 1e-6);
    CHECK_NEAR(s.ecUse, 0.2 * 0.35, 1e-6);
    CHECK_NEAR(s.ecUseMax, 0.2 * 1.1 + 0.04 + 3.0, 1e-4);
    CHECK_NEAR(s.oreMax, 0.0, 0.0);
}

// Adding to a pool fills each part in proportion to its room and taking drains in
// proportion to what each holds: fuel never jumps between stages' tanks; tiny steps add up.
TEST(res_pool_keeps_stage_fuel_apart) {
    Craft c;
    double cap = (double)g_parts[P_TANK_1x1].fuelMax, a, m;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    add(&c, P_TANK_1x1, 0.0f, -2.2f, 0);
    c.parts[1].fuel = (float)(0.9 * cap);   // upper stage nearly full
    c.parts[2].fuel = (float)(0.1 * cap);   // lower stage nearly empty
    res_pool_add(&c, PC_FUEL, 0.2 * cap);   // refinery output: goes where the room is
    CHECK_NEAR(c.parts[1].fuel, 0.9 * cap + 0.2 * cap * 0.1 / 1.0, 1e-3 * cap);
    CHECK_NEAR(c.parts[2].fuel, 0.1 * cap + 0.2 * cap * 0.9 / 1.0, 1e-3 * cap);
    res_pool_add(&c, PC_FUEL, -0.5 * cap);  // taking: each gives its share of what it holds
    CHECK(c.parts[1].fuel > c.parts[2].fuel);
    CHECK_NEAR((double)c.parts[1].fuel / (double)c.parts[2].fuel, 0.92 / 0.28, 1e-3);
    // 100000 steps of 1e-6 kg: floats alone would drop them all
    res_pool_get(&c, PC_FUEL, &a, &m);
    for (int k = 0; k < 100000; k++) res_pool_add(&c, PC_FUEL, 1e-6);
    CHECK_NEAR((double)c.parts[1].fuel + (double)c.parts[2].fuel, a + 0.1, 1e-3);
}
