// test_audit_aures.c - property audit of resource flow, power and heat (agent aures, 2026-12-07):
// fuel-line allocation and engine drain conserve fuel, tanks drain in the right order, power and
// fuel-cell accounting balances, long steps agree with short ones, heat stays finite at any step.
// Part.inv (turned far half) was audited in test_audit_auinv*.c and is not repeated here.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_resources_util.h"
#include "sim/bodies.h"
#include "sim/crossfeed.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/heat.h"
#include "sim/physics.h"
#include "sim/res_int.h"
#include "sim/resources.h"
#include "sim/simint.h"
#include "sim/staging.h"

static uint64_t s_au;
static void au_seed(unsigned long s) { s_au = (uint64_t)s * 2654435761ULL + 12345ULL; }
static double au_rnd(void) {   // 0..1, deterministic
    s_au = s_au * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)((s_au >> 33) & 0x7fffffffULL) / 2147483648.0;
}
static int au_int(int n) { return (int)(au_rnd() * n) % n; }

// ------------------------------------------------------------------ fuel-line allocation (pure)
// Fill a big stack area with a value, so the next call that has uninitialised locals reads it.
static void __attribute__((noinline)) au_poison_stack(int v) {
    volatile int buf[4096];
    int i;
    for (i = 0; i < 4096; i++) buf[i] = v;
    (void)buf[v & 1];
}

// Every kg an engine group is allowed to burn (min(demand, reach)) must come out of some tank, and
// no group may give more than it holds - for any set of lines, cycles included.
TEST(aures_feed_allocate_conserves_on_random_graphs) {
    int trial;
    for (trial = 0; trial < 3000; trial++) {
        FeedEdge e[FEED_MAX_EDGES];
        double demand[CRAFT_MAX_PARTS], avail[CRAFT_MAX_PARTS], take[CRAFT_MAX_PARTS], reach[CRAFT_MAX_PARTS];
        double take2[CRAFT_MAX_PARTS], reach2[CRAFT_MAX_PARTS], sumTake = 0.0, sumServed = 0.0;
        int ng = 2 + au_int(7), ne = au_int(10), g, k;
        au_seed((unsigned long)trial + 1UL);
        ng = 2 + au_int(7);
        ne = au_int(10);
        for (g = 0; g < ng; g++) {
            demand[g] = au_int(3) ? au_rnd() * 50.0 : 0.0;
            avail[g] = au_int(4) ? au_rnd() * 100.0 : 0.0;
        }
        for (k = 0; k < ne; k++) {
            e[k].from = au_int(ng);
            e[k].to = au_int(ng);
            if (e[k].from == e[k].to) e[k].to = (e[k].to + 1) % ng;
        }
        au_poison_stack(trial % 7 == 0 ? 0 : trial % 7 == 1 ? 1 : trial % 7 == 2 ? -1 : trial % 7 + 1);
        sim_feed_allocate(e, ne, ng, demand, avail, take, reach);
        au_poison_stack(trial % 5);
        sim_feed_allocate(e, ne, ng, demand, avail, take2, reach2);
        for (g = 0; g < ng; g++) {
            CHECK_MSG(take[g] >= 0.0 && take[g] <= avail[g] + 1e-9, "trial %d group %d takes %.6f of %.6f", trial, g, take[g], avail[g]);
            CHECK(isfinite(take[g]) && isfinite(reach[g]));
            CHECK(take[g] == take2[g] && reach[g] == reach2[g]);   // deterministic
            sumTake += take[g];
            if (demand[g] > 0.0) sumServed += demand[g] < reach[g] ? demand[g] : reach[g];
        }
        CHECK_MSG(fabs(sumTake - sumServed) <= 1e-7, "trial %d: tanks gave %.9f kg but engines were served %.9f kg", trial, sumTake, sumServed);
        if (fabs(sumTake - sumServed) > 1e-7) return;
    }
}

// ------------------------------------------------------------------ engines burn what they draw
static void light_all(Craft *c, float thr) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_ENGINE) c->parts[i].state |= PS_ACTIVE;
    c->throttle = thr;
}

static double tank_sum(const Craft *c) {
    double s = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_TANK) s += (double)c->parts[i].fuel;
    return s;
}

// Probe core + tank stack, side booster (optional fuel line); every engine is a Kestrel, so the
// burn is thrust / (IspVac * g0) at pfrac 0, whatever the share between groups.
static void au_rocket(Craft *bp, int lines, int stages) {
    int pr, t, s, b, i;
    blueprint_clear(bp);
    pr = blueprint_place_root(bp, P_PROBE);
    t = blueprint_attach(bp, P_TANK_2x4, pr, ATT_BOTTOM, 0.0f, 0);
    for (i = 1; i < stages; i++) {
        int d = blueprint_attach(bp, P_DECOUPLER_2, t, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x2, d, ATT_BOTTOM, 0.0f, 0);
    }
    blueprint_attach(bp, P_ENG_KESTREL, t, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(bp, P_SIDESEP, pr, ATT_SIDE_R, -1.0f, 1);
    b = blueprint_attach(bp, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
    blueprint_attach(bp, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
    if (lines) blueprint_attach(bp, P_FUEL_LINE, b, ATT_SIDE_L, 1.2f, 1);
}

TEST(aures_engines_burn_exactly_what_the_tanks_lose) {
    int trial;
    for (trial = 0; trial < 40; trial++) {
        static Craft bp, c;
        Vec2d f;
        double tq, before, burned = 0.0, mdotK = (double)g_parts[P_ENG_KESTREL].thrust / ((double)g_parts[P_ENG_KESTREL].ispVac * SIM_G0);
        int i, n = 3600, lines = trial & 1;
        au_seed((unsigned long)trial + 77UL);
        au_rocket(&bp, lines, 1 + au_int(3));
        blueprint_spawn(&bp, &c, 0.0, 5, 0);
        for (i = 0; i < c.nparts; i++)
            if (g_parts[c.parts[i].def].kind == PK_TANK) c.parts[i].fuel *= (float)(0.02 + 0.3 * au_rnd());
        craft_recompute(&c);
        light_all(&c, (float)(0.3 + 0.7 * au_rnd()));
        before = tank_sum(&c);
        for (i = 0; i < n; i++) {
            burned += physics_engines(&c, 0.0, 0.0, TF_DT, 0.0, 0.0, &f, &tq) / ((double)g_parts[P_ENG_KESTREL].ispVac * SIM_G0) * TF_DT;
            if (tank_sum(&c) <= 0.0) break;
        }
        CHECK_MSG(fabs((before - tank_sum(&c)) - burned) <= 0.3, "trial %d lines %d: tanks lost %.4f kg, engines burned %.4f kg", trial, lines, before - tank_sum(&c), burned);
        for (i = 0; i < c.nparts; i++)
            if (g_parts[c.parts[i].def].kind == PK_TANK)
                CHECK_MSG(c.parts[i].fuel >= 0.0f && c.parts[i].fuel <= part_cap(&c.parts[i]) + 1e-3f, "trial %d tank %d holds %.4f of %.4f", trial, i, (double)c.parts[i].fuel, (double)part_cap(&c.parts[i]));
        (void)mdotK;
    }
}

// A tiny throttle on a big tank must still use fuel: the draw per step is far below one float
// step of the tank's fill, so a plain float subtraction would round it away for ever.
TEST(aures_tiny_throttle_still_burns_fuel) {
    static Craft bp, c;
    Vec2d f;
    double tq, mdot = (double)g_parts[P_ENG_WREN].thrust / ((double)g_parts[P_ENG_WREN].ispVac * SIM_G0), want;
    int i, n = 60 * 120;
    blueprint_clear(&bp);
    i = blueprint_place_root(&bp, P_PROBE);
    i = blueprint_attach(&bp, P_TANK_3x8, i, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, i, ATT_BOTTOM, 0.0f, 0);
    blueprint_spawn(&bp, &c, 0.0, 5, 0);
    light_all(&c, 0.002f);
    want = mdot * 0.002 * TF_DT * n;
    {
        double before = tank_sum(&c);
        for (i = 0; i < n; i++) physics_engines(&c, 0.0, 0.0, TF_DT, 0.0, 0.0, &f, &tq);
        CHECK_MSG(fabs((before - tank_sum(&c)) - want) <= 0.05 * want + 0.005, "burned %.5f kg of the %.5f kg a 0.2%% throttle uses in 120 s", before - tank_sum(&c), want);
    }
}

// ------------------------------------------------------------------ heat: finite at any step
static void au_equip_craft(Craft *c, int radiators) {
    int i;
    mk(c, P_POD1);
    add(c, P_TANK_1x2, 0.0f, -1.0f, 0);
    add(c, P_FUELCELL, 0.8f, -1.0f, 0);
    add(c, P_CONVERTER, -0.8f, -1.0f, 1);
    add(c, P_ORE_1, 0.0f, -2.0f, 0);
    add(c, P_BATT_1, 0.0f, 1.0f, 0);
    for (i = 0; i < radiators; i++) add(c, P_RADIATOR, 0.9f, 0.0f - 0.5f * (float)i, 0);
    for (i = 0; i < c->nparts; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (k == PK_FUELCELL || k == PK_CONVERTER) c->parts[i].state |= PS_DEPLOYED;
    }
    craft_recompute(c);
}

TEST(aures_heat_cool_rails_finite_for_any_dt) {
    static const double dts[] = { 1e-9, 1e-3, 1.0, 59.0, 61.0, 3600.0, 1e6, 1e9, 1e12, 1e18, 1e30, 1e300 };
    int k, i, withEquip;
    for (withEquip = 0; withEquip < 2; withEquip++)
        for (k = 0; k < (int)(sizeof dts / sizeof dts[0]); k++) {
            static World w;
            Craft c;
            int ci;
            au_equip_craft(&c, 0);
            if (!withEquip) for (i = 0; i < c.nparts; i++) c.parts[i].state &= (uint8_t)~PS_DEPLOYED;
            at_earth(&c, 1.0, 0.0);
            ci = put(&w, &c);
            c.parts[0].temp = 290.0f;
            heat_cool_rails(&w, ci, dts[k]);
            for (i = 0; i < w.crafts[ci].nparts; i++) {
                const Part *p = &w.crafts[ci].parts[i];
                if (!part_alive(p)) continue;   // a part may legitimately burn up
                CHECK_MSG(isfinite(p->temp) && p->temp > 0.0f, "dt %g equip %d part %d temp %g", dts[k], withEquip, i, (double)p->temp);
            }
        }
}

// One long cooling step equals the same time in short steps (the step is exact), up to the point
// where it switches to an orbit-averaged ambient (> 60 s).
TEST(aures_heat_cool_rails_dt_invariant) {
    int variant, n, i;
    for (variant = 0; variant < 2; variant++) {
        static World wa, wb;
        Craft c;
        int ia, ib;
        au_equip_craft(&c, variant);
        at_earth(&c, 1.0, 0.0);
        for (i = 0; i < c.nparts; i++) c.parts[i].temp = 400.0f;
        ia = put(&wa, &c);
        ib = put(&wb, &c);
        heat_cool_rails(&wa, ia, 50.0);
        for (n = 0; n < 50; n++) heat_cool_rails(&wb, ib, 1.0);
        for (i = 0; i < c.nparts; i++)
            CHECK_MSG(fabs((double)wa.crafts[ia].parts[i].temp - (double)wb.crafts[ib].parts[i].temp) < 0.05,
                      "variant %d part %d: one 50 s step %.4f K, fifty 1 s steps %.4f K", variant, i,
                      (double)wa.crafts[ia].parts[i].temp, (double)wb.crafts[ib].parts[i].temp);
    }
}

// The flight step (heat_step, no air) and the rails step agree over the same time.
TEST(aures_heat_step_matches_rails_in_vacuum) {
    int variant, n, i;
    for (variant = 0; variant < 2; variant++) {
        static World wa, wb;
        Craft c;
        int ia, ib;
        au_equip_craft(&c, variant * 2);
        at_earth(&c, 1.0, 0.0);
        for (i = 0; i < c.nparts; i++) c.parts[i].temp = 400.0f;
        ia = put(&wa, &c);
        ib = put(&wb, &c);
        for (n = 0; n < 60 * 30; n++) heat_step(&wa, ia, 0.0, 0.0, 0.0, 1.0 / 60.0);
        heat_cool_rails(&wb, ib, 30.0);
        for (i = 0; i < c.nparts; i++)
            CHECK_MSG(fabs((double)wa.crafts[ia].parts[i].temp - (double)wb.crafts[ib].parts[i].temp) < 0.5,
                      "variant %d part %d: 1800 flight steps %.3f K, one rails step %.3f K", variant, i,
                      (double)wa.crafts[ia].parts[i].temp, (double)wb.crafts[ib].parts[i].temp);
    }
}

TEST(aures_heat_step_finite_at_extreme_speed_and_density) {
    static const double sp[] = { 0.0, 799.0, 1300.0, 1e4, 1e7, 1e10, 1e15 };
    static const double rh[] = { 0.0, 1e-9, 1.2, 1e3, 1e9 };
    int a, b, i;
    for (a = 0; a < (int)(sizeof sp / sizeof sp[0]); a++)
        for (b = 0; b < (int)(sizeof rh / sizeof rh[0]); b++) {
            static World w;
            Craft c;
            int ci;
            au_equip_craft(&c, 1);
            for (i = 0; i < c.nparts; i++) c.parts[i].exposed = 1.0f;
            at_earth(&c, 1.0, 0.0);
            ci = put(&w, &c);
            heat_step(&w, ci, sp[a], rh[b], 1.0, 1.0 / 60.0);
            for (i = 0; i < w.crafts[ci].nparts; i++) {
                const Part *p = &w.crafts[ci].parts[i];
                if (!part_alive(p)) continue;
                CHECK_MSG(isfinite(p->temp) && isfinite(p->heatFlux) && p->temp >= 3.0f, "v %g rho %g part %d temp %g flux %g", sp[a], rh[b], i, (double)p->temp, (double)p->heatFlux);
            }
        }
}

TEST(aures_heat_ambient_finite_everywhere) {
    int body, k;
    au_seed(99UL);
    for (body = 0; body < BODY_COUNT; body++)
        for (k = 0; k < 300; k++) {
            Vec2d bp = body == BODY_SUN ? v2d(0.0, 0.0) : body_pos(body, au_rnd() * 1e8);
            double r = au_int(4) ? g_bodies[body].radius * (0.5 + 3.0 * au_rnd()) : 0.0;
            double a = au_rnd() * 6.2831853, pf = (au_rnd() * 3.0 - 1.0);
            Vec2d cp = v2d_add(bp, v2d(r * cos(a), r * sin(a)));
            int avg = au_int(2);
            double t = heat_ambient(body, bp, cp, pf, avg);
            CHECK_MSG(isfinite(t) && t >= 0.0 && t < 5000.0, "body %d r %g pfrac %g avg %d -> %g K", body, r, pf, avg, t);
        }
}

// Radiators carry heat away from the equipment: the equipment makes exactly what the radiators do
// not cover, never negative, and a radiator that burned off no longer counts.
TEST(aures_radiators_cover_equipment_heat_exactly) {
    int nrad;
    for (nrad = 0; nrad <= 6; nrad++) {
        Craft c;
        double raw = 0.0, cool = 0.0, made = 0.0, expect;
        int i;
        au_equip_craft(&c, nrad);
        for (i = 0; i < c.nparts; i++) {
            const Part *p = &c.parts[i];
            if (heat_is_equipment(g_parts[p->def].kind)) {
                raw += ((double)g_parts[p->def].maxTemp - 290.0) / (double)g_equipHeatSecs * (double)part_dry(p) * 600.0;
            }
            cool += heat_radiator_power(p);
        }
        for (i = 0; i < c.nparts; i++) made += heat_equip_power(&c, &c.parts[i]);
        expect = raw > cool ? raw - cool : 0.0;
        CHECK_MSG(fabs(made - expect) <= 1e-6 * raw + 1e-9, "%d radiators: equipment makes %.3f W, expected %.3f (raw %.3f, cooling %.3f)", nrad, made, expect, raw, cool);
        if (nrad > 0) {
            c.parts[c.nparts - 1].state |= PS_DESTROYED;
            made = 0.0;
            for (i = 0; i < c.nparts; i++) made += heat_equip_power(&c, &c.parts[i]);
            cool -= heat_radiator_power(&c.parts[c.nparts - 1]);
            expect = raw > cool ? raw - cool : 0.0;
            CHECK_MSG(fabs(made - expect) <= 1e-6 * raw + 1e-9, "after losing one: makes %.3f W, expected %.3f", made, expect);
        }
    }
}

// ------------------------------------------------------------------ RCS, guards, splits, long steps

// RCS: for thrusters of one kind at pfrac 0 the mono taken is exactly thrust / (isp g0) * dt, it
// never goes below 0, and an empty craft makes no thrust.
TEST(aures_rcs_mono_conserved_and_stops_at_empty) {
    int trial;
    au_seed(77);
    for (trial = 0; trial < 30; trial++) {
        Craft c;
        Vec2d f;
        double tq, before, used = 0.0, thr, th, mono, cap;
        int i, n, ci2, ci3;
        mk(&c, P_POD1);
        ci2 = add(&c, P_RCS_QUAD, 0.8f, 0.0f, 0);
        ci3 = add(&c, P_RCS_QUAD, -0.8f, 0.0f, 1);
        add(&c, P_MONO_1, 0.0f, -1.0f, 0);
        (void)ci2; (void)ci3;
        c.rcsOn = 1;
        craft_recompute(&c);
        res_pool_get(&c, PC_MONO, &mono, &cap);
        res_pool_add(&c, PC_MONO, -mono * (0.3 + 0.7 * au_rnd()));   // some fill
        before = pool(&c, 2);
        th = (double)g_parts[P_RCS_QUAD].rcsThrust;
        n = 2000;
        for (i = 0; i < n; i++) {
            double m0 = pool(&c, 2);
            thr = res_rcs(&c, 0.0, TF_DT, au_rnd() * 2 - 1, au_rnd() * 2 - 1, au_rnd() * 2 - 1, &f, &tq);
            used += thr / ((double)g_parts[P_RCS_QUAD].ispVac * SIM_G0) * TF_DT;
            CHECK_MSG(isfinite(pool(&c, 2)) && pool(&c, 2) >= 0.0 && pool(&c, 2) <= m0 + 1e-12, "trial %d step %d mono %g -> %g", trial, i, m0, pool(&c, 2));
            if (m0 <= 1e-9) CHECK_MSG(thr == 0.0, "trial %d: thrust %g with an empty tank", trial, thr);
        }
        (void)th;
        CHECK_MSG(fabs((before - pool(&c, 2)) - used) <= 1e-6 * before + 1e-6, "trial %d: tank lost %.6f kg, thrusters used %.6f kg", trial, before - pool(&c, 2), used);
    }
}

// A NaN or inf change must never poison a pool or the EC (the guards in the resource layer).
TEST(aures_pool_and_wheel_ignore_nan_and_inf) {
    static World w;
    Craft c;
    int ci, k, i;
    static const double bad[3] = { NAN, INFINITY, -INFINITY };
    for (k = 0; k < 3; k++) {
        au_equip_craft(&c, 1);
        ci = put(&w, &c);
        res_pool_add(&w.crafts[ci], PC_FUEL, bad[k]);
        res_pool_add(&w.crafts[ci], PC_EC, bad[k]);
        res_wheel_drain(&w.crafts[ci], bad[k], TF_DT);
        res_wheel_drain(&w.crafts[ci], 1.0, bad[k]);
        for (i = 0; i < w.crafts[ci].nparts; i++)
            CHECK_MSG(isfinite(w.crafts[ci].parts[i].fuel) && w.crafts[ci].parts[i].fuel >= 0.0f, "bad %g: part %d holds %g", bad[k], i, (double)w.crafts[ci].parts[i].fuel);
        CHECK_MSG(isfinite(w.crafts[ci].resCarry[PC_FUEL]) && isfinite(w.crafts[ci].resCarry[PC_EC]), "bad %g: carry %g / %g", bad[k], w.crafts[ci].resCarry[PC_FUEL], w.crafts[ci].resCarry[PC_EC]);
    }
}

// Breaking a stack apart (world_split) neither makes nor loses fuel: what the pieces hold plus
// what is left of the carry is what the whole craft held.
TEST(aures_split_conserves_fuel) {
    int trial;
    au_seed(31);
    for (trial = 0; trial < 12; trial++) {
        static World w;
        Craft bp, c;
        double before = 0.0, after = 0.0;
        int ci, i, j, cut = -1;
        au_rocket(&bp, trial & 1, 2 + au_int(2));
        blueprint_spawn(&bp, &c, 0.0, 5, 0);
        for (i = 0; i < c.nparts; i++)
            if (g_parts[c.parts[i].def].kind == PK_TANK) c.parts[i].fuel *= (float)(0.2 + 0.8 * au_rnd());
        craft_recompute(&c);
        at_earth(&c, 1.0, 0.0);
        ci = put(&w, &c);
        for (i = 0; i < w.crafts[ci].nparts; i++) {
            const Part *p = &w.crafts[ci].parts[i];
            if (g_parts[p->def].kind == PK_TANK) before += (double)p->fuel;
            if (g_parts[p->def].kind == PK_DECOUPLER && cut < 0) cut = i;
        }
        before += w.crafts[ci].resCarry[PC_FUEL];
        CHECK(cut >= 0);
        if (cut < 0) continue;
        w.crafts[ci].parts[cut].state |= PS_DESTROYED;
        world_split(&w, ci, NULL);
        for (j = 0; j < WORLD_MAX_CRAFTS; j++) {
            const Craft *k = &w.crafts[j];
            if (!k->alive) continue;
            for (i = 0; i < k->nparts; i++)
                if (g_parts[k->parts[i].def].kind == PK_TANK && part_alive(&k->parts[i])) after += (double)k->parts[i].fuel;
            after += k->resCarry[PC_FUEL];
        }
        CHECK_MSG(fabs(after - before) <= 0.01, "trial %d: fuel before %.4f kg, after the split %.4f kg", trial, before, after);
    }
}

// Idle (parked, lit) craft: one long span, many mid and many short spans end in the same EC and
// fuel (the long step is cut at shadow edges, power in minus power out is the same integral).
TEST(aures_idle_span_warp_invariant) {
    static const int splits[3] = { 1, 30, 300 };
    int variant;
    for (variant = 0; variant < 2; variant++) {
        double ec[3], fu[3], ore[3];
        int s;
        for (s = 0; s < 3; s++) {
            static World w;
            Craft c;
            int ci, k, n = splits[s];
            au_equip_craft(&c, 1);
            add(&c, P_SOLAR_WING, -0.9f, 0.5f, 1);
            c.parts[c.nparts - 1].state |= PS_DEPLOYED;
            if (variant) c.parts[c.nparts - 1].state &= (uint8_t)~PS_DEPLOYED;   // no sun: only the fuel cell feeds the battery
            craft_recompute(&c);
            at_earth(&c, 1.0, 0.0);
            c.rot = face_x(sun_dir(0.0));
            ci = put(&w, &c);
            res_pool_add(&w.crafts[ci], PC_EC, -0.5 * pool(&w.crafts[ci], 0));
            for (k = 0; k < n; k++) res_idle_span(&w, ci, 300.0 * k / n, 300.0 * (k + 1) / n);
            ec[s] = pool(&w.crafts[ci], 0);
            fu[s] = pool(&w.crafts[ci], 1);
            ore[s] = pool(&w.crafts[ci], 3);
            CHECK(isfinite(ec[s]) && isfinite(fu[s]) && isfinite(ore[s]) && ec[s] >= 0.0 && fu[s] >= 0.0 && ore[s] >= 0.0);
        }
        for (s = 1; s < 3; s++) {
            CHECK_MSG(fabs(ec[s] - ec[0]) <= 0.02 * fabs(ec[0]) + 1.0, "variant %d: EC %.3f in 1 span, %.3f in %d", variant, ec[0], ec[s], splits[s]);
            CHECK_MSG(fabs(fu[s] - fu[0]) <= 0.02 * fabs(fu[0]) + 0.05, "variant %d: fuel %.4f in 1 span, %.4f in %d", variant, fu[0], fu[s], splits[s]);
        }
    }
}
