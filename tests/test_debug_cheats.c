// test_debug_cheats.c - the debug menu's FUEL: INFINITE and HEAT: NO DAMAGE toggles (ASK-A6):
// tanks, gas, mono and fuel cells never run down; parts never burn off from heat. Only my active
// craft, never another one or a partner's; off in a new world and never saved.
#include "test_resources_util.h"
#include "sim/heat.h"
#include "../source/game/worldsave_fmt.h"

static World w;

// Liquid ship: probe / tank / lit Wren, on the pad, full throttle.
static int liquid_ship(void) {
    Craft c;
    int e, ci;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x2, 0.0f, -1.5f, 0);
    e = add(&c, P_ENG_WREN, 0.0f, -3.2f, 0);
    c.parts[e].state |= PS_ACTIVE;
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.4, 200000.0, 0, 0.0, 7700.0);
    w.crafts[ci].throttle = 1.0f;
    return ci;
}

// Battery + gas flask + lit ion engine in space, full throttle.
static int ion_ship(void) {
    Craft c;
    int e, ci;
    mk(&c, P_BATT_1);
    add(&c, P_GAS_TANK, 0.0f, -1.0f, 0);
    e = add(&c, P_ION_ENGINE, 0.0f, -2.0f, 0);
    c.parts[e].state |= PS_ACTIVE;
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 7700.0);
    w.crafts[ci].throttle = 1.0f;
    return ci;
}

// Pod with mono and two RCS blocks in space, turning by hand.
static int rcs_ship(void) {
    Craft c;
    int ci;
    mk(&c, P_POD1);
    add(&c, P_MONO_1, 0.0f, -1.2f, 0);
    add(&c, P_RCS_QUAD, 0.8f, 0.6f, 0);
    add(&c, P_RCS_QUAD, -0.8f, 0.6f, 1);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 7700.0);
    w.crafts[ci].rcsOn = 1;
    w.crafts[ci].rotInput = 1.0f;
    return ci;
}

// Probe / tank / fuel cell switched on, batteries flat.
static int cell_ship(void) {
    Craft c;
    char why[32];
    int ci;
    mk(&c, P_PROBE);
    add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    add(&c, P_FUELCELL, 0.0f, -2.0f, 0);
    craft_recompute(&c);
    ci = put(&w, &c);
    tf_place(&w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 7700.0);
    res_pool_add(&w.crafts[ci], PC_EC, -1000.0);
    res_toggle(&w.crafts[ci], PK_FUELCELL, why, sizeof why);
    return ci;
}

static double speed_of(int ci) { return v2d_len(tf_rel_vel(&w, ci)); }

TEST(cheat_fuel_keeps_every_tank_full) {
    int on, ci;
    Vec2d vOff = v2d(0.0, 0.0);
    for (on = 0; on <= 1; on++) {
        double f0, s0, g0, m0, e0;
        ci = liquid_ship();   // the engine still pushes
        w.dbgCheat = on ? CHEAT_FUEL : 0;
        f0 = pool(&w.crafts[ci], 1);
        tf_run(&w, 2.0);
        CHECK_MSG(on ? pool(&w.crafts[ci], 1) == f0 : pool(&w.crafts[ci], 1) < f0 - 0.5, "liquid, cheat %d", on);
        if (!on) vOff = tf_rel_vel(&w, ci);   // the engine pushes the same with the toggle
        else CHECK_MSG(v2d_len(v2d_sub(tf_rel_vel(&w, ci), vOff)) < 0.5, "push differs by %g m/s",
                       v2d_len(v2d_sub(tf_rel_vel(&w, ci), vOff)));
        ci = ion_ship();
        w.dbgCheat = on ? CHEAT_FUEL : 0;
        res_pool_get(&w.crafts[ci], PC_GAS, &g0, &m0);
        s0 = speed_of(ci);
        tf_run(&w, 5.0);
        {
            double g1, m1;
            res_pool_get(&w.crafts[ci], PC_GAS, &g1, &m1);
            CHECK_MSG(on ? g1 == g0 : g1 < g0, "gas %g -> %g, cheat %d", g0, g1, on);
        }
        CHECK(fabs(speed_of(ci) - s0) > 1e-4);
        ci = rcs_ship();
        w.dbgCheat = on ? CHEAT_FUEL : 0;
        m0 = pool(&w.crafts[ci], 2);
        tf_run(&w, 1.0);
        CHECK_MSG(on ? pool(&w.crafts[ci], 2) == m0 : pool(&w.crafts[ci], 2) < m0, "mono, cheat %d", on);
        CHECK(fabs(w.crafts[ci].angv) > 0.01);
        ci = cell_ship();
        w.dbgCheat = on ? CHEAT_FUEL : 0;
        f0 = pool(&w.crafts[ci], 1);
        e0 = pool(&w.crafts[ci], 0);
        tf_run(&w, 5.0);
        CHECK_MSG(on ? pool(&w.crafts[ci], 1) == f0 : pool(&w.crafts[ci], 1) < f0, "fuel cell, cheat %d", on);
        CHECK(pool(&w.crafts[ci], 0) > e0 + 1.0);   // and it still makes power
    }
}

// Only the active craft that is mine: another craft of mine burning beside it still uses fuel,
// and a partner's craft never gets the toggles.
TEST(cheat_only_my_active_craft) {
    int a = liquid_ship(), b;
    double fb;
    Craft copy = w.crafts[a];
    b = world_add_craft(&w, &copy);
    CHECK(b >= 0 && b != a);
    if (b < 0) return;
    w.crafts[b].pos = v2d_add(w.crafts[b].pos, v2d(0.0, 200.0));
    w.dbgCheat = CHEAT_FUEL | CHEAT_HEAT;
    fb = pool(&w.crafts[b], 1);
    tf_run(&w, 1.0);
    CHECK(w.crafts[a].cheat == (CHEAT_FUEL | CHEAT_HEAT) && w.crafts[b].cheat == 0);
    CHECK(pool(&w.crafts[b], 1) < fb - 0.2);
    w.crafts[a].remote = 2;   // a partner's craft, even if it were the active slot
    world_step(&w, TF_DT);
    CHECK(w.crafts[a].cheat == 0);
}

// Fast in thick air with every part just under its limit: parts burn off; with the toggle none
// does and each one holds at its limit. Several speeds and air densities.
TEST(cheat_heat_no_burn_up_in_air) {
    int on, seed;
    for (seed = 0; seed < 6; seed++)
        for (on = 0; on <= 1; on++) {
            int ci = liquid_ship(), i, dead = 0, over = 0;
            Craft *c = &w.crafts[ci];
            for (i = 0; i < c->nparts; i++) {
                c->parts[i].temp = g_parts[c->parts[i].def].maxTemp - 1.0f;
                c->parts[i].exposed = 1.0f;
            }
            c->cheat = on ? CHEAT_HEAT : 0;
            heat_step(&w, ci, 2500.0 + 500.0 * seed, 0.2 + 0.1 * seed, 1.0, 1.0);
            for (i = 0; i < c->nparts; i++) {
                dead += (c->parts[i].state & PS_DESTROYED) != 0;
                over += c->parts[i].temp > g_parts[c->parts[i].def].maxTemp;
            }
            if (on) CHECK_MSG(dead == 0 && over == 0 && tf_events(&w, EV_BURNUP, 1) == 0, "seed %d: %d burned", seed, dead);
            else CHECK_MSG(dead > 0, "seed %d: nothing burned without the toggle", seed);
        }
}

// Close past the Sun (the on-rails heat path): the same.
TEST(cheat_heat_no_burn_up_by_the_sun) {
    int on;
    for (on = 0; on <= 1; on++) {
        int ci = liquid_ship(), i, dead = 0;
        tf_place(&w, ci, BODY_SUN, 0.3, 2.0 * g_bodies[BODY_SUN].radius, 0, 0.0, 0.0);
        w.crafts[ci].cheat = on ? CHEAT_HEAT : 0;
        heat_cool_rails(&w, ci, 2000.0);
        for (i = 0; i < w.crafts[ci].nparts; i++) dead += (w.crafts[ci].parts[i].state & PS_DESTROYED) != 0;
        CHECK_MSG(on ? dead == 0 : dead > 0, "cheat %d: %d parts burned", on, dead);
    }
}

// A new world starts with both off, and a save never keeps them.
TEST(cheat_off_in_a_new_world_and_not_saved) {
    static Craft bp;
    static unsigned char buf[60000];
    char name[WSFMT_NAME_LEN];
    size_t n;
    w.dbgCheat = CHEAT_FUEL | CHEAT_HEAT;
    world_init(&w);
    CHECK(w.dbgCheat == 0);
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    w.dbgCheat = CHEAT_FUEL | CHEAT_HEAT;
    world_step(&w, TF_DT);
    n = wsfmt_encode(&w, &bp, "CH", buf, sizeof buf);
    CHECK(n > 0);
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK);
    CHECK(w.dbgCheat == 0 && w.crafts[w.active].cheat == 0);
}
