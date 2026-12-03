// test_resources2.c - RCS, SAS hold modes, solid boosters, open panels snapping in fast air, the
// builder power numbers, stage fuel kept apart.
#include "test_resources_util.h"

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
        if (heavy) {   // probe wheels (4000 N m) on a full 3x8 tank: slow to stop
            mk(&c, P_PROBE_ORACLE);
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
        n = tf_events(&w, EV_SHATTER, 1);   // an open wing breaking is a shatter (debris.c), no fireball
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
