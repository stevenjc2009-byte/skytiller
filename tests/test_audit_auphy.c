// test_audit_auphy.c - audit of the flight physics core (source/sim): atmosphere, drag, engines, burn,
// staging / separation, mass properties, landing, time warp. Property tests (conservation, monotone,
// finite for fuzzed input, mirrored craft give mirrored results), not point checks.
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/atmo.h"
#include "sim/aero.h"
#include "sim/physics.h"
#include "sim/simint.h"
#include "sim/staging.h"
#include "sim/dock.h"
#include "sim/fairing.h"
#include "sim/resources.h"
#include "sim/res_int.h"

static World s_w;
static Craft s_bp, s_c, s_d;

// deterministic fuzz (no rand(): same numbers on every machine)
static unsigned s_seed = 12345u;
static double frnd(void) {   // 0..1
    s_seed = s_seed * 1664525u + 1013904223u;
    return (double)(s_seed >> 8) / 16777216.0;
}
static double frange(double a, double b) { return a + (b - a) * frnd(); }

// ---------------------------------------------------------------- atmosphere
TEST(auphy_atmo_every_body) {
    int b, k;
    for (b = 0; b < BODY_COUNT; b++) {
        const Body *B = &g_bodies[b];
        double prevRho = 1e300, prevP = 2.0;
        if (B->atmoHeight <= 0.0 || B->rho0 <= 0.0) {
            CHECK_NEAR(atmo_density(b, 0.0), 0.0, 0.0);
            CHECK_NEAR(atmo_density(b, 100.0), 0.0, 0.0);
            CHECK_NEAR(atmo_pressure_frac(b, 0.0), 0.0, 0.0);
            continue;
        }
        CHECK_MSG(B->scaleH > 0.0, "body %s has an atmosphere but scaleH %g", B->name, B->scaleH);
        CHECK_NEAR(atmo_density(b, 0.0), B->rho0, B->rho0 * 1e-12);
        CHECK_NEAR(atmo_pressure_frac(b, 0.0), 1.0, 1e-12);
        CHECK_NEAR(atmo_density(b, B->atmoHeight), 0.0, 0.0);
        CHECK_NEAR(atmo_density(b, B->atmoHeight * 3.0), 0.0, 0.0);
        CHECK_NEAR(atmo_pressure_frac(b, B->atmoHeight), 0.0, 0.0);
        for (k = 0; k <= 4000; k++) {
            double h = B->atmoHeight * (double)k / 4000.0 * 1.05;
            double rho = atmo_density(b, h), p = atmo_pressure_frac(b, h);
            CHECK_MSG(isfinite(rho) && rho >= 0.0 && rho <= B->rho0 * (1.0 + 1e-12), "%s h %.0f rho %g", B->name, h, rho);
            CHECK_MSG(isfinite(p) && p >= 0.0 && p <= 1.0, "%s h %.0f p %g", B->name, h, p);
            CHECK_MSG(rho <= prevRho + 1e-15, "%s density rises at h %.0f", B->name, h);
            CHECK_MSG(p <= prevP + 1e-15, "%s pressure rises at h %.0f", B->name, h);
            // density and pressure fraction are the same curve
            CHECK_NEAR(rho / B->rho0, p, 1e-9);
            prevRho = rho;
            prevP = p;
        }
        // below the datum (deep valleys): finite, never NaN, pressure clamped
        for (k = 1; k <= 20; k++) {
            double h = -B->atmoHeight * (double)k / 10.0;
            CHECK(isfinite(atmo_density(b, h)));
            CHECK(atmo_pressure_frac(b, h) <= 1.0);
        }
    }
    // invalid body ids are airless
    CHECK_NEAR(atmo_density(-1, 0.0), 0.0, 0.0);
    CHECK_NEAR(atmo_density(BODY_COUNT, 0.0), 0.0, 0.0);
}

// no jump in the fade to zero: neighbouring samples 1 m apart differ by far less than the sea level value
TEST(auphy_atmo_continuous) {
    int b, k;
    for (b = 0; b < BODY_COUNT; b++) {
        const Body *B = &g_bodies[b];
        if (B->atmoHeight <= 0.0 || B->rho0 <= 0.0) continue;
        for (k = 0; k < 20000; k++) {
            double h = B->atmoHeight * (double)k / 20000.0;
            double d = fabs(atmo_density(b, h + 1.0) - atmo_density(b, h));
            CHECK_MSG(d <= B->rho0 * 1e-3, "%s density jumps %g at h %.0f", B->name, d, h);
        }
    }
}

// ---------------------------------------------------------------- part table sanity
TEST(auphy_part_table_physical) {
    int i;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        CHECK_MSG(d->w > 0.0f && d->h > 0.0f && isfinite(d->w) && isfinite(d->h), "part %d %s size", i, d->name);
        CHECK_MSG(d->dryMass >= 0.0f && isfinite(d->dryMass), "part %d %s dryMass", i, d->name);
        CHECK_MSG(d->fuelMax >= 0.0f && d->cd >= 0.0f && d->crashTol >= 0.0f && d->maxTemp > 0.0f, "part %d %s data", i, d->name);
        if (d->kind == PK_ENGINE || d->kind == PK_SRB) {
            CHECK_MSG(d->thrust > 0.0f && d->ispVac > 0.0f && d->ispSl > 0.0f, "engine %s thrust/isp", d->name);
            // thrust may not rise with pressure (a vacuum engine at sea level is the loser)
            CHECK_MSG(d->ispSl <= d->ispVac, "engine %s ispSl %g > ispVac %g", d->name, d->ispSl, d->ispVac);
            CHECK_MSG(d->dryMass > 0.0f, "engine %s has no mass", d->name);
        }
        if (d->kind == PK_SRB) CHECK_MSG(d->fuelMax > 0.0f, "srb %s has no fuel", d->name);
        if (d->kind == PK_RCS) CHECK_MSG(d->rcsThrust > 0.0f && d->ispVac > 0.0f && d->ispSl <= d->ispVac, "rcs %s", d->name);
        if (d->kind == PK_DECOUPLER || d->kind == PK_SIDESEP) CHECK_MSG(d->force > 0.0f, "separator %s has no push", d->name);
        if (d->kind == PK_CHUTE) CHECK_MSG(d->area > 0.0f, "chute %s has no area", d->name);
        if (d->kind == PK_TANK) CHECK_MSG(d->fuelMax > 0.0f, "tank %s has no fuel", d->name);
    }
}

// ---------------------------------------------------------------- engines
// Spawned craft: pod, tank (lots of fuel), engine `eng` under it (side engines on the tank's side).
static int mk_engine_craft(Craft *bp, int eng) {
    int pod, tank, e;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    tank = blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    if (tank < 0) return 0;
    if (g_parts[eng].nodes & NODE_RADIAL) e = blueprint_attach(bp, eng, tank, ATT_SIDE_R, 0.0f, 0);
    else e = blueprint_attach(bp, eng, tank, ATT_BOTTOM, 0.0f, 0);
    if (e < 0) return 0;
    blueprint_autostage(bp);
    return 1;
}

static int is_liquid_engine(int def) {
    return g_parts[def].kind == PK_ENGINE && !g_parts[def].ion && g_parts[def].jetMach <= 0.0f;
}

static void light_all(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (k == PK_ENGINE || k == PK_SRB) c->parts[i].state |= PS_ACTIVE;
    }
}

static double tank_fuel(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_TANK) f += (double)c->parts[i].fuel;
    return f;
}

static double all_fuel(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (k == PK_TANK || k == PK_SRB) f += (double)c->parts[i].fuel;
    }
    return f;
}

TEST(auphy_engine_thrust_isp_burn_properties) {
    int eng, n = 0;
    for (eng = 0; eng < P_COUNT; eng++) {
        const PartDef *d = &g_parts[eng];
        double mdot, dt = 0.1;
        int pi;
        if (!is_liquid_engine(eng)) continue;
        if (!mk_engine_craft(&s_bp, eng)) continue;
        n++;
        mdot = (double)d->thrust / ((double)d->ispVac * SIM_G0);
        for (pi = 0; pi <= 8; pi++) {
            double pf = pi / 8.0, isp = (double)d->ispVac + ((double)d->ispSl - (double)d->ispVac) * pf;
            double thr[3], fuel0, fuel1;
            int ti;
            for (ti = 0; ti < 3; ti++) {
                double th = ti == 0 ? 1.0 : ti == 1 ? 0.5 : 0.1, total;
                Vec2d fl;
                double tq;
                blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
                s_c.throttle = (float)th;
                light_all(&s_c);
                fuel0 = tank_fuel(&s_c);
                total = physics_engines(&s_c, pf, 0.0, dt, 0.0, 0.0, &fl, &tq);
                fuel1 = tank_fuel(&s_c);
                thr[ti] = total;
                CHECK_MSG(isfinite(total) && isfinite(fl.x) && isfinite(fl.y) && isfinite(tq), "%s nonfinite", d->name);
                // thrust = mdot * Isp(p) * g0 * throttle
                CHECK_MSG(fabs(total - mdot * th * isp * SIM_G0) <= 1e-4 * total + 1e-6, "%s p %.2f thr %.1f thrust %.3f want %.3f",
                          d->name, pf, th, total, mdot * th * isp * SIM_G0);
                // fuel burnt = mdot * throttle * dt, whatever the pressure (mass flow is fixed by IspVac)
                CHECK_MSG(fabs((fuel0 - fuel1) - mdot * th * dt) <= 1e-3 * mdot * th * dt + 1e-4, "%s p %.2f burnt %.4f want %.4f",
                          d->name, pf, fuel0 - fuel1, mdot * th * dt);
                // impulse per mass: thrust*dt / burnt = Isp * g0
                if (fuel0 - fuel1 > 0.5)   // float tank fill: tiny burns round
                    CHECK_MSG(fabs(total * dt / (fuel0 - fuel1) - isp * SIM_G0) <= 2e-3 * isp * SIM_G0,
                              "%s p %.2f effective Isp %.2f want %.2f", d->name, pf, total * dt / (fuel0 - fuel1) / SIM_G0, isp);
                // fixed engine, centred, no gimbal input: force straight along the craft axis
                CHECK_MSG(fabs(fl.x) <= 1e-6 * total + 1e-6, "%s sideways force %g", d->name, fl.x);
            }
            CHECK_MSG(thr[0] > thr[1] && thr[1] > thr[2], "%s thrust not monotone in throttle", d->name);
        }
    }
    CHECK(n >= 5);
}

TEST(auphy_engine_thrust_monotone_in_pressure) {
    int eng;
    for (eng = 0; eng < P_COUNT; eng++) {
        double prev = 1e300;
        int pi;
        if (!is_liquid_engine(eng) || !mk_engine_craft(&s_bp, eng)) continue;
        for (pi = 0; pi <= 20; pi++) {
            Vec2d fl;
            double tq, t;
            blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
            s_c.throttle = 1.0f;
            light_all(&s_c);
            t = physics_engines(&s_c, pi / 20.0, 0.0, 0.1, 0.0, 0.0, &fl, &tq);
            CHECK_MSG(t <= prev + 1e-6, "%s thrust rises with pressure", g_parts[eng].name);
            prev = t;
        }
    }
}

// an engine with no fuel makes no thrust, burns nothing, goes to FLAMEOUT; short fuel gives the share it has
TEST(auphy_engine_dry_and_short_fuel) {
    int eng;
    for (eng = 0; eng < P_COUNT; eng++) {
        double mdot, dt = 0.5, total, need, t0, f0, f1;
        Vec2d fl;
        double tq;
        int i, e;
        if (!is_liquid_engine(eng) || !mk_engine_craft(&s_bp, eng)) continue;
        mdot = (double)g_parts[eng].thrust / ((double)g_parts[eng].ispVac * SIM_G0);
        need = mdot * dt;
        // dry
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        s_c.throttle = 1.0f;
        light_all(&s_c);
        for (i = 0; i < s_c.nparts; i++) if (g_parts[s_c.parts[i].def].kind == PK_TANK) s_c.parts[i].fuel = 0.0f;
        total = physics_engines(&s_c, 0.0, 0.0, dt, 0.0, 0.0, &fl, &tq);
        CHECK_MSG(total == 0.0 && fl.x == 0.0 && fl.y == 0.0, "%s thrust %g with no fuel", g_parts[eng].name, total);
        e = tf_find(&s_c, eng);
        CHECK(e >= 0 && (s_c.parts[e].state & PS_FLAMEOUT));
        CHECK(tank_fuel(&s_c) == 0.0);
        // short: half of this step's need
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        s_c.throttle = 1.0f;
        light_all(&s_c);
        for (i = 0; i < s_c.nparts; i++) if (g_parts[s_c.parts[i].def].kind == PK_TANK) s_c.parts[i].fuel = 0.0f;
        for (i = 0; i < s_c.nparts; i++) if (g_parts[s_c.parts[i].def].kind == PK_TANK) { s_c.parts[i].fuel = (float)(need * 0.5); break; }
        t0 = mdot * (double)g_parts[eng].ispVac * SIM_G0;   // full vacuum thrust
        f0 = tank_fuel(&s_c);
        total = physics_engines(&s_c, 0.0, 0.0, dt, 0.0, 0.0, &fl, &tq);
        f1 = tank_fuel(&s_c);
        CHECK_MSG(fabs(total - 0.5 * t0) <= 1e-3 * t0, "%s short fuel gives %.1f of %.1f", g_parts[eng].name, total, t0);
        CHECK_MSG(f1 >= 0.0 && f1 <= 1e-6, "%s fuel after = %g", g_parts[eng].name, f1);
        CHECK_MSG(fabs((f0 - f1) - need * 0.5) <= 1e-4, "%s burnt %g", g_parts[eng].name, f0 - f1);
    }
}

// thrust points down the stack for an upright engine and the opposite way for an inverted one (docked far half)
TEST(auphy_engine_inverted_flips_thrust) {
    int eng = P_ENG_LUMEN, e;
    Vec2d fl, fi;
    double tq, a, b;
    CHECK(mk_engine_craft(&s_bp, eng));
    blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
    s_c.throttle = 1.0f;
    light_all(&s_c);
    a = physics_engines(&s_c, 0.0, 0.0, 0.1, 0.0, 0.0, &fl, &tq);
    blueprint_spawn(&s_bp, &s_d, 0.0, 1, 0);
    s_d.throttle = 1.0f;
    light_all(&s_d);
    e = tf_find(&s_d, eng);
    s_d.parts[e].inv = 1;
    b = physics_engines(&s_d, 0.0, 0.0, 0.1, 0.0, 0.0, &fi, &tq);
    CHECK_NEAR(a, b, 1e-6 * a);
    CHECK_NEAR(fl.y, -fi.y, 1e-6 * a);
    CHECK(fl.y > 0.0);
}

// gimbal: magnitude kept, torque antisymmetric in the command
TEST(auphy_engine_gimbal_keeps_magnitude_and_mirrors) {
    int eng;
    for (eng = 0; eng < P_COUNT; eng++) {
        Vec2d fa, fb, f0;
        double ta, tb, t0, m;
        if (!is_liquid_engine(eng) || g_parts[eng].gimbal <= 0.0f || !mk_engine_craft(&s_bp, eng)) continue;
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        s_c.throttle = 1.0f;
        light_all(&s_c);
        physics_engines(&s_c, 0.0, 0.0, 0.0, 0.0, 0.0, &f0, &t0);
        m = v2d_len(f0);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        s_c.throttle = 1.0f; light_all(&s_c);
        physics_engines(&s_c, 0.0, 0.0, 0.0, 1.0, 0.0, &fa, &ta);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        s_c.throttle = 1.0f; light_all(&s_c);
        physics_engines(&s_c, 0.0, 0.0, 0.0, -1.0, 0.0, &fb, &tb);
        CHECK_MSG(fabs(v2d_len(fa) - m) <= 1e-6 * m && fabs(v2d_len(fb) - m) <= 1e-6 * m, "%s gimbal changes thrust magnitude", g_parts[eng].name);
        CHECK_MSG(fabs(fa.x + fb.x) <= 1e-6 * m && fabs(fa.y - fb.y) <= 1e-6 * m, "%s gimbal not mirrored", g_parts[eng].name);
        if (fabs(t0) < 1e-3)   // a centred engine: the torque is purely from the gimbal
            CHECK_MSG(fabs(ta + tb) <= 1e-6 * fabs(ta) + 1e-6, "%s torque not antisymmetric %g %g", g_parts[eng].name, ta, tb);
        CHECK_MSG(fabs(ta) > 0.0, "%s gimbal gives no torque", g_parts[eng].name);
    }
}

// SRB: burns its own fuel at fixed mdot, ignores throttle, never negative, FLAMEOUT at the end
TEST(auphy_srb_burns_out_cleanly) {
    int srb;
    for (srb = 0; srb < P_COUNT; srb++) {
        const PartDef *d = &g_parts[srb];
        double mdot, f0, total = 0.0, impulse = 0.0;
        int pod, k, e, guard = 0, steps;
        Vec2d fl;
        double tq;
        if (d->kind != PK_SRB) continue;
        blueprint_clear(&s_bp);
        pod = blueprint_place_root(&s_bp, P_POD1);
        e = blueprint_attach(&s_bp, srb, pod, (g_parts[srb].nodes & NODE_RADIAL) ? ATT_SIDE_R : ATT_BOTTOM, 0.0f, 0);
        if (e < 0) continue;
        blueprint_autostage(&s_bp);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        light_all(&s_c);
        s_c.throttle = 0.0f;   // an SRB cannot be throttled
        k = tf_find(&s_c, srb);
        mdot = (double)d->thrust / ((double)d->ispVac * SIM_G0);
        f0 = s_c.parts[k].fuel;
        steps = (int)(f0 / mdot / 0.25) + 20;
        for (; guard < steps; guard++) {
            total = physics_engines(&s_c, 0.0, 0.0, 0.25, 0.0, 0.0, &fl, &tq);
            impulse += total * 0.25;
            CHECK(s_c.parts[k].fuel >= 0.0f);
        }
        CHECK_MSG(total == 0.0 && (s_c.parts[k].state & PS_FLAMEOUT), "%s still thrusting after burnout", d->name);
        // total impulse = fuel * IspVac * g0 (vacuum)
        CHECK_MSG(fabs(impulse - f0 * (double)d->ispVac * SIM_G0) <= 2e-3 * impulse, "%s impulse %.0f want %.0f", d->name, impulse, f0 * (double)d->ispVac * SIM_G0);
    }
}

// ---------------------------------------------------------------- rocket equation in vacuum
// Burn a stack for many steps far from everything: dv = Isp g0 ln(m0/m1), fuel+dry mass conserved.
TEST(auphy_rocket_equation_vacuum) {
    int engs[4], ne = 0, eng;
    (void)engs;
    for (eng = 0; eng < P_COUNT && ne < 40; eng++) {
        const PartDef *d = &g_parts[eng];
        double m0, m1, dv, isp, f0, f1, v0, g;
        Craft *c;
        int ci, i;
        if (!is_liquid_engine(eng) || !mk_engine_craft(&s_bp, eng)) continue;
        ci = tf_spawn(&s_w, &s_bp);
        c = &s_w.crafts[ci];
        if (fabsf(c->parts[tf_find(c, eng)].x - c->com.x) > 1e-3f) continue;   // a side engine turns the craft: dv is not along one axis
        ne++;
        // far out in the Sun's field: gravity ~6 mm/s^2, no air
        tf_place(&s_w, ci, BODY_SUN, 0.0, 3.0e11, 0, 0.0, 0.0);
        c->soi = BODY_SUN;
        c->pos = v2d_add(body_pos(BODY_SUN, 0.0), v2d(3.0e11, 0.0));
        c->vel = body_vel(BODY_SUN, 0.0);
        c->rot = 0.0;
        c->sas = 0;
        c->throttle = 1.0f;
        light_all(c);
        m0 = c->mass;
        f0 = all_fuel(c);
        v0 = v2d_len(v2d_sub(c->vel, body_vel(BODY_SUN, 0.0)));
        isp = (double)d->ispVac;
        g = g_bodies[BODY_SUN].gm / (3.0e11 * 3.0e11);
        for (i = 0; i < 120; i++) {
            physics_step(&s_w, ci, s_w.time, 1.0 / 60.0);
            s_w.time += 1.0 / 60.0;
            c->throttle = 1.0f;
            if (c->needSplit) break;
        }
        m1 = c->mass;
        f1 = all_fuel(c);
        CHECK_MSG(isfinite(m1) && m1 > 0.0 && m1 <= m0, "%s mass after burn %g (was %g)", d->name, m1, m0);
        CHECK_MSG(f1 >= 0.0 && f1 < f0, "%s fuel %g -> %g", d->name, f0, f1);
        // mass lost = fuel burnt
        CHECK_MSG(fabs((m0 - m1) - (f0 - f1)) <= 1e-3 * m0 * 0.01 + 1e-3, "%s mass lost %g vs fuel burnt %g", d->name, m0 - m1, f0 - f1);
        dv = v2d_len(v2d_sub(c->vel, body_vel(BODY_SUN, 0.0))) - v0;
        // tsiolkovsky, minus the (tiny) pull of the Sun over 2 s, and the (tiny) body motion over 2 s
        CHECK_MSG(fabs(dv - isp * SIM_G0 * log(m0 / m1)) <= 0.01 * dv + 4.0 * g * 2.0 + 0.02,
                  "%s dv %.4f vs rocket equation %.4f", d->name, dv, isp * SIM_G0 * log(m0 / m1));
    }
    CHECK(ne >= 5);
}

// ---------------------------------------------------------------- drag
// A few craft shapes: ref2 rocket (fins, chute), a symmetric winged plane, a capsule with a nose
// and side tanks / fins mirrored with symmetry.
static void shape(Craft *bp, int which) {
    int pod, t, e;
    blueprint_clear(bp);
    if (which == 0) { tf_ref2(bp); return; }
    pod = blueprint_place_root(bp, P_POD1);
    if (which == 1) {   // plane: tank + two wings + elevator + jet, mirrored
        t = blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_WING_L, t, ATT_SIDE_R, 0.0f, 1);
        blueprint_attach(bp, P_ELEVATOR, t, ATT_SIDE_R, -1.5f, 1);
        blueprint_attach(bp, P_JET_S, t, ATT_BOTTOM, 0.0f, 0);
    } else if (which == 2) {   // rocket: nose, tank, mirrored fins and side tanks
        blueprint_attach(bp, P_NOSE_2, pod, ATT_TOP, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x8, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_FIN, t, ATT_SIDE_R, -3.0f, 1);
        blueprint_attach(bp, P_TANK_1x4, t, ATT_SIDE_R, 1.0f, 1);
        e = blueprint_attach(bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
        (void)e;
    } else {   // rocket with an open chute and a legs pair
        t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
        blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, -1.0f, 1);
    }
    blueprint_autostage(bp);
}

#define NSHAPES 4

static void aero_at(Craft *c, double rot, Vec2d v, double rho, AeroOut *o) {
    c->aeroN = 0;
    c->rot = rot;
    aero_compute(c, v, rho, o);
}

// drag never pushes the craft along its motion (no energy from drag), results finite, scale with rho and speed^2
TEST(auphy_aero_no_free_energy_and_scaling) {
    int sh, k;
    for (sh = 0; sh < NSHAPES; sh++) {
        shape(&s_bp, sh);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        // open chutes on shape 3 / 0: PS_ACTIVE + full
        for (k = 0; k < s_c.nparts; k++)
            if (g_parts[s_c.parts[k].def].kind == PK_CHUTE && sh >= 3) { s_c.parts[k].state |= PS_ACTIVE | PS_CHUTE_FULL; s_c.parts[k].anim = 1.0f; }
        for (k = 0; k < 4000; k++) {
            double rot = frange(-7.0, 7.0), sp = frange(0.0, 3000.0), a = frange(-7.0, 7.0), rho = frange(0.0, 60.0);
            Vec2d v = v2d(sp * cos(a), sp * sin(a)), vm = v;
            AeroOut o, o2;
            double work;
            aero_at(&s_c, rot, v, rho, &o);
            CHECK_MSG(isfinite(o.force.x) && isfinite(o.force.y) && isfinite(o.torque) && isfinite(o.damp), "shape %d nonfinite", sh);
            CHECK_MSG(o.damp >= 0.0, "shape %d negative aero damping %g", sh, o.damp);
            work = o.force.x * vm.x + o.force.y * vm.y;
            CHECK_MSG(work <= 1e-6 * (v2d_len(o.force) * sp) + 1e-9, "shape %d: drag does work %g (force %.3f %.3f, v %.1f %.1f)",
                      sh, work, o.force.x, o.force.y, vm.x, vm.y);
            // linear in rho
            aero_at(&s_c, rot, v, rho * 2.0, &o2);
            CHECK_MSG(fabs(o2.force.x - 2.0 * o.force.x) <= 1e-9 * v2d_len(o.force) + 1e-9 && fabs(o2.torque - 2.0 * o.torque) <= 1e-9 * fabs(o.torque) + 1e-6,
                      "shape %d force not linear in rho", sh);
            // quadratic in speed (damp is not part of the force)
            aero_at(&s_c, rot, v2d_scale(v, 2.0), rho, &o2);
            if (sp > 1.0 && rho > 0.0)
                CHECK_MSG(fabs(o2.force.x - 4.0 * o.force.x) <= 1e-6 * v2d_len(o2.force) + 1e-6, "shape %d force not quadratic in speed", sh);
        }
        {   // no air, no force
            AeroOut z;
            aero_at(&s_c, 0.3, v2d(100.0, 0.0), 0.0, &z);
            CHECK(z.force.x == 0.0 && z.force.y == 0.0 && z.torque == 0.0);
        }
    }
}

// the same flight seen turned by theta: force and torque follow (rotation covariance; also catches ordering state)
TEST(auphy_aero_rotation_covariant) {
    int sh, k;
    for (sh = 0; sh < NSHAPES; sh++) {
        shape(&s_bp, sh);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        for (k = 0; k < 1500; k++) {
            double rot = frange(-3.0, 3.0), th = frange(-3.0, 3.0), sp = frange(1.0, 800.0), a = frange(-7.0, 7.0);
            Vec2d v = v2d(sp * cos(a), sp * sin(a)), vt = v2d_rot(v, th);
            AeroOut o1, o2;
            Vec2d f1;
            aero_at(&s_c, rot, v, 1.2, &o1);
            aero_at(&s_c, rot + th, vt, 1.2, &o2);
            f1 = v2d_rot(o1.force, th);
            CHECK_MSG(fabs(f1.x - o2.force.x) <= 1e-4 * v2d_len(o1.force) + 1e-6 && fabs(f1.y - o2.force.y) <= 1e-4 * v2d_len(o1.force) + 1e-6,
                      "shape %d force not covariant under a turn of %.2f", sh, th);
            CHECK_MSG(fabs(o1.torque - o2.torque) <= 1e-4 * fabs(o1.torque) + 1e-4, "shape %d torque not covariant", sh);
        }
    }
}

// mirror a (mirror-symmetric) craft's flow: force x flips, torque flips. Shapes 1 and 2 are built with symmetry.
TEST(auphy_aero_mirror_symmetric) {
    int sh, k;
    for (sh = 1; sh <= 2; sh++) {
        shape(&s_bp, sh);
        blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
        for (k = 0; k < 800; k++) {
            double sp = frange(1.0, 600.0), a = frange(-3.1, 3.1);
            Vec2d v = v2d(sp * cos(a), sp * sin(a)), vm = v2d(-v.x, v.y);
            AeroOut o1, o2;
            aero_at(&s_c, 0.0, v, 1.0, &o1);
            aero_at(&s_c, 0.0, vm, 1.0, &o2);
            CHECK_MSG(fabs(o1.force.x + o2.force.x) <= 1e-4 * v2d_len(o1.force) + 1e-6 && fabs(o1.force.y - o2.force.y) <= 1e-4 * v2d_len(o1.force) + 1e-6,
                      "shape %d force not mirrored: (%.3f %.3f) vs (%.3f %.3f)", sh, o1.force.x, o1.force.y, o2.force.x, o2.force.y);
            CHECK_MSG(fabs(o1.torque + o2.torque) <= 1e-4 * fabs(o1.torque) + 1e-3, "shape %d torque not mirrored: %.3f vs %.3f", sh, o1.torque, o2.torque);
        }
    }
}

// a destroyed part adds no drag; an intact shroud / fairing never makes drag NaN; the open chute pulls q*A
TEST(auphy_aero_chute_and_destroyed) {
    int k, ch;
    AeroOut o0, o1, o2;
    double q, A;
    shape(&s_bp, 3);
    blueprint_spawn(&s_bp, &s_c, 0.0, 1, 0);
    ch = tf_find(&s_c, P_CHUTE);
    CHECK(ch >= 0);
    aero_at(&s_c, 0.0, v2d(0.0, -100.0), 1.0, &o0);
    s_c.parts[ch].state |= PS_ACTIVE | PS_CHUTE_FULL;
    s_c.parts[ch].anim = 1.0f;
    aero_at(&s_c, 0.0, v2d(0.0, -100.0), 1.0, &o1);
    q = 0.5 * 1.0 * 100.0 * 100.0;
    A = g_parts[P_CHUTE].area;
    CHECK_MSG(fabs((o1.force.y - o0.force.y) - q * A) <= 1e-3 * q * A, "chute pull %.1f want %.1f", o1.force.y - o0.force.y, q * A);
    // monotone in the opening
    s_c.parts[ch].anim = 0.5f;
    aero_at(&s_c, 0.0, v2d(0.0, -100.0), 1.0, &o2);
    CHECK(o2.force.y < o1.force.y && o2.force.y > o0.force.y);
    // destroyed parts do not drag
    for (k = 0; k < s_c.nparts; k++) if (k != 0) s_c.parts[k].state |= PS_DESTROYED;
    aero_at(&s_c, 0.0, v2d(0.0, -100.0), 1.0, &o2);
    CHECK(o2.force.y > 0.0);
    CHECK(o2.force.y < o0.force.y);
}

// ---------------------------------------------------------------- staging / separation
typedef struct { double m, fuel, px, py, L; int n, crafts; } Tot;

static Tot totals(const World *w, Vec2d ref) {
    Tot t;
    int i, k;
    memset(&t, 0, sizeof t);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        t.crafts++;
        t.m += c->mass;
        t.px += (double)c->mass * c->vel.x;
        t.py += (double)c->mass * c->vel.y;
        t.L += (double)c->inertia * c->angv + (double)c->mass * v2d_cross(v2d_sub(c->pos, ref), c->vel);
        t.n += c->nparts;
        for (k = 0; k < c->nparts; k++) t.fuel += c->parts[k].fuel;
    }
    return t;
}

// every craft is a well formed tree: finite numbers, positive mass, parent links valid and acyclic
static void check_crafts_sane(const World *w, const char *what) {
    int i, k;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        CHECK_MSG(c->nparts > 0 && c->nparts <= CRAFT_MAX_PARTS, "%s: craft %d has %d parts", what, i, c->nparts);
        CHECK_MSG(c->mass > 0.0f && isfinite(c->mass) && c->inertia >= 1.0f && isfinite(c->inertia) && isfinite(c->halfExtent), "%s: craft %d mass %g inertia %g", what, i, c->mass, c->inertia);
        CHECK_MSG(isfinite(c->pos.x) && isfinite(c->pos.y) && isfinite(c->vel.x) && isfinite(c->vel.y) && isfinite(c->angv), "%s: craft %d state not finite", what, i);
        CHECK(isfinite(c->com.x) && isfinite(c->com.y));
        for (k = 0; k < c->nparts; k++) {
            const Part *p = &c->parts[k];
            int hops = 0, q = p->parent;
            CHECK_MSG(p->parent >= -1 && p->parent < c->nparts, "%s: craft %d part %d parent %d of %d", what, i, k, p->parent, c->nparts);
            CHECK_MSG(isfinite(p->fuel) && p->fuel >= 0.0f, "%s: craft %d part %d fuel %g", what, i, k, p->fuel);
            while (q >= 0 && q < c->nparts && hops <= c->nparts) { q = c->parts[q].parent; hops++; }
            CHECK_MSG(hops <= c->nparts, "%s: craft %d part %d parent loop", what, i, k);
        }
    }
}

// Fire the stage holding part `def` (first such part) of craft ci; pieces must separate, nothing is lost.
// Returns the closing speed along the line between the two pieces' centres of mass (+ = flying apart),
// computed for the piece that holds part index `ref` (before staging) against the rest.
static double fire_and_check(World *w, int ci, int def, double angv, const char *what) {
    Craft *c = &w->crafts[ci];
    Tot a, b;
    Vec2d ref = c->pos;
    int k = tf_find(c, def), uid = c->uid, i, kind;
    double sep = 0.0;
    CHECK(k >= 0);
    if (k < 0) return 0.0;
    kind = g_parts[def].kind;
    (void)kind;
    c->angv = angv;
    c->nextStage = c->parts[k].stage;
    a = totals(w, ref);
    staging_fire(w, ci);
    b = totals(w, ref);
    check_crafts_sane(w, what);
    CHECK_MSG(b.crafts >= 2, "%s: stage did not split the craft (%d crafts)", what, b.crafts);
    CHECK_MSG(b.n == a.n, "%s: parts %d -> %d", what, a.n, b.n);
    CHECK_MSG(fabs(b.m - a.m) <= 1e-5 * a.m, "%s: mass %.4f -> %.4f", what, a.m, b.m);
    CHECK_MSG(fabs(b.fuel - a.fuel) <= 1e-3, "%s: fuel %.4f -> %.4f", what, a.fuel, b.fuel);
    CHECK_MSG(fabs(b.px - a.px) <= 1e-6 * a.m * 10.0 + 1e-6 * fabs(a.px) && fabs(b.py - a.py) <= 1e-6 * a.m * 10.0 + 1e-6 * fabs(a.py),
              "%s: momentum (%.3f,%.3f) -> (%.3f,%.3f)", what, a.px, a.py, b.px, b.py);
    // pieces: the one with the original uid vs the others: they must move apart
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        Vec2d d, dv;
        double len;
        if (!o->alive || o->uid == uid) continue;
        d = v2d_sub(o->pos, w->crafts[ci].pos);
        len = v2d_len(d);
        dv = v2d_sub(o->vel, w->crafts[ci].vel);
        if (len > 1e-6 && (o->kind != CRAFT_DEBRIS || o->nparts > 0)) {
            double s = v2d_dot(dv, d) / len;
            if (fabs(s) > fabs(sep)) sep = s;
        }
    }
    return sep;
}

static int orbit_spawn(const Craft *bp) {
    int ci = tf_spawn(&s_w, bp);
    tf_place(&s_w, ci, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 7700.0);
    s_w.crafts[ci].sas = 0;
    return ci;
}

TEST(auphy_stage_decoupler_conserves_and_separates) {
    int ci;
    double sep, angv[3] = { 0.0, 0.2, -0.35 };
    int j;
    for (j = 0; j < 3; j++) {
        tf_ref2(&s_bp);
        ci = orbit_spawn(&s_bp);
        sep = fire_and_check(&s_w, ci, P_DECOUPLER_2, angv[j], "ref2 decoupler");
        CHECK_MSG(sep > 0.1, "stack separation closes at %.3f m/s (angv %.2f)", sep, angv[j]);
    }
}

// a stage that has been fired burns the engine: the fuel it burns after is its own tank's, and the
// rest of the craft is intact: burn the first stage empty, then separate: nothing negative, no NaN
TEST(auphy_stage_after_burn_masses_stay_positive) {
    int ci, i;
    Craft *c;
    double f0, fprev;
    tf_ref2(&s_bp);
    ci = orbit_spawn(&s_bp);
    c = &s_w.crafts[ci];
    c->throttle = 1.0f;
    world_stage(&s_w);   // lights the bottom engine
    f0 = fprev = tank_fuel(c);
    for (i = 0; i < 60 * 40 && c->alive; i++) {
        double f;
        world_step(&s_w, TF_DT);
        s_w.nevents = 0;
        f = tank_fuel(c);
        CHECK(c->mass > 0.0f && isfinite(c->mass) && isfinite(c->inertia));
        CHECK_MSG(f >= 0.0 && f <= fprev + 1e-3, "fuel %g after %g (never negative, never refills)", f, fprev);
        fprev = f;
    }
    CHECK_MSG(f0 - fprev > 1.0, "40 s of full throttle burnt only %g kg", f0 - fprev);
    world_stage(&s_w);   // decoupler
    tf_run(&s_w, 0.2);
    check_crafts_sane(&s_w, "after burn + stage");
}

// inverted half of a docked craft: a separator inside it must push its piece AWAY.
// The craft is docked for real (dock_merge): B nose to nose with A, so B's parts are turned 180 deg.
static int docked_pair(World *w, const Craft *bpa, const Craft *bpb) {
    Craft cb;
    int ia, ib, pa, pb;
    ia = tf_spawn(w, bpa);
    tf_place(w, ia, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 7700.0);
    blueprint_spawn(bpb, &cb, 0.0, 77, 0);
    ib = world_add_craft(w, &cb);
    tf_place(w, ib, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 7700.0);
    pa = tf_find(&w->crafts[ia], P_DOCK_1);
    pb = tf_find(&w->crafts[ib], P_DOCK_1);
    if (pa < 0 || pb < 0) return -1;
    if (!dock_merge(w, ia, pa, ib, pb)) return -1;
    w->crafts[ia].sas = 0;
    return ia;
}

static void dock_a(Craft *bp) {   // pod1 / nose port / tank / engine, with a decoupler of its own on the way down
    int pod, t, d;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    d = blueprint_attach(bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static void dock_b_decoupler(Craft *bp) {
    int pod, t, d;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD3);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    d = blueprint_attach(bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x1, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static void dock_b_sidesep(Craft *bp) {
    int pod, t, s;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD3);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 0);
    blueprint_attach(bp, P_BATT_PACK, s, ATT_SIDE_R, 0.0f, 0);
    blueprint_autostage(bp);
}

// The decoupler sits in the TURNED half of the docked craft: its stage must still push the pieces apart.
TEST(auphy_stage_inverted_decoupler_separates) {
    int ia, k;
    double sepA, sepB;
    static Craft bpa, bpb;
    dock_a(&bpa);
    dock_b_decoupler(&bpb);
    ia = docked_pair(&s_w, &bpa, &bpb);
    CHECK(ia >= 0);
    if (ia < 0) return;
    // find both decouplers: lowest index = A's (upright), highest = B's (inv)
    {
        Craft *c = &s_w.crafts[ia];
        int dA = -1, dB = -1;
        for (k = 0; k < c->nparts; k++)
            if (g_parts[c->parts[k].def].kind == PK_DECOUPLER) { if (dA < 0) dA = k; else dB = k; }
        CHECK(dA >= 0 && dB >= 0 && !c->parts[dA].inv && c->parts[dB].inv);
        if (dA < 0 || dB < 0) return;
    }
    // upright half first (control)
    sepA = fire_and_check(&s_w, ia, P_DECOUPLER_1, 0.0, "upright decoupler of a docked craft");
    CHECK_MSG(sepA > 0.1, "upright decoupler: closing speed %.3f", sepA);
    // fresh docked craft, now fire the inverted one: the second decoupler part in the list
    dock_a(&bpa);
    ia = docked_pair(&s_w, &bpa, &bpb);
    {
        Craft *c = &s_w.crafts[ia];
        int dB = -1;
        for (k = 0; k < c->nparts; k++) if (g_parts[c->parts[k].def].kind == PK_DECOUPLER && c->parts[k].inv) dB = k;
        CHECK(dB >= 0);
        if (dB < 0) return;
        c->parts[dB].def = P_DECOUPLER_1;
        {   // make the inverted decoupler the only one in its stage: take A's out of the way
            int q;
            for (q = 0; q < c->nparts; q++) if (g_parts[c->parts[q].def].kind == PK_DECOUPLER && !c->parts[q].inv) c->parts[q].state |= PS_ACTIVE;
        }
        c->nextStage = c->parts[dB].stage;
        {   // fire_and_check uses tf_find (first part of that def): point it at the inverted one
            Craft *o = c;
            int first = tf_find(o, P_DECOUPLER_1);
            if (first != dB) { Part tmp = o->parts[first]; (void)tmp; }
        }
        sepB = 0.0;
        {
            Tot a, b;
            Vec2d ref = c->pos;
            int i, uid = c->uid;
            a = totals(&s_w, ref);
            staging_fire(&s_w, ia);
            b = totals(&s_w, ref);
            CHECK(b.crafts >= 2);
            CHECK_NEAR(a.m, b.m, 1e-5 * a.m);
            for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
                const Craft *o = &s_w.crafts[i];
                Vec2d d, dv;
                double len;
                if (!o->alive || o->uid == uid) continue;
                d = v2d_sub(o->pos, s_w.crafts[ia].pos);
                dv = v2d_sub(o->vel, s_w.crafts[ia].vel);
                len = v2d_len(d);
                if (len > 1e-6 && fabs(v2d_dot(dv, d) / len) > fabs(sepB)) sepB = v2d_dot(dv, d) / len;
            }
        }
    }
    CHECK_MSG(sepB > 0.1, "inverted decoupler: pieces close at %.3f m/s (must fly apart)", sepB);
}

TEST(auphy_stage_inverted_sidesep_separates) {
    int ia, k;
    double sep = 0.0;
    static Craft bpa, bpb;
    dock_a(&bpa);
    dock_b_sidesep(&bpb);
    ia = docked_pair(&s_w, &bpa, &bpb);
    CHECK(ia >= 0);
    if (ia < 0) return;
    {
        Craft *c = &s_w.crafts[ia];
        int ss = -1, i, uid = c->uid;
        Tot a, b;
        Vec2d ref = c->pos;
        for (k = 0; k < c->nparts; k++) if (g_parts[c->parts[k].def].kind == PK_SIDESEP) ss = k;
        CHECK(ss >= 0 && c->parts[ss].inv);
        if (ss < 0) return;
        c->nextStage = c->parts[ss].stage;
        a = totals(&s_w, ref);
        staging_fire(&s_w, ia);
        b = totals(&s_w, ref);
        CHECK(b.crafts >= 2);
        CHECK_NEAR(a.m, b.m, 1e-5 * a.m);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *o = &s_w.crafts[i];
            Vec2d d, dv;
            double len;
            if (!o->alive || o->uid == uid) continue;
            d = v2d_sub(o->pos, s_w.crafts[ia].pos);
            dv = v2d_sub(o->vel, s_w.crafts[ia].vel);
            len = v2d_len(d);
            if (len > 1e-6 && fabs(v2d_dot(dv, d) / len) > fabs(sep)) sep = v2d_dot(dv, d) / len;
        }
    }
    CHECK_MSG(sep > 0.1, "inverted side separator: pieces close at %.3f m/s (must fly apart)", sep);
}

// plain side separator, both sides (mirrored: flip), upright: control for the test above
TEST(auphy_stage_sidesep_mirrored_separates) {
    int side, ci;
    for (side = 0; side < 2; side++) {
        int pod, t, s;
        double sep;
        blueprint_clear(&s_bp);
        pod = blueprint_place_root(&s_bp, P_POD3);
        t = blueprint_attach(&s_bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
        s = blueprint_attach(&s_bp, P_SIDESEP, t, side ? ATT_SIDE_L : ATT_SIDE_R, 0.0f, 0);
        blueprint_attach(&s_bp, P_BATT_PACK, s, side ? ATT_SIDE_L : ATT_SIDE_R, 0.0f, 0);
        blueprint_autostage(&s_bp);
        ci = orbit_spawn(&s_bp);
        sep = fire_and_check(&s_w, ci, P_SIDESEP, 0.0, "upright side separator");
        CHECK_MSG(sep > 0.1, "side %d separator closes at %.3f", side, sep);
    }
}

// fairing halves of the TURNED docked half must be pushed outward too (away from the payload), not into it
static void dock_b_fairing(Craft *bp) {
    int t, disc, pod;
    blueprint_clear(bp);
    t = blueprint_place_root(bp, P_TANK_2x2);
    disc = blueprint_attach(bp, P_FAIRING_2, t, ATT_TOP, 0.0f, 0);
    pod = blueprint_attach(bp, P_POD1, disc, ATT_TOP, 0.0f, 0);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    fairing_autofit(bp);
    blueprint_autostage(bp);
}

static double shell_spread(World *w) {
    // sum over crafts made only of fairing halves of (velocity relative to the heaviest craft) . (unit offset from it)
    double sum = 0.0, best = -1.0;
    int i, k, main = -1, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].mass > best) { best = w->crafts[i].mass; main = i; }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        Vec2d d, dv;
        int shells = 0;
        if (!o->alive || i == main) continue;
        for (k = 0; k < o->nparts; k++) if (g_parts[o->parts[k].def].kind == PK_SHELL) shells++;
        if (shells == 0 || shells != o->nparts) continue;
        d = v2d_sub(o->pos, w->crafts[main].pos);
        dv = v2d_sub(o->vel, w->crafts[main].vel);
        sum += v2d_dot(dv, d) / (v2d_len(d) > 1e-9 ? v2d_len(d) : 1.0);
        n++;
    }
    return n ? sum : -1e9;
}

TEST(auphy_stage_inverted_fairing_halves_fly_outward) {
    int ia, i, found = 0;
    static Craft bpa, bpb;
    dock_a(&bpa);
    dock_b_fairing(&bpb);
    ia = docked_pair(&s_w, &bpa, &bpb);
    CHECK(ia >= 0);
    if (ia < 0) return;
    {
        Craft *c = &s_w.crafts[ia];
        int ns = -1;
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            if (g_parts[p->def].kind == PK_SHELL && p->inv) { found++; ns = p->stage; }
        }
        CHECK(found == 2 && ns >= 0);
        if (ns < 0) return;
        c->nextStage = ns;
        staging_fire(&s_w, ia);
        {
            double sp = shell_spread(&s_w);
            CHECK_MSG(sp > 0.1, "inverted fairing halves: net outward speed %.3f (must be > 0; < 0 = pushed into the payload)", sp);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// fuzzed designs: random trees of random parts (up to CRAFT_MAX_PARTS), staged and flown at random.
// Nothing may go NaN / negative, parts never exceed the cap, the world stays sane through every split.
static int random_craft(Craft *bp, int nwant) {
    static const int roots[] = { P_POD1, P_POD3, P_PROBE, P_TANK_2x2 };
    int tries;
    blueprint_clear(bp);
    if (blueprint_place_root(bp, roots[(int)(frnd() * 4.0) & 3]) < 0) return 0;
    for (tries = 0; tries < nwant * 8 && bp->nparts < nwant; tries++) {
        int def = (int)(frnd() * (double)P_BUILDER_COUNT) % P_BUILDER_COUNT;
        int par = (int)(frnd() * (double)bp->nparts) % bp->nparts;
        double r = frnd();
        int att = r < 0.3 ? ATT_TOP : r < 0.6 ? ATT_BOTTOM : r < 0.8 ? ATT_SIDE_R : ATT_SIDE_L;
        blueprint_attach(bp, def, par, att, (float)frange(-1.0, 1.0), frnd() < 0.3 ? 1 : 0);
    }
    blueprint_autostage(bp);
    return bp->nparts;
}

static int s_fz_built, s_fz_split, s_fz_burnt;

static void fuzz_fly(int where, int ncraft, int nwant) {
    static Craft bp;
    int k;
    s_fz_built = s_fz_split = s_fz_burnt = 0;
    for (k = 0; k < ncraft; k++) {
        int ci, i, n = random_craft(&bp, nwant), split = 0;
        double f_start = 0.0;
        char what[64];
        if (n <= 0) continue;
        CHECK_MSG(n <= CRAFT_MAX_PARTS, "design has %d parts (cap %d)", n, CRAFT_MAX_PARTS);
        ci = tf_spawn(&s_w, &bp);
        if (ci < 0) continue;
        s_fz_built++;
        f_start = all_fuel(&s_w.crafts[ci]);
        if (where == 1) tf_place(&s_w, ci, BODY_EARTH, 0.4, 20000.0 * frnd(), 0, frange(-200.0, 50.0), frange(0.0, 3000.0));
        else if (where == 2) tf_place(&s_w, ci, BODY_MOON, 0.4, 30.0 * frnd(), 1, frange(-30.0, 5.0), frange(0.0, 40.0));
        snprintf(what, sizeof what, "fuzz where=%d craft %d", where, k);
        for (i = 0; i < 60 * 25; i++) {
            Craft *c;
            int j;
            if (i % 90 == 0) { s_w.active = s_w.active; world_stage(&s_w); }
            c = &s_w.crafts[s_w.active];
            if (!c->alive) {   // the active craft may have been destroyed: pick any survivor
                for (j = 0; j < WORLD_MAX_CRAFTS; j++) if (s_w.crafts[j].alive) { s_w.active = j; break; }
                if (j == WORLD_MAX_CRAFTS) break;
                c = &s_w.crafts[s_w.active];
            }
            if (i % 50 == 0) {
                c->throttle = (float)frange(0.0, 1.0);
                c->rotInput = (float)frange(-1.0, 1.0);
                c->rcsOn = frnd() < 0.5;
                c->rcsX = (float)frange(-1.0, 1.0);
                c->rcsY = (float)frange(-1.0, 1.0);
            }
            world_step(&s_w, TF_DT);
            s_w.nevents = 0;
            if (i % 60 == 59) check_crafts_sane(&s_w, what);
            if (!split && tf_count(&s_w, -1) > 1) split = 1;
        }
        s_fz_split += split;
        {   double f_end = 0.0; for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive) f_end += all_fuel(&s_w.crafts[i]); if (f_start - f_end > 1.0) s_fz_burnt++; }
        check_crafts_sane(&s_w, what);
    }
}

TEST(auphy_fuzz_orbit_designs_stay_finite) {
    fuzz_fly(1, 25, 20);
    CHECK_MSG(s_fz_built >= 15 && s_fz_split >= 2 && s_fz_burnt >= 2, "fuzz coverage: built %d split %d burnt %d", s_fz_built, s_fz_split, s_fz_burnt);
}
TEST(auphy_fuzz_pad_designs_stay_finite) { fuzz_fly(0, 25, 20); }
TEST(auphy_fuzz_moon_descent_stays_finite) { fuzz_fly(2, 25, 30); }
TEST(auphy_fuzz_full_part_cap) { fuzz_fly(1, 6, CRAFT_MAX_PARTS); }

// ---------------------------------------------------------------------------------------------
// determinism + time warp
static void spawn_orbit_ref2(World *w, int burning) {
    static Craft bp;
    int ci;
    tf_ref2(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 1.0);
    {   // a circular orbit at this radius (this game's Earth is small: 7.7 km/s would be an escape)
        double r = v2d_len(tf_rel_pos(w, ci));
        tf_place(w, ci, BODY_EARTH, 0.4, 300000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / r));
    }
    w->crafts[ci].sas = 0;
    if (burning) { w->crafts[ci].throttle = 0.5f; world_stage(w); world_stage(w); w->crafts[ci].rotInput = 0.2f; }
}

static World s_w2;

TEST(auphy_world_is_deterministic) {
    int i, burning;
    for (burning = 0; burning < 2; burning++) {
        spawn_orbit_ref2(&s_w, burning);
        spawn_orbit_ref2(&s_w2, burning);
        for (i = 0; i < 60 * 20; i++) {
            if (i == 300) { world_stage(&s_w); world_stage(&s_w2); }
            world_step(&s_w, TF_DT);
            world_step(&s_w2, TF_DT);
            s_w.nevents = s_w2.nevents = 0;
        }
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *a = &s_w.crafts[i], *b = &s_w2.crafts[i];
            CHECK_MSG(a->alive == b->alive, "burning %d craft %d alive differs", burning, i);
            if (!a->alive || !b->alive) continue;
            CHECK_MSG(memcmp(&a->pos, &b->pos, sizeof a->pos) == 0 && memcmp(&a->vel, &b->vel, sizeof a->vel) == 0 &&
                      memcmp(&a->rot, &b->rot, sizeof a->rot) == 0 && a->mass == b->mass,
                      "burning %d craft %d state differs between two identical runs", burning, i);
        }
    }
}

// physics warp N is N steps per call: same orbit as N times the calls at 1x
TEST(auphy_phys_warp_equals_repeated_steps) {
    int lvl, i;
    for (lvl = 1; lvl <= WORLD_PHYS_WARP_MAX; lvl++) {
        int mult = (int)world_warp_levels[lvl];
        spawn_orbit_ref2(&s_w, 0);
        spawn_orbit_ref2(&s_w2, 0);
        s_w.warpIndex = lvl;
        for (i = 0; i < 300; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
        for (i = 0; i < 300 * mult; i++) { world_step(&s_w2, TF_DT); s_w2.nevents = 0; }
        {
            const Craft *a = &s_w.crafts[s_w.active], *b = &s_w2.crafts[s_w2.active];
            double dp = v2d_len(v2d_sub(a->pos, b->pos)), dv = v2d_len(v2d_sub(a->vel, b->vel));
            CHECK_MSG(fabs(s_w.time - s_w2.time) < 1e-6, "warp %dx: time %.6f vs %.6f", mult, s_w.time, s_w2.time);
            CHECK_MSG(dp < 5.0 && dv < 0.01, "warp %dx: orbit differs from %d single steps by %.3f m, %.5f m/s", mult, mult, dp, dv);
        }
    }
}

// the same orbit, flown at 1x, 4x and with a different step: the energy and the angular momentum must hold
TEST(auphy_orbit_conserves_energy_under_physics_warp) {
    int lvl, i;
    for (lvl = 0; lvl <= WORLD_PHYS_WARP_MAX; lvl++) {
        double e0, h0, e1, h1;
        Vec2d r, v;
        double gm = g_bodies[BODY_EARTH].gm;
        spawn_orbit_ref2(&s_w, 0);
        s_w.warpIndex = lvl;
        r = tf_rel_pos(&s_w, s_w.active); v = tf_rel_vel(&s_w, s_w.active);
        e0 = 0.5 * v2d_dot(v, v) - gm / v2d_len(r);
        h0 = r.x * v.y - r.y * v.x;
        for (i = 0; i < 60 * 120; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
        r = tf_rel_pos(&s_w, s_w.active); v = tf_rel_vel(&s_w, s_w.active);
        e1 = 0.5 * v2d_dot(v, v) - gm / v2d_len(r);
        h1 = r.x * v.y - r.y * v.x;
        CHECK_MSG(fabs(e1 - e0) < 1e-5 * fabs(e0), "warp level %d: specific energy %.10g -> %.10g (rel %.3g)", lvl, e0, e1, (e1 - e0) / e0);
        CHECK_MSG(fabs(h1 - h0) < 1e-5 * fabs(h0), "warp level %d: angular momentum %.6g -> %.6g", lvl, h0, h1);
    }
}

TEST(auphy_rails_warp_is_refused_when_unsafe) {
    int top = world_warp_count - 1, ci;
    static Craft bp;
    // on the pad (grounded, in atmosphere)
    tf_ref2(&bp);
    ci = tf_spawn(&s_w, &bp);
    CHECK_MSG(world_clamp_warp(&s_w, top) <= WORLD_PHYS_WARP_MAX, "rails warp allowed on the pad");
    // low and in air
    tf_place(&s_w, ci, BODY_EARTH, 0.4, 20000.0, 0, 0.0, 700.0);
    CHECK_MSG(world_clamp_warp(&s_w, top) <= WORLD_PHYS_WARP_MAX, "rails warp allowed at 20 km in the air");
    // in orbit and coasting: allowed
    tf_place(&s_w, ci, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 7730.0);
    s_w.crafts[ci].throttle = 0.0f;
    CHECK_MSG(world_clamp_warp(&s_w, top) == top, "rails warp refused for a coasting craft in vacuum: %d", world_clamp_warp(&s_w, top));
    // in orbit but thrusting: refused
    world_stage(&s_w);
    world_stage(&s_w);
    s_w.crafts[ci].throttle = 1.0f;
    world_step(&s_w, TF_DT);
    CHECK_MSG(world_clamp_warp(&s_w, top) <= WORLD_PHYS_WARP_MAX, "rails warp allowed while the engine is burning");
    // never negative / above the table
    CHECK(world_clamp_warp(&s_w, -5) == 0);
    CHECK(world_clamp_warp(&s_w, 9999) <= top);
}

// ---------------------------------------------------------------------------------------------
// craft_recompute after random part loss: the survivors stay where they are and keep their velocity
// (rigid body), mass = sum of part masses, centre of mass = mass-weighted centre, inertia >= 1.
TEST(auphy_recompute_after_part_loss_is_rigid) {
    static Craft bp, c;
    int k;
    for (k = 0; k < 120; k++) {
        int n = random_craft(&bp, 6 + (int)(frnd() * 40.0)), i, kept = 0, j;
        Vec2d wpos[CRAFT_MAX_PARTS], wvel[CRAFT_MAX_PARTS];
        double msum = 0.0, cx = 0.0, cy = 0.0;
        if (n <= 0) continue;
        blueprint_spawn(&bp, &c, 0.0, 1, 0);
        c.rot = frange(-3.0, 3.0);
        c.angv = frange(-0.5, 0.5);
        c.vel = v2d(frange(-100.0, 100.0), frange(-100.0, 100.0));
        for (i = 0; i < c.nparts; i++)
            if (frnd() < 0.35 && i > 0) c.parts[i].state |= PS_DESTROYED;
        for (i = 0; i < c.nparts; i++) {
            if (c.parts[i].state & PS_DESTROYED) continue;
            wpos[kept] = craft_local_to_world(&c, v2f(c.parts[i].x, c.parts[i].y));
            wvel[kept] = craft_point_vel(&c, v2f(c.parts[i].x, c.parts[i].y));
            kept++;
        }
        craft_recompute(&c);
        CHECK_MSG(c.nparts == kept, "recompute left %d parts, expected %d", c.nparts, kept);
        if (c.nparts != kept) continue;
        for (j = 0; j < c.nparts; j++) {
            float px, py, pw, ph;
            double pm = part_mass(&c.parts[j]);
            Vec2d p = craft_local_to_world(&c, v2f(c.parts[j].x, c.parts[j].y));
            Vec2d v = craft_point_vel(&c, v2f(c.parts[j].x, c.parts[j].y));
            CHECK_MSG(v2d_len(v2d_sub(p, wpos[j])) < 1e-2, "part %d moved %.4f m", j, v2d_len(v2d_sub(p, wpos[j])));
            CHECK_MSG(v2d_len(v2d_sub(v, wvel[j])) < 1e-2, "part %d velocity changed by %.4f", j, v2d_len(v2d_sub(v, wvel[j])));
            part_rect(&c.parts[j], &px, &py, &pw, &ph);
            msum += pm; cx += pm * px; cy += pm * py;
        }
        if (msum > 0.0) {
            CHECK_MSG(fabs(msum - c.mass) <= 1e-4 * msum, "mass %.3f vs sum %.3f", c.mass, msum);
            CHECK_MSG(fabs(cx / msum - c.com.x) < 1e-3 && fabs(cy / msum - c.com.y) < 1e-3, "com (%.4f,%.4f) vs (%.4f,%.4f)", c.com.x, c.com.y, cx / msum, cy / msum);
            CHECK(c.inertia >= 1.0f && isfinite(c.inertia) && c.halfExtent > 0.0f && isfinite(c.halfExtent));
        }
    }
}

// ---------------------------------------------------------------------------------------------
// RCS: mono burnt matches the thrust it gave (vacuum: dm = F*dt/(IspVac*g0)); never negative; empty = no thrust;
// a symmetric pair gives a straight push, mirrored for the opposite command.
static void rcs_craft(Craft *bp) {
    int pod, m, r;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    m = blueprint_attach(bp, P_MONO_2, pod, ATT_BOTTOM, 0.0f, 0);
    r = blueprint_attach(bp, P_RCS_QUAD, m, ATT_SIDE_R, 0.0f, 1);   // symmetric pair
    (void)r;
    blueprint_autostage(bp);
}

TEST(auphy_rcs_mono_accounting_and_symmetry) {
    static Craft bp;
    int ci, k;
    rcs_craft(&bp);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 1000.0);
    {
        Craft *c = &s_w.crafts[ci];
        double mono0, cap, mono1, F, dt = 1.0 / 60.0;
        Vec2d f, fm;
        double tq, tqm;
        CHECK(tf_find(c, P_RCS_QUAD) >= 0);
        c->rcsOn = 1;
        res_pool_get(c, PC_MONO, &mono0, &cap);
        CHECK_MSG(mono0 > 1.0, "no mono in the pod's tank: %g", mono0);
        // up / down: the symmetric pair gives a straight push, no torque
        {
            Vec2d fu, fd; double tu, td, Fu, Fd;
            Fu = res_rcs(c, 0.0, dt, 0.0, 1.0, 0.0, &fu, &tu);
            Fd = res_rcs(c, 0.0, dt, 0.0, -1.0, 0.0, &fd, &td);
            CHECK_MSG(Fu > 0.0 && Fd > 0.0 && fu.y > 0.0 && fd.y < 0.0, "+y/-y push: F %.3f %.3f, f.y %.3f %.3f", Fu, Fd, fu.y, fd.y);
            CHECK_MSG(fabs(fu.x) < 1e-3 * Fu && fabs(tu) < 1e-3 * Fu + 1e-6 && fabs(td) < 1e-3 * Fd + 1e-6, "+y push not straight: f.x %.4f torque %.4f %.4f", fu.x, tu, td);
        }
        res_pool_get(c, PC_MONO, &mono0, &cap);
        F = res_rcs(c, 0.0, dt, 1.0, 0.0, 0.0, &f, &tq);
        res_pool_get(c, PC_MONO, &mono1, &cap);
        CHECK_MSG(F > 0.0 && fabs(f.x) > 1.0 && fabs(f.y) < 1e-6 * fabs(f.x) + 1e-6, "rcs +x: F %.3f f=(%.3f,%.3f)", F, f.x, f.y);
        {
            double dm = mono0 - mono1;
            double ispv = g_parts[P_RCS_QUAD].ispVac;
            double expect = F * dt / (ispv * 9.80665);
            CHECK_MSG(fabs(dm - expect) <= 0.02 * expect + 1e-6, "mono burnt %.6f vs F*dt/(Isp*g0) %.6f", dm, expect);
        }
        // the mirrored command gives the mirrored force and torque (one-sided nozzle: it does turn the craft)
        {
            double F2 = res_rcs(c, 0.0, dt, -1.0, 0.0, 0.0, &fm, &tqm);
            CHECK_MSG(fabs(F2 - F) <= 1e-6 * F && fabs(fm.x + f.x) <= 1e-6 * fabs(f.x) && fabs(fm.y - f.y) < 1e-3 && fabs(tqm + tq) <= 1e-3 * fabs(tq) + 1e-6,
                      "-x not the mirror of +x: F %.3f vs %.3f, f (%.3f,%.3f) vs (%.3f,%.3f), torque %.4f vs %.4f", F2, F, fm.x, fm.y, f.x, f.y, tqm, tq);
        }
        // run it dry: never negative, then no thrust
        for (k = 0; k < 200000; k++) {
            double m0, m1, Fk;
            Vec2d fk; double tk;
            res_pool_get(c, PC_MONO, &m0, &cap);
            Fk = res_rcs(c, 0.0, 0.5, frange(-1.0, 1.0), frange(-1.0, 1.0), frange(-1.0, 1.0), &fk, &tk);
            res_pool_get(c, PC_MONO, &m1, &cap);
            CHECK_MSG(m1 >= -1e-9 && m1 <= m0 + 1e-9 && isfinite(Fk) && isfinite(fk.x) && isfinite(fk.y) && isfinite(tk), "mono %g -> %g, F %g", m0, m1, Fk);
            if (m1 <= 1e-9) break;
        }
        {
            Vec2d fz; double tz;
            double Fz = res_rcs(c, 0.0, dt, 1.0, 1.0, 1.0, &fz, &tz);
            CHECK_MSG(Fz == 0.0 && fz.x == 0.0 && fz.y == 0.0 && tz == 0.0, "thrust %g with an empty mono tank", Fz);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// rest on the ground: a craft sitting on the pad / Moon with every engine off gains no energy
static void leg_lander(Craft *bp);

TEST(auphy_rest_on_ground_gains_nothing) {
    static Craft bp;
    int body, i, j, ci;
    for (body = 0; body < 2; body++) {
        double vmax = 0.0, amax = 0.0;
        if (body == 0) tf_ref2(&bp); else leg_lander(&bp);
        ci = tf_spawn(&s_w, &bp);
        if (body == 1) {
            tf_place(&s_w, ci, BODY_MOON, 0.5, 4.2, 1, 0.0, 0.0);
            for (j = 0; j < s_w.crafts[ci].nparts; j++)
                if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) { s_w.crafts[ci].parts[j].state |= PS_ACTIVE; s_w.crafts[ci].parts[j].anim = 1.0f; }
        }
        s_w.crafts[ci].sas = 0;
        for (i = 0; i < 60 * 40; i++) {
            const Craft *c = &s_w.crafts[ci];
            Vec2d vr = tf_rel_vel(&s_w, ci);
            world_step(&s_w, TF_DT);
            s_w.nevents = 0;
            if (i > 60 * 12) { if (v2d_len(vr) > vmax) vmax = v2d_len(vr); if (fabs(c->angv) > amax) amax = fabs(c->angv); }
        }
        CHECK_MSG(s_w.crafts[ci].alive, "body %d: craft at rest was destroyed", body);
        CHECK_MSG(vmax < 0.2 && amax < 0.05, "body %d: a craft at rest moves %.3f m/s, spins %.4f rad/s", body, vmax, amax);
    }
}

// ---------------------------------------------------------------------------------------------
// touchdown never creates energy: a lander dropped from rest at several heights and sites has, at every
// step, specific energy (v^2/2 + g*alt above terrain) no higher than it started with.
static void leg_lander(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, tf_find(bp, P_TANK_2x2), ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(bp);
}

TEST(auphy_touchdown_never_creates_energy) {
    static const double sites[] = { 0.3, 0.7, 1.1 };
    static const double drop[] = { 0.5, 2.0, 6.0, 12.0 };
    int si, di, i, j;
    for (si = 0; si < 3; si++) for (di = 0; di < 4; di++) {
        static Craft bp;
        int ci;
        double g, gm = g_bodies[BODY_MOON].gm, e0, worst = -1e9, rmax = 0.0;
        leg_lander(&bp);
        ci = tf_spawn(&s_w, &bp);
        tf_place(&s_w, ci, BODY_MOON, sites[si], 4.0 + drop[di], 1, 0.0, 0.0);
        for (j = 0; j < s_w.crafts[ci].nparts; j++)
            if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) { s_w.crafts[ci].parts[j].state |= PS_ACTIVE; s_w.crafts[ci].parts[j].anim = 1.0f; }
        g = g_bodies[BODY_MOON].gm / (g_bodies[BODY_MOON].radius * g_bodies[BODY_MOON].radius);
        {
            const Craft *c = &s_w.crafts[ci];
            Vec2d v = tf_rel_vel(&s_w, ci);
            e0 = 0.5 * v2d_dot(v, v) - gm / v2d_len(tf_rel_pos(&s_w, ci));
        }
        for (i = 0; i < 60 * 12; i++) {
            const Craft *c = &s_w.crafts[ci];
            Vec2d v;
            double e;
            world_step(&s_w, TF_DT);
            s_w.nevents = 0;
            if (!c->alive) break;
            v = tf_rel_vel(&s_w, ci);
            e = 0.5 * v2d_dot(v, v) - gm / v2d_len(tf_rel_pos(&s_w, ci)) - e0;
            if (e > worst) worst = e;
            if (fabs(c->angv) > rmax) rmax = fabs(c->angv);
        }
        CHECK_MSG(worst < 0.05 + 0.02 * g * (4.0 + drop[di]), "site %.1f drop %.1f m: energy rose by %.4f J/kg (g %.3f)", sites[si], drop[di], worst, g);
    }
}

// ---------------------------------------------------------------------------------------------
// crash threshold: damage never decreases with impact speed; a gentle touchdown breaks nothing; a fast one kills
static int damage_at(double vdown, int *alive) {
    static Craft bp;
    int ci, i, j, n0;
    leg_lander(&bp);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_MOON, 0.7, 6.0, 1, -vdown, 0.0);
    for (j = 0; j < s_w.crafts[ci].nparts; j++)
        if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) { s_w.crafts[ci].parts[j].state |= PS_ACTIVE; s_w.crafts[ci].parts[j].anim = 1.0f; }
    n0 = s_w.crafts[ci].nparts;
    for (i = 0; i < 60 * 8; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
    {
        int left = 0, k;
        double m = 0.0;
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) {
            const Craft *c = &s_w.crafts[k];
            int q;
            if (!c->alive) continue;
            for (q = 0; q < c->nparts; q++) if (part_alive(&c->parts[q])) left++;
            m += c->mass;
        }
        *alive = s_w.crafts[ci].alive;
        (void)m;
        return n0 - left;
    }
}

TEST(auphy_crash_damage_monotone_in_impact_speed) {
    double v;
    int prev = 0, alive, d;
    d = damage_at(0.0, &alive);
    CHECK_MSG(d == 0 && alive, "dropped from 6 m onto legs: %d parts lost", d);
    for (v = 0.0; v <= 60.0; v += 3.0) {
        d = damage_at(v, &alive);
        CHECK_MSG(d >= prev, "impact %.0f m/s lost %d parts, but a slower one lost %d", v, d, prev);
        if (d > prev) prev = d;
        if (v <= 1.0) CHECK_MSG(d == 0, "a %.0f m/s touchdown on deployed legs broke %d parts", v, d);
    }
    CHECK_MSG(prev >= 4, "a 60 m/s impact broke only %d parts", prev);
}

// A craft turned 180 deg the way dock_merge turns the far half (coordinates negated, Part.inv toggled) must
// feel exactly the turned force: F(turned, -v) = -F(original, v), same torque.
static void turn_180(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].x = -c->parts[i].x;
        c->parts[i].y = -c->parts[i].y;
        c->parts[i].inv ^= 1;
    }
    craft_recompute(c);
}

TEST(auphy_aero_turned_half_equals_rotated_craft) {
    int sh, k;
    for (sh = 0; sh < NSHAPES; sh++) {
        static Craft c1, c2;
        shape(&s_bp, sh);
        blueprint_spawn(&s_bp, &c1, 0.0, 1, 0);
        blueprint_spawn(&s_bp, &c2, 0.0, 1, 0);
        for (k = 0; k < c1.nparts; k++)
            if (g_parts[c1.parts[k].def].kind == PK_CHUTE && sh >= 3) {
                c1.parts[k].state |= PS_ACTIVE | PS_CHUTE_FULL; c1.parts[k].anim = 1.0f;
                c2.parts[k].state |= PS_ACTIVE | PS_CHUTE_FULL; c2.parts[k].anim = 1.0f;
            }
        turn_180(&c2);
        for (k = 0; k < 40; k++) {
            double ang = frange(-3.14159, 3.14159), sp = frange(20.0, 900.0), rho = frange(0.05, 1.2);
            Vec2d v = v2d(sp * sin(ang), sp * cos(ang)), vt = v2d(-v.x, -v.y);
            AeroOut a, b;
            double scale;
            aero_at(&c1, 0.0, v, rho, &a);
            aero_at(&c2, 0.0, vt, rho, &b);
            scale = v2d_len(a.force) + 1.0;
            CHECK_MSG(fabs(a.force.x + b.force.x) <= 2e-3 * scale && fabs(a.force.y + b.force.y) <= 2e-3 * scale,
                      "shape %d: turned craft force (%.2f,%.2f) vs rotated original (%.2f,%.2f) at air angle %.2f", sh, b.force.x, b.force.y, -a.force.x, -a.force.y, ang);
            CHECK_MSG(fabs(a.torque - b.torque) <= 2e-3 * (fabs(a.torque) + scale), "shape %d: turned craft torque %.2f vs %.2f", sh, b.torque, a.torque);
        }
    }
}
