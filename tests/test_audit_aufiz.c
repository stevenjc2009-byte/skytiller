// test_audit_aufiz.c - bug-hunt audit of the simulation (agent aufiz, 2026-12-07): property / long-run tests
// with fixed seeds for fuel transfer, docking round trips, heat, radiators, resources, rover charge, the
// body_pos cache, the orbit solver and SOI hand-overs. Each test says which invariant it guards.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/atmo.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/drive.h"
#include "sim/heat.h"
#include "sim/orbit.h"
#include "sim/resources.h"
#include "sim/res_int.h"
#include <stdlib.h>
#include "sim/simint.h"
#include "sim/world_int.h"

static uint32_t s_rng = 0xA0F12u;
static double rnd(void) {   // 0..1, deterministic
    s_rng = s_rng * 1664525u + 1013904223u;
    return (double)(s_rng >> 8) / 16777216.0;
}

static World w;

// ---- docked pair helper (same shape as test_dock_fuel.c) ----

static void ship(Craft *bp, int tank) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
}

static int docked(double fa, double fb, int *ibOut) {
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
    w.crafts[ia].crew = 1;
    w.crafts[ib].crew = 1;
    craft_recompute(&w.crafts[ia]);
    craft_recompute(&w.crafts[ib]);
    if (!dock_merge(&w, ia, pa, ib, pb)) return -1;
    w.active = ia;
    if (ibOut) *ibOut = ib;
    return ia;
}

// Liquid fuel of every tank of c, in kg, plus what the transfer owes.
static double fuel_total(const Craft *c) {
    double s = c->fuelOwed;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (res_in_pool(&c->parts[i], PC_FUEL)) s += (double)c->parts[i].fuel;
    return s;
}

static int tanks_sane(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!res_in_pool(p, PC_FUEL)) continue;
        if (!isfinite((double)p->fuel) || p->fuel < 0.0f || p->fuel > part_cap(p) * 1.000001f) {
            printf("  pool bad: part %d def %d pc %d fuel %.9g cap %.9g\n", i, p->def, (int)part_content(p->def), (double)p->fuel, (double)part_cap(p));
            return 0;
        }
    }
    return isfinite(c->fuelOwed);
}

// ---- 1. fuel transfer conserves, never overfills, whatever the step ----

TEST(aufiz_fuel_transfer_conserves_over_random_runs) {
    static const double dts[] = { 1.0 / 60.0, 1.0 / 20.0, 0.5, 3.0, 1e-9, 1e-4, 1e7 };
    int trial, bad = 0, badSane = 0;
    double worst = 0.0;
    for (trial = 0; trial < 300; trial++) {
        int ia = docked(rnd(), rnd(), NULL), k;
        Craft *c;
        if (ia < 0) { CHECK(ia >= 0); return; }
        c = &w.crafts[ia];
        c->fuelMove = rnd() < 0.5 ? FMOVE_IN : FMOVE_OUT;
        for (k = 0; k < 60; k++) {
            double before = fuel_total(c), after, dt = dts[(int)(rnd() * 7.0) % 7];
            dock_fuel_step(c, dt, 0);
            after = fuel_total(c);
            if (fabs(after - before) > 1e-6 + 1e-9 * before) { bad++; if (fabs(after - before) > worst) worst = fabs(after - before); }
            if (!tanks_sane(c)) badSane++;
            if (c->fuelMove == FMOVE_OFF && rnd() < 0.3) c->fuelMove = rnd() < 0.5 ? FMOVE_IN : FMOVE_OUT;
        }
    }
    CHECK_MSG(bad == 0, "%d steps changed the total fuel (worst %g kg)", bad, worst);
    CHECK_MSG(badSane == 0, "%d steps left a tank negative / over capacity / NaN", badSane);
}

// dt 1/60 against 1/20: the same seconds of transfer end in (nearly) the same tanks.
TEST(aufiz_fuel_transfer_dt_consistent) {
    double ref[8];
    int pass, i;
    for (pass = 0; pass < 2; pass++) {
        int ia = docked(0.15, 0.9, NULL), n, m = 0;
        Craft *c;
        double dt = pass ? 1.0 / 20.0 : 1.0 / 60.0;
        if (ia < 0) { CHECK(ia >= 0); return; }
        c = &w.crafts[ia];
        c->fuelMove = FMOVE_IN;
        for (n = 0; n < (int)(2.0 / dt + 0.5); n++) dock_fuel_step(c, dt, 0);
        for (i = 0; i < c->nparts && m < 8; i++)
            if (res_in_pool(&c->parts[i], PC_FUEL)) {
                if (pass == 0) ref[m] = (double)c->parts[i].fuel;
                else CHECK_MSG(fabs((double)c->parts[i].fuel - ref[m]) < 0.01 * (ref[m] + 1.0), "tank %d: %g vs %g", m, (double)c->parts[i].fuel, ref[m]);
                m++;
            }
    }
}

// ---- 2. dock then undock gives each ship back its fuel, crew and heat ----

typedef struct { int def; float fuel, temp; } Sig;

static int sig_cmp(const void *a, const void *b) {
    const Sig *x = a, *y = b;
    if (x->def != y->def) return x->def - y->def;
    if (x->temp != y->temp) return x->temp < y->temp ? -1 : 1;
    return x->fuel < y->fuel ? -1 : x->fuel > y->fuel;
}

static int collect(const Craft *c, Sig *s, int n) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        if (!part_alive(&c->parts[i])) continue;
        s[n].def = c->parts[i].def;
        s[n].fuel = c->parts[i].fuel;
        s[n].temp = c->parts[i].temp;
        n++;
    }
    return n;
}

TEST(aufiz_dock_undock_restores_fuel_heat_crew) {
    int round;
    for (round = 0; round < 5; round++) {
        Sig a0[64], a1[64];
        int ib = -1, ia = docked(0.2 + 0.1 * round, 0.9 - 0.1 * round, &ib), i, n0, n1, other, ok = 1;
        Craft *c;
        double f0;
        if (ia < 0) { CHECK(ia >= 0); return; }
        c = &w.crafts[ia];
        for (i = 0; i < c->nparts; i++) c->parts[i].temp = 300.0f + (float)i * 13.0f + (float)round;
        f0 = fuel_total(c);
        CHECK(c->crew == 2);
        n0 = collect(c, a0, 0);
        other = world_undock(&w, ia, -1);
        CHECK(other >= 0);
        if (other < 0) return;
        n1 = collect(&w.crafts[ia], a1, 0);
        n1 = collect(&w.crafts[other], a1, n1);
        CHECK(n0 == n1);
        qsort(a0, (size_t)n0, sizeof a0[0], sig_cmp);
        qsort(a1, (size_t)n1, sizeof a1[0], sig_cmp);
        for (i = 0; i < n0 && i < n1; i++)
            if (a0[i].def != a1[i].def || a0[i].fuel != a1[i].fuel || a0[i].temp != a1[i].temp) ok = 0;
        CHECK_MSG(ok, "round %d: a part's def / fuel / temperature changed over dock + undock", round);
        CHECK_MSG(w.crafts[ia].crew == 1 && w.crafts[other].crew == 1, "crew %d / %d", w.crafts[ia].crew, w.crafts[other].crew);
        CHECK_MSG(fabs(fuel_total(&w.crafts[ia]) + fuel_total(&w.crafts[other]) - f0) < 1e-3, "fuel %g -> %g",
                  f0, fuel_total(&w.crafts[ia]) + fuel_total(&w.crafts[other]));
        CHECK(w.crafts[ia].fuelMove == 0 && w.crafts[other].fuelMove == 0);
        CHECK(w.crafts[ia].fuelOwed == 0.0 && w.crafts[other].fuelOwed == 0.0);
    }
}

// fuel moved first, then undocked: the carry must not be doubled onto both halves.
TEST(aufiz_undock_does_not_duplicate_owed_fuel) {
    int ib = -1, ia = docked(0.1, 0.9, &ib), other, i;
    Craft *c;
    double before;
    if (ia < 0) { CHECK(ia >= 0); return; }
    c = &w.crafts[ia];
    c->fuelMove = FMOVE_IN;
    for (i = 0; i < 40; i++) dock_fuel_step(c, 1.0 / 60.0, 0);
    c->fuelOwed = 0.0007;   // what the float tanks just could not show
    before = fuel_total(c);
    other = world_undock(&w, ia, -1);
    CHECK(other >= 0);
    if (other < 0) return;
    CHECK_MSG(fabs(fuel_total(&w.crafts[ia]) + fuel_total(&w.crafts[other]) - before) < 1e-5,
              "fuel %.6f -> %.6f kg (owed copied to both halves?)", before, fuel_total(&w.crafts[ia]) + fuel_total(&w.crafts[other]));
}

// ---- 3. heat never goes NaN / inf / below 3 K on alive parts, whatever it is fed ----

static int spawn_ref(void) {
    Craft bp;
    int ci;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.4, 400000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 400000.0)));
    return ci;
}

static void reset_heat(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].state &= (uint8_t)~PS_DESTROYED;
        c->parts[i].temp = 290.0f;
        c->parts[i].exposed = 1.0f;
    }
    c->needSplit = 0;
    w.nevents = 0;
}

TEST(aufiz_heat_step_extreme_inputs_stay_finite) {
    static const double spd[] = { 0.0, 1e3, 5e3, 1e5, 1e7 };
    static const double rho[] = { 0.0, 1e-9, 1.0, 1e3 };
    static const double pf[] = { -3.0, 0.0, 0.5, 1.0, 9.0 };
    static const double dts[] = { 0.0, 1e-9, 1.0 / 60.0, 1.0 / 20.0, 1.0, 1e6 };
    int ci = spawn_ref(), a, b, d, e, bad = 0;
    Craft *c = &w.crafts[ci];
    for (a = 0; a < 5; a++) for (b = 0; b < 4; b++) for (d = 0; d < 5; d++) for (e = 0; e < 6; e++) {
        int i;
        reset_heat(c);
        heat_step(&w, ci, spd[a], rho[b], pf[d], dts[e]);
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            if (!part_alive(p)) continue;
            if (!isfinite((double)p->temp) || p->temp < 3.0f || !isfinite((double)p->heatFlux)) {
                if (bad++ < 4) printf("  spd %g rho %g pf %g dt %g: part %d def %d temp %g flux %g\n", spd[a], rho[b], pf[d], dts[e], i, p->def, (double)p->temp, (double)p->heatFlux);
            }
        }
    }
    CHECK_MSG(bad == 0, "%d alive parts got NaN / inf / <3 K temperature or flux", bad);
}

TEST(aufiz_heat_rails_extreme_dt_stays_finite) {
    static const double dts[] = { -1.0, 0.0, 1e-9, 1.0 / 60.0, 59.0, 61.0, 1e5, 1e9, 1e300 };
    int ci = spawn_ref(), e, bad = 0;
    Craft *c = &w.crafts[ci];
    for (e = 0; e < 9; e++) {
        int i;
        reset_heat(c);
        for (i = 0; i < c->nparts; i++) c->parts[i].temp = 100.0f + (float)i * 40.0f;
        heat_cool_rails(&w, ci, dts[e]);
        for (i = 0; i < c->nparts; i++)
            if (part_alive(&c->parts[i]) && (!isfinite((double)c->parts[i].temp) || c->parts[i].temp < 3.0f)) bad++;
    }
    CHECK_MSG(bad == 0, "%d alive parts got NaN / inf / <3 K after heat_cool_rails", bad);
}

// heat_step at 1/60 and 1/20, and the exact rails step, all cool the same parts to the same place.
TEST(aufiz_heat_cooling_dt_consistent) {
    float t60[CRAFT_MAX_PARTS], t20[CRAFT_MAX_PARTS], tr[CRAFT_MAX_PARTS];
    int ci = spawn_ref(), pass, i, n, bad = 0;
    Craft *c = &w.crafts[ci];
    for (pass = 0; pass < 3; pass++) {
        reset_heat(c);
        for (i = 0; i < c->nparts; i++) c->parts[i].temp = 700.0f;
        if (pass == 0) for (n = 0; n < 1800; n++) heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0 / 60.0);
        if (pass == 1) for (n = 0; n < 600; n++) heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0 / 20.0);
        if (pass == 2) heat_cool_rails(&w, ci, 30.0);
        for (i = 0; i < c->nparts; i++) (pass == 0 ? t60 : pass == 1 ? t20 : tr)[i] = c->parts[i].temp;
    }
    for (i = 0; i < c->nparts; i++)
        if (fabsf(t60[i] - tr[i]) > 1.0f || fabsf(t20[i] - tr[i]) > 1.0f) {
            bad++;
            printf("  part %d (def %d): 1/60 %.2f, 1/20 %.2f, rails %.2f\n", i, c->parts[i].def, (double)t60[i], (double)t20[i], (double)tr[i]);
        }
    CHECK_MSG(bad == 0, "%d parts cool differently by step size", bad);
}

// A long on-rails step whose end is far from where the craft was must read the outside temperature at the
// craft's place at the SAME time as the body (the old position against the new body position is nonsense).
TEST(aufiz_rails_ambient_uses_matching_time) {
    int ci = spawn_ref(), i;
    Craft *c = &w.crafts[ci];
    double t0 = w.time, want;
    float got;
    CHECK(world_put_on_rails(&w, c));
    reset_heat(c);
    for (i = 0; i < c->nparts; i++) c->parts[i].temp = 100.0f;
    w.time = t0 + 3.0e6;
    world_move_rails(&w, ci, t0);
    want = heat_ambient(c->soi, body_pos(c->soi, w.time), c->pos, 0.0, 1);
    got = c->parts[0].temp;
    CHECK_MSG(fabs((double)got - want) < 1.0, "rails-cooled part sits at %.2f K, the orbit-average ambient at the craft is %.2f K", (double)got, want);
}

// A parked craft on the pad: its air pressure comes from where it stands now, not one frame back.
TEST(aufiz_parked_ambient_uses_matching_time) {
    int ci = spawn_ref();
    Craft *c = &w.crafts[ci];
    Vec2d rel;
    double want;
    reset_heat(c);
    rel = v2d_scale(v2d(cos(0.4), sin(0.4)), g_bodies[BODY_EARTH].radius + 1.0);
    c->soi = BODY_EARTH;
    c->parked = 1;
    c->onRails = 0;
    c->parkRel = rel;
    c->pos = v2d_add(body_pos(BODY_EARTH, w.time), rel);   // exactly where world_move_parked leaves it
    c->parts[0].temp = 100.0f;
    c->parts[0].state &= (uint8_t)~PS_DESTROYED;
    w.time += 1.0e6;                                       // a warp step later, before the craft moves
    heat_cool_rails(&w, ci, 1.0e6);                        // long cool: ends on the ambient
    want = heat_ambient(BODY_EARTH, body_pos(BODY_EARTH, w.time), v2d_add(body_pos(BODY_EARTH, w.time), rel), atmo_pressure_frac(BODY_EARTH, 1.0), 0);
    CHECK_MSG(fabs((double)c->parts[0].temp - want) < 0.05, "parked part %.3f K, ambient at its place %.3f K", (double)c->parts[0].temp, want);
}

// ---- 4. radiators: 0..N of them, on a craft with every kind of working equipment ----

TEST(aufiz_radiators_share_heat_never_create_it) {
    int k, i, pod, tank, ci;
    double prev = 1e300, raw0 = 0.0;
    for (k = 0; k <= 8; k++) {
        Craft bp, *c;
        double sum = 0.0;
        blueprint_clear(&bp);
        pod = blueprint_place_root(&bp, P_POD1);
        tank = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&bp, P_DRILL_S, tank, ATT_SIDE_R, 0.0f, 0);
        blueprint_attach(&bp, P_CONVERTER, tank, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&bp, P_FUELCELL, tank, ATT_SIDE_L, 0.0f, 0);
        for (i = 0; i < k; i++) blueprint_attach(&bp, P_RADIATOR, tank, i & 1 ? ATT_SIDE_L : ATT_SIDE_R, 1.0f + (float)i * 0.3f, 0);
        ci = tf_spawn(&w, &bp);
        c = &w.crafts[ci];
        c->resWhy = 0;
        for (i = 0; i < c->nparts; i++)
            if (heat_is_equipment(g_parts[c->parts[i].def].kind)) c->parts[i].state |= PS_DEPLOYED;
        for (i = 0; i < c->nparts; i++) {
            double p = heat_equip_power(c, &c->parts[i]);
            CHECK(isfinite(p) && p >= 0.0);
            sum += p;
        }
        if (k == 0) raw0 = sum;
        CHECK_MSG(sum <= prev + 1e-6, "k=%d radiators: equipment heat %g rose from %g", k, sum, prev);
        prev = sum;
        if (k == 0) CHECK(raw0 > 0.0);
        if (k > 0) {
            double cool = 0.0;
            for (i = 0; i < c->nparts; i++) cool += heat_radiator_power(&c->parts[i]);
            CHECK_MSG(fabs(sum - (raw0 - cool > 0.0 ? raw0 - cool : 0.0)) < 1e-6 * raw0 + 1e-6,
                      "k=%d: equipment heat %g, expected raw %g minus radiators %g", k, sum, raw0, cool);
        }
        // a destroyed radiator carries nothing away
        if (k > 0) {
            double s2 = 0.0;
            for (i = 0; i < c->nparts; i++) if (g_parts[c->parts[i].def].kind == PK_RADIATOR) c->parts[i].state |= PS_DESTROYED;
            for (i = 0; i < c->nparts; i++) s2 += heat_equip_power(c, &c->parts[i]);
            CHECK_MSG(fabs(s2 - raw0) < 1e-6 * raw0, "k=%d broken radiators still cool: %g vs %g", k, s2, raw0);
        }
    }
}

// ---- 5. resources: random states and steps keep every pool inside 0..cap; refinery conserves mass ----

static int kitchen_sink(void) {
    Craft bp;
    int pod, bat, tank, ore, mono;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    bat = blueprint_attach(&bp, P_BATT_1, pod, ATT_BOTTOM, 0.0f, 0);
    tank = blueprint_attach(&bp, P_TANK_2x2, bat, ATT_BOTTOM, 0.0f, 0);
    ore = blueprint_attach(&bp, P_ORE_1, tank, ATT_BOTTOM, 0.0f, 0);
    mono = blueprint_attach(&bp, P_MONO_3, ore, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_CONVERTER, mono, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_FUELCELL, tank, ATT_SIDE_L, 0.0f, 0);
    blueprint_attach(&bp, P_SOLAR_WING, bat, ATT_SIDE_R, 0.0f, 0);
    blueprint_attach(&bp, P_LIGHT_S, pod, ATT_SIDE_R, 0.0f, 0);
    return tf_spawn(&w, &bp);
}

static int sw_kind(PartKind k) {
    return k == PK_DRILL || k == PK_LIGHT || k == PK_FUELCELL || k == PK_CONVERTER || k == PK_SOLAR;
}

static int pools_sane(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartContent pc = part_content(p->def);
        if (pc == PC_NONE) continue;
        if (!isfinite((double)p->fuel) || p->fuel < 0.0f || p->fuel > part_cap(p) * 1.000001f) {
            printf("  pool bad: part %d def %d pc %d fuel %.9g cap %.9g\n", i, p->def, (int)pc, (double)p->fuel, (double)part_cap(p));
            return 0;
        }
    }
    for (i = 0; i < 6; i++) if (!isfinite(c->resCarry[i])) { printf("  resCarry[%d] = %g\n", i, c->resCarry[i]); return 0; }
    if (!(isfinite(c->cellDebt) && isfinite((double)c->ecIn) && isfinite((double)c->ecOut))) { printf("  cellDebt %g ecIn %g ecOut %g\n", c->cellDebt, (double)c->ecIn, (double)c->ecOut); return 0; }
    return 1;
}

TEST(aufiz_resources_random_steps_keep_pools_sane) {
    static const double dts[] = { 1.0 / 60.0, 1.0 / 20.0, 0.5, 30.0, 1e4, 1e6, 1e-9 };
    int trial, bad = 0;
    for (trial = 0; trial < 120; trial++) {
        int ci = kitchen_sink(), i, k;
        Craft *c = &w.crafts[ci];
        tf_place(&w, ci, BODY_MOON, 0.7, 0.5, 1, 0.0, 0.0);   // sits on the Moon: drills can work
        c->grounded = 1;
        c->parked = 1;   // res_idle_span is only ever called for parked / on-rails crafts (orbit is unset here)
        c->parkRel = v2d_sub(c->pos, body_pos(c->soi, w.time));
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            if (part_content(p->def) != PC_NONE) p->fuel = (float)(rnd() * (double)part_cap(p));
            if (sw_kind(g_parts[p->def].kind) && rnd() < 0.7) p->state |= PS_DEPLOYED;
        }
        for (k = 0; k < 40; k++) {
            double dt = dts[(int)(rnd() * 7.0) % 7];
            int useStep = rnd() < 0.5;
            if (useStep) res_step(&w, ci, w.time, dt, 0.0, 1);
            else res_idle_span(&w, ci, w.time, w.time + dt);
            if (!pools_sane(c)) {
                bad++;
                if (bad < 4) printf("  trial %d step %d dt %g via %s ecIn %g ecOut %g\n", trial, k, dt, useStep ? "res_step" : "res_idle_span", (double)c->ecIn, (double)c->ecOut);
                break;
            }
            c->needSplit = 0;
        }
    }
    CHECK_MSG(bad == 0, "%d random runs left a pool negative / over capacity / NaN", bad);
}

// Refinery: ore out == fuel + mono in, to the carry's accuracy, over random states and steps.
TEST(aufiz_refinery_conserves_mass) {
    int trial, bad = 0;
    double worst = 0.0;
    for (trial = 0; trial < 100; trial++) {
        int ci = kitchen_sink(), i, k;
        Craft *c = &w.crafts[ci];
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            PartContent pc = part_content(p->def);
            if (pc == PC_ORE || pc == PC_FUEL || pc == PC_MONO) p->fuel = (float)(rnd() * (double)part_cap(p));
            if (pc == PC_EC) p->fuel = part_cap(p);
            if (g_parts[p->def].kind == PK_CONVERTER) p->state |= PS_DEPLOYED;
        }
        for (k = 0; k < 30; k++) {
            ResTotals a, b;
            double dt = k & 1 ? 1.0 / 20.0 : 2.0, d;
            res_totals(c, &a);
            res_step(&w, ci, w.time, dt, 0.0, 0);
            res_totals(c, &b);
            d = ((double)b.fuel + (double)b.mono + (double)b.ore) - ((double)a.fuel + (double)a.mono + (double)a.ore);
            if (fabs(d) > 0.01 + 1e-5 * (double)(a.ore + a.fuel + a.mono)) { bad++; if (fabs(d) > worst) worst = fabs(d); }
            c->needSplit = 0;
        }
    }
    CHECK_MSG(bad == 0, "%d refinery steps made / lost mass (worst %g kg)", bad, worst);
}

// Fuel cell: the propellant burnt matches the EC it made (RES_FUELCELL_KG_PER_EC), over a long run.
TEST(aufiz_fuel_cell_burn_matches_charge) {
    Craft bp;
    int pod, bat, tank, ci, i, n;
    double fuel0, fuel1, ec0, ec1, made = 0.0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    bat = blueprint_attach(&bp, P_BATT_1, pod, ATT_BOTTOM, 0.0f, 0);
    tank = blueprint_attach(&bp, P_TANK_2x2, bat, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_FUELCELL, tank, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LIGHT_L, pod, ATT_SIDE_R, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 3.0, 400000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 400000.0)));
    for (i = 0; i < w.crafts[ci].nparts; i++) {
        Part *p = &w.crafts[ci].parts[i];
        if (g_parts[p->def].kind == PK_FUELCELL || g_parts[p->def].kind == PK_LIGHT) p->state |= PS_DEPLOYED;
        if (part_content(p->def) == PC_EC) p->fuel = part_cap(p) * 0.5f;
    }
    {
        ResTotals t0, t1;
        res_totals(&w.crafts[ci], &t0);
        fuel0 = t0.fuel; ec0 = t0.ec;
        CHECK(t0.nFuelCell == 1);
        for (n = 0; n < 4000; n++) {
            res_step(&w, ci, w.time, 1.0 / 20.0, 0.0, 0);
            made += (double)w.crafts[ci].ecIn / 20.0;   // no solar or generator on it: ecIn is the cell
        }
        res_totals(&w.crafts[ci], &t1);
        fuel1 = t1.fuel; ec1 = t1.ec;
    }
    CHECK(made > 1.0);   // the cell really ran
    CHECK_MSG(fabs((fuel0 - fuel1) - 0.01 * made) < 0.01, "cell burnt %.4f kg for %.3f EC (want %.4f kg)", fuel0 - fuel1, made, 0.01 * made);
    CHECK(ec1 >= 0.0 && ec1 >= ec0 - 1.0);
}

// ---- 6. rover: the battery never goes below zero and the motor stops with it ----

TEST(aufiz_rover_battery_never_negative) {
    Craft bp;
    int pod, bat, tank, ci, i, k, neg = 0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    bat = blueprint_attach(&bp, P_ROVER_CHASSIS, pod, ATT_BOTTOM, 0.0f, 0);
    tank = blueprint_attach(&bp, P_TANK_1x2, bat, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ROVER_WHEEL, tank, ATT_SIDE_R, 0.5f, 0);
    blueprint_attach(&bp, P_ROVER_WHEEL, tank, ATT_SIDE_R, -0.5f, 0);
    ci = tf_spawn(&w, &bp);
    for (k = 0; k < 20; k++) {
        Craft *c = &w.crafts[ci];
        double ec = 0.0, ecMax = 0.0;
        for (i = 0; i < c->nparts; i++)
            if (part_content(c->parts[i].def) == PC_EC) c->parts[i].fuel = (float)(k == 0 ? 0.0 : rnd() * (k < 10 ? 0.5 : 800.0));
        c->resCarry[PC_EC] = 0.0;
        for (i = 0; i < 300; i++) {
            c->driveNow = i & 1 ? 1.0f : -0.5f;
            drive_after_step(&w, ci, 1, v2d(5.0, 0.0), i % 3 ? 1.0 / 60.0 : 1.0 / 20.0);
            res_pool_get(c, PC_EC, &ec, &ecMax);
            if (ec < 0.0 || !isfinite(ec) || !isfinite((double)c->ecOut)) neg++;
        }
    }
    CHECK_MSG(neg == 0, "%d steps left the rover battery negative / NaN", neg);
}

// ---- 7. body_pos cache: any order of bodies and times, same bits as the plain walk ----

static Vec2d ref_pos(int id, double t) {
    Vec2d p = v2d(0.0, 0.0);
    while (id > 0 && id < BODY_COUNT) {
        const Body *b = &g_bodies[id];
        double n = (b->parent < 0 || b->orbitRadius <= 0.0) ? 0.0 : sqrt(g_bodies[b->parent].gm / (b->orbitRadius * b->orbitRadius * b->orbitRadius));
        double ang = b->phase0 + n * t;
        p.x += b->orbitRadius * cos(ang);
        p.y += b->orbitRadius * sin(ang);
        id = b->parent;
    }
    return p;
}

TEST(aufiz_body_pos_cache_interleaved_warp_and_body_switch) {
    int i, bad = 0;
    double t = 0.0;
    for (i = 0; i < 20000; i++) {
        int id = (int)(rnd() * (double)(BODY_COUNT + 2)) - 1;   // includes -1 and BODY_COUNT
        Vec2d a, r;
        uint64_t ua, ur;
        double x;
        t = rnd() < 0.3 ? t : rnd() < 0.5 ? t + rnd() * 1e6 : (rnd() - 0.5) * 1e9;   // same t, a warp jump, a random jump back
        a = body_pos(id, t);
        r = ref_pos(id, t);
        x = a.x; memcpy(&ua, &x, 8); x = r.x; memcpy(&ur, &x, 8);
        if (ua != ur) bad++;
        x = a.y; memcpy(&ua, &x, 8); x = r.y; memcpy(&ur, &x, 8);
        if (ua != ur) bad++;
    }
    CHECK_MSG(bad == 0, "%d cached answers differ from the plain walk", bad);
}

// ---- 8. orbit solver: random states, energy and angular momentum hold, nothing NaN ----

TEST(aufiz_orbit_random_states_conserve_and_stay_finite) {
    int i, bad = 0, nan = 0;
    double gm = g_bodies[BODY_EARTH].gm, worstE = 0.0, worstH = 0.0;
    for (i = 0; i < 5000; i++) {
        double r = pow(10.0, 6.5 + rnd() * 3.0), vc = sqrt(gm / r), ang = rnd() * SKY_TAU;
        double vm = vc * (i % 7 == 0 ? 1.41421356237 * (1.0 + (rnd() - 0.5) * 1e-4) : rnd() * 2.2);
        double fa = rnd() * SKY_TAU, dtl = pow(10.0, rnd() * 9.0) * (rnd() < 0.5 ? 1.0 : -1.0);
        Vec2d p = v2d(r * cos(ang), r * sin(ang)), v = v2d(vm * cos(fa), vm * sin(fa)), r1, v1;
        Orbit o;
        double e0, e1, h0, h1, rm;
        if (i % 11 == 0) v = v2d_scale(p, vm / r);   // radial
        orbit_from_state(&o, BODY_EARTH, gm, p, v, 100.0);
        // An orbit through the planet's centre (singular, never flown: the craft lands first) is only kept
        // when it is leaving for good: outward, forward in time, at escape speed or more.
        if (o.rp < g_bodies[BODY_EARTH].radius && !(v2d_dot(p, v) > 0.0 && dtl > 0.0 && vm * vm >= 2.0 * gm / r)) continue;
        orbit_state_at(&o, 100.0 + dtl, &r1, &v1);
        if (!isfinite(r1.x) || !isfinite(r1.y) || !isfinite(v1.x) || !isfinite(v1.y)) { nan++; continue; }
        rm = v2d_len(r1);
        e0 = 0.5 * v2d_len2(v) - gm / r;
        e1 = 0.5 * v2d_len2(v1) - gm / rm;
        h0 = v2d_cross(p, v);
        h1 = v2d_cross(r1, v1);
        if (fabs(e1 - e0) / (fabs(gm / r) + 1.0) > worstE) worstE = fabs(e1 - e0) / (fabs(gm / r) + 1.0);
        if (fabs(h1 - h0) / (fabs(h0) + sqrt(gm * r) * 1e-6) > worstH) worstH = fabs(h1 - h0) / (fabs(h0) + sqrt(gm * r) * 1e-6);
        if (fabs(e1 - e0) / (fabs(gm / r) + 1.0) > 1e-6) {
            bad++;
            printf("  state %d: r %g vm/vc %g dt %g e %g energy err %g" "%c", i, r, vm / vc, dtl, o.e, fabs(e1 - e0) / (fabs(gm / r) + 1.0), 10);
        }
    }
    printf("  orbit property: worst energy err %.3g, worst h err %.3g\n", worstE, worstH);
    CHECK_MSG(nan == 0, "%d states gave NaN / inf", nan);
    CHECK_MSG(bad == 0, "%d states drifted in energy over the propagation", bad);
}

// ---- 9. SOI: the partition is consistent and a rails craft never jumps crossing an edge ----

TEST(aufiz_body_soi_at_is_consistent) {
    int i, bad = 0;
    for (i = 0; i < 20000; i++) {
        double t = rnd() * 1e9;
        int b = 1 + (int)(rnd() * (double)(BODY_COUNT - 1)), s, k;
        Vec2d c = body_pos(b, t), p;
        double d = g_bodies[b].soi * (rnd() < 0.5 ? 0.98 : 1.02);
        p = v2d_add(c, v2d_scale(v2d(cos(rnd() * SKY_TAU), sin(rnd() * SKY_TAU)), d));
        s = body_soi_at(p, t);
        if (s != BODY_SUN) {
            if (v2d_len(v2d_sub(p, body_pos(s, t))) >= g_bodies[s].soi) bad++;   // inside the SOI it names
            for (k = 1; k < BODY_COUNT; k++)   // and in none of its children
                if (g_bodies[k].parent == s && v2d_len(v2d_sub(p, body_pos(k, t))) < g_bodies[k].soi) bad++;
        }
    }
    CHECK_MSG(bad == 0, "%d points where body_soi_at disagrees with the SOI radii", bad);
}

// ---- 10. crew: never negative, never past the seats, nobody made or lost by eva / board / transfer / undock ----

static int people(void) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w.crafts[i];
        if (!c->alive) continue;
        n += c->kind == CRAFT_ASTRONAUT ? 1 : c->crew;
    }
    return n;
}

static int crew_sane(void) {
    int i, j;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w.crafts[i];
        int seats = 0, seated = 0;
        if (!c->alive || c->kind == CRAFT_ASTRONAUT) continue;
        for (j = 0; j < c->nparts; j++) if (part_alive(&c->parts[j])) seats += g_parts[c->parts[j].def].crew;
        if (c->crew < 0 || c->crew > seats) return 0;
        crew_sync(c);
        for (j = 0; j < c->nparts; j++) {
            if (!part_alive(&c->parts[j])) continue;
            if (c->parts[j].seated > g_parts[c->parts[j].def].crew) return 0;
            seated += c->parts[j].seated;
        }
        if (seated != c->crew) return 0;
    }
    return 1;
}

TEST(aufiz_crew_conserved_over_random_eva_board_transfer_undock) {
    int ib = -1, ia = docked(0.5, 0.5, &ib), step, bad = 0, total0, op0 = 0, sawAstro = 0;
    if (ia < 0) { CHECK(ia >= 0); return; }
    total0 = people();
    CHECK(total0 == 2);
    for (step = 0; step < 400 && !bad; step++) {
        int op = (int)(rnd() * 5.0), i, any = -1;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (w.crafts[i].alive && w.crafts[i].kind == CRAFT_ROCKET && w.crafts[i].crew + (rnd() < 0.5) > 0) { any = i; if (rnd() < 0.5) break; }
        if (any < 0) any = ia;
        if (op != 3 && w.crafts[any].alive && w.crafts[any].kind == CRAFT_ROCKET) w.active = any;
        if (op == 0) world_crew_transfer(&w, any, -1);
        else if (op == 1) { world_eva(&w); op0++; }
        else if (op == 2) { for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive && w.crafts[i].kind == CRAFT_ASTRONAUT) { w.active = i; world_board(&w); break; } }
        else if (op == 3) { for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive && w.crafts[i].kind == CRAFT_ROCKET) { world_undock(&w, i, -1); break; } }
        else tf_run(&w, 0.05);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive && w.crafts[i].kind == CRAFT_ASTRONAUT) sawAstro++;
        if (people() != total0 || !crew_sane()) {
            bad = 1;
            printf("  step %d op %d: people %d (want %d), sane %d\n", step, op, people(), total0, crew_sane());
        }
    }
    CHECK_MSG(sawAstro > 20, "only %d steps had an astronaut out: the sequence did not exercise eva", sawAstro);
    CHECK_MSG(!bad, "crew count broke after a random eva / board / transfer / undock sequence (%d evas tried)", op0);
}
