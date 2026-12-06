// test_resources.c - electricity, solar light and shadow, batteries, fuel cells, drills and the
// refinery. Crafts are put together part by part (no builder rules) so each test controls exactly
// where every part sits.
#include "test_resources_util.h"
#include "sim/terrain.h"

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

// Puts craft ci on `body`, nose up at the top of the body, its open drill bit's tip 0.1 m in the ground.
static void bit_on(World *w, int ci, int body) {
    Craft *c = &w->crafts[ci];
    const Part *p;
    double tipY, ang = SKY_PI * 0.5;
    int i;
    for (i = 0; i < c->nparts && g_parts[c->parts[i].def].kind != PK_DRILL; i++) {}
    p = &c->parts[i];
    tipY = (double)p->y - (double)g_parts[p->def].h * 0.5 - (double)g_parts[p->def].deployLen - (double)c->com.y;
    c->soi = body;
    c->rot = 0.0;
    c->pos = v2d_add(body_pos(body, 0.0), v2d(0.0, g_bodies[body].radius + terrain_surface(body, ang) - 0.1 - tipY));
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
    o0 = pool(&w.crafts[ci], 3);                         // "landed" 50 km up: the bit is in the air
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3), o0, 0.0);
    CHECK(res_why(&w.crafts[ci], PK_DRILL) && strcmp(res_why(&w.crafts[ci], PK_DRILL), "BIT ABOVE GROUND") == 0);
    bit_on(&w, ci, BODY_MOON);
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3) - o0, 2.0 * 1.0 * 10.0, 1e-3);   // 2 kg/s x Moon 1.0
    CHECK(res_why(&w.crafts[ci], PK_DRILL) == NULL);
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 0);   // lifted off
    CHECK_NEAR(pool(&w.crafts[ci], 3), o0, 0.0);
    CHECK(res_why(&w.crafts[ci], PK_DRILL) && strcmp(res_why(&w.crafts[ci], PK_DRILL), "NOT LANDED") == 0);
    bit_on(&w, ci, BODY_EARTH);                          // Earth ore: 0.2 x as rich
    o0 = pool(&w.crafts[ci], 3);
    for (int k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    CHECK_NEAR(pool(&w.crafts[ci], 3) - o0, 2.0 * 0.2 * 10.0, 1e-3);
    bit_on(&w, ci, BODY_MOON);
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
