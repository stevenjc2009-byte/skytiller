// test_ion.c - FEAT-4: the Halo Ion engine (EC + gas) and the Gas Flask. Thrust and Isp, EC
// drain, stop at zero EC / zero gas with a message event, gas used, rails warp blocked,
// delta-v and EC use in the builder numbers. Crafts are put together part by part.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include "sim/transfer.h"
#include "sim/physics.h"
#include "sim/bodies.h"

static int add(Craft *c, int def, float y) {
    Part *p = &c->parts[c->nparts];
    memset(p, 0, sizeof *p);
    p->def = (uint8_t)def;
    p->parent = 0;
    p->attach = ATT_BOTTOM;
    p->y = y;
    p->stage = -1;
    p->temp = 290.0f;
    p->fuel = part_start_fill(def);
    return c->nparts++;
}

// Battery 400 EC (root) + gas flask + lit ion engine, in space above Earth, throttle 1.
static int rig(World *w, int *flask, int *eng, double ec) {
    Craft c;
    int ci;
    memset(&c, 0, sizeof c);
    c.alive = 1;
    c.kind = CRAFT_ROCKET;
    c.soi = BODY_EARTH;
    c.nparts = 1;
    c.parts[0].def = P_BATT_1;
    c.parts[0].parent = -1;
    c.parts[0].stage = -1;
    c.parts[0].temp = 290.0f;
    c.parts[0].fuel = (float)ec;
    *flask = add(&c, P_GAS_TANK, -1.0f);
    *eng = add(&c, P_ION_ENGINE, -2.0f);
    c.parts[*eng].state |= PS_ACTIVE;
    craft_recompute(&c);
    world_init(w);
    ci = world_add_craft(w, &c);
    w->active = ci;
    craft_recompute(&w->crafts[ci]);
    tf_place(w, ci, BODY_EARTH, 0.0, 400000.0, 0, 0.0, 7700.0);
    w->crafts[ci].throttle = 1.0f;
    return ci;
}

static double pool(const Craft *c, PartContent k) {
    double a, m;
    res_pool_get(c, k, &a, &m);
    return a;
}

// Like tf_run, but counts the events of one type that fired meanwhile (tf_run throws them away).
static int run_count(World *w, double sec, int type) {
    int n = (int)(sec / TF_DT + 0.5), i, k, cnt = 0;
    for (i = 0; i < n; i++) {
        world_step(w, TF_DT);
        for (k = 0; k < w->nevents; k++)
            if ((int)w->events[k].type == type) cnt++;
        w->nevents = 0;
    }
    return cnt;
}

TEST(ion_thrust_isp_ec_and_gas_use) {
    static World w;
    int fl, en, ci = rig(&w, &fl, &en, 400.0);
    Craft *c = &w.crafts[ci];
    double ec0 = pool(c, PC_EC), gas0 = pool(c, PC_GAS);
    CHECK_NEAR(gas0, 80.0, 1e-3);
    CHECK(g_parts[P_ION_ENGINE].ion == 1 && g_parts[P_ION_ENGINE].ispVac == 4200.0f);
    tf_run(&w, 10.0);
    CHECK_NEAR(c->thrustNow, 2000.0, 1.0);                                   // 2 kN
    CHECK_NEAR(ec0 - pool(c, PC_EC), 40.0, 0.5);                             // 4 EC/s at full throttle
    CHECK_NEAR(gas0 - pool(c, PC_GAS), 2000.0 / (4200.0 * 9.80665) * 10.0, 0.01);   // mdot = F / (Isp g0)
    CHECK(!(c->parts[en].state & PS_FLAMEOUT));
    CHECK_NEAR(c->ecOut, 4.0, 0.05);
    // half throttle: half the thrust, half the draw
    ec0 = pool(c, PC_EC);
    c->throttle = 0.5f;
    tf_run(&w, 10.0);
    CHECK_NEAR(c->thrustNow, 1000.0, 1.0);
    CHECK_NEAR(ec0 - pool(c, PC_EC), 20.0, 0.5);
    printf("  ion: thrust %.0f N, 4 EC/s, gas %.4f kg/s\n", 2000.0, 2000.0 / (4200.0 * 9.80665));
}

TEST(ion_stops_when_ec_runs_out) {
    static World w;
    int fl, en, ci = rig(&w, &fl, &en, 6.0);   // 1.5 s of power, nothing recharges it
    Craft *c = &w.crafts[ci];
    CHECK(run_count(&w, 5.0, EV_ION_STOP) == 1);    // one message, not one per tick
    CHECK(c->thrustNow == 0.0f);
    CHECK(c->parts[en].state & PS_FLAMEOUT);
    CHECK(((c->resWhy >> RES_WHY_ION_SHIFT) & 15) == RES_WHY_NO_POWER);
    CHECK(pool(c, PC_EC) < 0.01);
    CHECK(pool(c, PC_GAS) > 79.0);                  // it only burnt gas while it had power
    // power back (a charge from outside): it restarts, no manual re-light needed
    c->parts[0].fuel = 50.0f;
    tf_run(&w, 0.5);
    CHECK(c->thrustNow > 1000.0f);
    CHECK(!(c->parts[en].state & PS_FLAMEOUT));
}

TEST(ion_stops_when_gas_runs_out) {
    static World w;
    int fl, en, ci = rig(&w, &fl, &en, 400.0);
    Craft *c = &w.crafts[ci];
    c->parts[fl].fuel = 0.02f;                      // 0.4 s of gas at full throttle
    CHECK(run_count(&w, 3.0, EV_ION_STOP) == 1);
    CHECK(c->thrustNow == 0.0f);
    CHECK(c->parts[en].state & PS_FLAMEOUT);
    CHECK(((c->resWhy >> RES_WHY_ION_SHIFT) & 15) == RES_WHY_NO_GAS);
    CHECK(pool(c, PC_GAS) < 1e-4);
    CHECK(pool(c, PC_EC) > 380.0);                  // no gas, no EC drawn
}

TEST(ion_burn_blocks_rails_warp) {
    static World w;
    int fl, en, ci = rig(&w, &fl, &en, 400.0);
    Craft *c = &w.crafts[ci];
    tf_run(&w, 2.0);
    CHECK(c->thrustNow > 1000.0f);
    CHECK(world_clamp_warp(&w, 8) <= WORLD_PHYS_WARP_MAX);   // rails requested while thrusting: refused
    w.crafts[ci].throttle = 0.0f;
    tf_run(&w, 0.1);
    CHECK(world_clamp_warp(&w, 8) == 8);             // coasting in orbit: rails allowed again
}

TEST(ion_builder_numbers_dv_and_ec_use) {
    static Craft bp;
    float dv[8], twr[8], g = 9.80665f;
    ResBuildStats rs;
    int n, ch, fl;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_PROBE) == 0);
    ch = blueprint_attach(&bp, P_BATT_1, 0, ATT_BOTTOM, 0.0f, 0);
    fl = blueprint_attach(&bp, P_GAS_TANK, ch, ATT_BOTTOM, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_ION_ENGINE, fl, ATT_BOTTOM, 0.0f, 0) >= 0);
    blueprint_autostage(&bp);
    craft_recompute(&bp);
    res_build_stats(&bp, &rs);
    CHECK_NEAR(rs.gasMax, 80.0, 1e-3);
    CHECK_NEAR(rs.ecIon, 4.0, 1e-3);
    CHECK(rs.ecUseMax >= 4.0f);
    n = craft_stage_stats(&bp, g, dv, twr, 8);
    CHECK(n == 1);
    {
        double m0 = (double)bp.mass, want = 4200.0 * (double)g * log(m0 / (m0 - 80.0));
        CHECK_MSG(fabs((double)dv[0] - want) < want * 0.01, "dv %.1f want %.1f", (double)dv[0], want);
        CHECK_NEAR(twr[0], 2000.0 * 300.0 / 4200.0 / (m0 * (double)g), 1e-3);   // stage 1 twr is at sea level (Isp 300)
        printf("  ion stage: dv %.0f m/s (m0 %.0f kg), twr %.4f\n", (double)dv[0], m0, (double)twr[0]);
    }
}

// The flight planner (transfer_stage.c: map burn time, delta-v left) counts an ion stage the
// same as the builder does; it used to see no fuel group and report 0 m/s.
TEST(ion_planner_dv_matches_builder) {
    static Craft bp;
    float dv[8], twr[8];
    int ch, fl;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_PROBE) == 0);
    ch = blueprint_attach(&bp, P_BATT_1, 0, ATT_BOTTOM, 0.0f, 0);
    fl = blueprint_attach(&bp, P_GAS_TANK, ch, ATT_BOTTOM, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_ION_ENGINE, fl, ATT_BOTTOM, 0.0f, 0) >= 0);
    blueprint_autostage(&bp);
    craft_recompute(&bp);
    CHECK(craft_stage_stats(&bp, 9.80665f, dv, twr, 8) == 1);
    double have = transfer_dv_have(&bp);
    CHECK_MSG(fabs(have - (double)dv[0]) < (double)dv[0] * 0.01, "planner %.1f builder %.1f", have,
              (double)dv[0]);
    CHECK(isfinite(transfer_burn_time(&bp, 100.0)) && transfer_burn_time(&bp, 100.0) > 0.0);
}

// Jets give no rocket delta-v in the flight planner either (the builder leaves them out): a jet
// plane has none, and a jet beside a rocket engine adds none and takes none of its fuel away.
TEST(planner_leaves_jets_out) {
    static Craft bp;
    float dv[8], twr[8];
    int tank, jet, n, i;
    double have, sum = 0.0;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_POD1) == 0);
    tank = blueprint_attach(&bp, P_TANK_1x4, 0, ATT_BOTTOM, 0.0f, 0);
    jet = blueprint_attach(&bp, P_JET_S, tank, ATT_BOTTOM, 0.0f, 0);
    CHECK(jet >= 0);
    blueprint_autostage(&bp);
    craft_recompute(&bp);
    have = transfer_dv_have(&bp);
    CHECK_MSG(have < 1.0, "jet only: planner says %.0f m/s", have);
    CHECK(!isfinite(transfer_burn_time(&bp, 100.0)));
    tank = blueprint_attach(&bp, P_TANK_1x4, jet, ATT_BOTTOM, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_ENG_WREN, tank, ATT_BOTTOM, 0.0f, 0) >= 0);
    blueprint_autostage(&bp);
    craft_recompute(&bp);
    n = craft_stage_stats(&bp, 9.80665f, dv, twr, 8);
    for (i = 0; i < n; i++) sum += (double)dv[i];
    have = transfer_dv_have(&bp);
    CHECK(sum > 100.0);
    CHECK_MSG(fabs(have - sum) < sum * 0.01, "planner %.1f builder %.1f", have, sum);
}
