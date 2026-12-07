// test_audit_aucost.c - agent aucost (2026-12-07): the heat solver (exact in the step length), the equipment
// thermostat that replaced the 600 s explosion, the builder's radiator check, Sun rails with equipment heat,
// and the Mars MCC timing. Each test goes red on the old code (explicit Euler, 600 s explosion).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/heat.h"
#include "sim/heat_relax.h"
#include "sim/heat_design.h"
#include "sim/heat_int.h"
#include "sim/resources.h"
#include "sim/world_int.h"
#include "sim/autopilot.h"
#include "sim/autopilot_int.h"
#include "sim/transfer.h"

#define SIG 5.67e-8

// ---- the exact solver, alone ----

TEST(aucost_relax_linear_matches_closed_form_and_composes) {
    double T0 = 1000.0, ta = 260.0, Q = 5.0e4, A = 1.5, cap = 20000.0, h = 40.0;
    double k = A * h / cap, te = ta + Q / (A * h), want, T = T0;
    int i;
    want = te + (T0 - te) * exp(-k * 60.0);
    CHECK_NEAR(heat_relax(T0, ta, Q, A, cap, h, 0, 60.0), want, 1e-9);
    for (i = 0; i < 60; i++) T = heat_relax(T, ta, Q, A, cap, h, 0, 1.0);   // 60 x 1 s == 1 x 60 s
    CHECK_NEAR(T, want, 1e-6);
    CHECK(heat_relax(T0, ta, Q, A, cap, h, 0, 0.0) == T0);                  // no time, no change
    // any length, stiff or not: lands on the equilibrium, never beyond it, never NaN
    CHECK_NEAR(heat_relax(T0, ta, Q, A, cap, h, 0, 1e9), te, 1e-9);
    CHECK_NEAR(heat_relax(T0, ta, Q, A, cap, h, 0, 1e18), te, 1e-9);
    CHECK_NEAR(heat_relax(T0, ta, Q, 1e4, 1.0, h, 0, 1.0), ta + Q / (1e4 * h), 1e-9);   // k dt = 4e5: Euler would explode
}

static double ref_rk4(double T, double ta, double Q, double A, double cap, double hmin, double dt, double step) {
    double t;
    for (t = 0.0; t < dt - 1e-12; t += step) {
        double k1, k2, k3, k4;
#define F(x) ((Q - A * (SIG * ((x) + ta) * ((x) * (x) + ta * ta) > hmin ? SIG * ((x) + ta) * ((x) * (x) + ta * ta) : hmin) * ((x) - ta)) / cap)
        k1 = F(T); k2 = F(T + 0.5 * step * k1); k3 = F(T + 0.5 * step * k2); k4 = F(T + step * k3);
#undef F
        T += step / 6.0 * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
    }
    return T;
}

TEST(aucost_relax_radiation_law_matches_fine_reference_and_composes) {
    static const struct { double T0, Q; } c[] = { { 1500.0, 0.0 }, { 300.0, 5.0e5 }, { 600.0, 2.0e4 }, { 3000.0, 0.0 } };
    int i, j;
    for (i = 0; i < 4; i++) {
        double A = 2.0, cap = 5000.0, ta = 300.0, h = 40.0, got = heat_relax(c[i].T0, ta, c[i].Q, A, cap, h, 1, 60.0);
        double ref = ref_rk4(c[i].T0, ta, c[i].Q, A, cap, h, 60.0, 0.002), T = c[i].T0;
        CHECK_MSG(fabs(got - ref) < 0.05, "case %d: exact %.4f vs RK4 %.4f K", i, got, ref);
        for (j = 0; j < 6; j++) T = heat_relax(T, ta, c[i].Q, A, cap, h, 1, 10.0);
        CHECK_MSG(fabs(T - got) < 0.01, "case %d: 6 x 10 s %.4f vs 1 x 60 s %.4f K", i, T, got);
        got = heat_relax(c[i].T0, ta, c[i].Q, A, cap, h, 1, 1e12);   // equilibrium: heat in = heat out
        CHECK_MSG(isfinite(got) && fabs(c[i].Q - A * (SIG * (got + ta) * (got * got + ta * ta) > h ? SIG * (got + ta) * (got * got + ta * ta) : h) * (got - ta)) <= 1e-6 * (c[i].Q + 1.0) + 1e-3,
                  "case %d: equilibrium %.4f K is not one", i, got);
    }
}

TEST(aucost_relax_reach_finds_the_crossing_time) {
    double T0 = 300.0, ta = 260.0, Q = 1.0e5, A = 1.0, cap = 10000.0, h = 40.0, tr = 1000.0, t, T1;
    t = heat_relax_reach(T0, tr, ta, Q, A, cap, h, 0, 1000.0);
    CHECK(t > 0.0 && t < 1000.0);
    T1 = heat_relax(T0, ta, Q, A, cap, h, 0, t);
    CHECK_NEAR(T1, tr, 1e-3);
    CHECK(heat_relax_reach(T0, 5000.0, ta, Q, A, cap, h, 0, 1000.0) >= 1000.0);   // never gets there in this step
}

// ---- world-level helpers ----

// Pod + tank + radial small drill + refinery (+ nrad radiators down the left of the tank).
static int equip_ship(World *w, int nrad, int *drill, int *conv) {
    Craft bp;
    int pod, t, ci, i;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x6, pod, ATT_BOTTOM, 0.0f, 0);
    *drill = blueprint_attach(&bp, P_DRILL_S, t, ATT_SIDE_R, 0.0f, 0);
    *conv = blueprint_attach(&bp, P_CONVERTER, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(t >= 0 && *drill >= 0 && *conv >= 0);
    for (i = 0; i < nrad; i++) {
        static const float off[3] = { 0.0f, 2.4f, -2.4f };
        CHECK_MSG(blueprint_attach(&bp, P_RADIATOR, t, ATT_SIDE_L, off[i], 0) >= 0, "radiator %d found no room", i);
    }
    ci = tf_spawn(w, &bp);
    w->crafts[ci].rot = 0.0;
    return ci;
}

static void set_all(Craft *c, float k) {
    int i;
    for (i = 0; i < c->nparts; i++) c->parts[i].temp = k;
}

static int why_code(const Craft *c, int shift) { return (c->resWhy >> shift) & 15; }

static int tripped(const Craft *c) {
    return why_code(c, RES_WHY_DRILL_SHIFT) == RES_WHY_TOO_HOT || why_code(c, RES_WHY_CONV_SHIFT) == RES_WHY_TOO_HOT;
}

// ---- item 3: heat_cool_rails is exact: the same temperature however the time is cut up ----

TEST(aucost_rails_cooling_is_independent_of_step_length) {
    static World a, b, d;
    int da, ca, db, cb, dd, cd, ia = equip_ship(&a, 0, &da, &ca), ib = equip_ship(&b, 0, &db, &cb), id = equip_ship(&d, 0, &dd, &cd), i, k;
    float worst = 0.0f;
    set_all(&a.crafts[ia], 1100.0f); set_all(&b.crafts[ib], 1100.0f); set_all(&d.crafts[id], 1100.0f);
    for (k = 0; k < 60; k++) heat_cool_rails(&a, ia, 1.0);    // 60 x 1 s
    heat_cool_rails(&b, ib, 60.0);                            // 1 x 60 s
    for (k = 0; k < 6; k++) heat_cool_rails(&d, id, 10.0);    // 6 x 10 s
    for (i = 0; i < a.crafts[ia].nparts; i++) {
        float x = fabsf(a.crafts[ia].parts[i].temp - b.crafts[ib].parts[i].temp);
        float y = fabsf(d.crafts[id].parts[i].temp - b.crafts[ib].parts[i].temp);
        if (x > worst) worst = x;
        if (y > worst) worst = y;
        CHECK_MSG(a.crafts[ia].parts[i].temp < 1100.0f, "part %d did not cool", i);
    }
    CHECK_MSG(worst < 0.05f, "60 x 1 s and 1 x 60 s differ by %.4f K", (double)worst);
}

TEST(aucost_rails_with_working_equipment_is_independent_of_step_length) {
    static World a, b;
    int da, ca, db, cb, ia = equip_ship(&a, 1, &da, &ca), ib = equip_ship(&b, 1, &db, &cb), i, k;
    float worst = 0.0f;
    set_all(&a.crafts[ia], 290.0f); set_all(&b.crafts[ib], 290.0f);
    a.crafts[ia].parts[ca].state |= PS_DEPLOYED; b.crafts[ib].parts[cb].state |= PS_DEPLOYED;
    a.crafts[ia].resWhy = 0; b.crafts[ib].resWhy = 0;
    for (k = 0; k < 60; k++) heat_cool_rails(&a, ia, 1.0);
    heat_cool_rails(&b, ib, 60.0);
    CHECK(a.crafts[ia].parts[ca].temp > 291.0f);   // it really heats
    for (i = 0; i < a.crafts[ia].nparts; i++) {
        float x = fabsf(a.crafts[ia].parts[i].temp - b.crafts[ib].parts[i].temp);
        if (x > worst) worst = x;
    }
    CHECK_MSG(worst < 0.05f, "60 x 1 s and 1 x 60 s differ by %.4f K with the refinery running", (double)worst);
}

// In orbit the step can span sun and shadow. The old code switched to an orbit average for any step over 60 s,
// so 61 x 1 s and 1 x 61 s gave different temperatures. Now every cut of the same time lands together.
static int leo_ship(World *w, double ang) {
    int dr, cv, ci = equip_ship(w, 0, &dr, &cv);
    double alt = 400000.0;
    tf_place(w, ci, BODY_EARTH, ang, alt, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + alt)));
    CHECK(world_put_on_rails(w, &w->crafts[ci]));
    set_all(&w->crafts[ci], 1100.0f);
    return ci;
}

static void rails_run(World *w, int ci, double total, double step) {
    double done;
    for (done = 0.0; done < total - 1e-9; done += step) {
        double t0 = w->time;
        w->time = t0 + step;
        world_move_rails(w, ci, t0);
    }
}

TEST(aucost_rails_in_orbit_is_independent_of_step_length_over_the_60_s_line) {
    static World a, b;
    int ia = leo_ship(&a, 0.3), ib = leo_ship(&b, 0.3), i, k;
    float worst = 0.0f;
    for (k = 0; k < 61; k++) rails_run(&a, ia, 1.0, 1.0);   // 61 x 1 s
    rails_run(&b, ib, 61.0, 61.0);                          // 1 x 61 s (old code: orbit average from 60 s up)
    for (i = 0; i < a.crafts[ia].nparts; i++) {
        float x = fabsf(a.crafts[ia].parts[i].temp - b.crafts[ib].parts[i].temp);
        if (x > worst) worst = x;
    }
    CHECK_MSG(worst < 0.05f, "61 x 1 s and 1 x 61 s differ by %.4f K", (double)worst);
}

TEST(aucost_rails_in_orbit_agrees_through_shadow_for_any_cut) {
    static World a, b, d;
    float worst = 0.0f, lowest = 1e9f;
    int ia = leo_ship(&a, 0.3), ib = leo_ship(&b, 0.3), id = leo_ship(&d, 0.3), i;
    double total = 5400.0;   // about one orbit: sunlit and eclipse
    rails_run(&a, ia, total, 10.0);
    rails_run(&b, ib, total, 600.0);
    rails_run(&d, id, total, 1800.0);
    for (i = 0; i < a.crafts[ia].nparts; i++) {
        float x = fabsf(a.crafts[ia].parts[i].temp - b.crafts[ib].parts[i].temp);
        float y = fabsf(a.crafts[ia].parts[i].temp - d.crafts[id].parts[i].temp);
        if (x > worst) worst = x;
        if (y > worst) worst = y;
        if (a.crafts[ia].parts[i].temp < lowest) lowest = a.crafts[ia].parts[i].temp;
    }
    printf("  one orbit, 10 s / 600 s / 1800 s steps: worst difference %.3f K, coldest part %.1f K\n", (double)worst, (double)lowest);
    CHECK_MSG(worst < 2.0f, "10 s, 600 s and 1800 s steps differ by %.3f K", (double)worst);
}

// ---- item 4: heat_step is stable for any step length (no explicit Euler overshoot) ----

TEST(aucost_heat_step_is_stable_and_bounded_for_huge_steps) {
    static const double dts[] = { 0.05, 1.0, 60.0, 1.0e3, 1.0e5, 1.0e9 };
    int k, i;
    for (k = 0; k < 6; k++) {
        static World w;
        int dr, cv, ci = equip_ship(&w, 0, &dr, &cv);
        Craft *c = &w.crafts[ci];
        float t0 = 400.0f;
        set_all(c, t0);
        for (i = 0; i < c->nparts; i++) c->parts[i].exposed = 1.0f;
        heat_step(&w, ci, 1000.0, 1.0e-6, 0.0, dts[k]);          // a light, steady flux: modest equilibrium
        for (i = 0; i < c->nparts; i++) {
            float T = c->parts[i].temp;
            CHECK_MSG(isfinite((double)T) && T >= 3.0f, "dt %g: part %d = %f K", dts[k], i, (double)T);
            CHECK_MSG(T >= 250.0f && T <= 4000.0f, "dt %g: part %d left the range between its start and its equilibrium: %.1f K", dts[k], i, (double)T);
        }
    }
    {   // 6000 x 0.01 s lands where 1 x 60 s does
        static World a, b;
        int da, ca, db, cb, ia = equip_ship(&a, 0, &da, &ca), ib = equip_ship(&b, 0, &db, &cb);
        float worst = 0.0f;
        set_all(&a.crafts[ia], 300.0f); set_all(&b.crafts[ib], 300.0f);
        for (i = 0; i < a.crafts[ia].nparts; i++) { a.crafts[ia].parts[i].exposed = 1.0f; b.crafts[ib].parts[i].exposed = 1.0f; }
        for (k = 0; k < 6000; k++) heat_step(&a, ia, 1000.0, 1.0e-6, 0.0, 0.01);
        heat_step(&b, ib, 1000.0, 1.0e-6, 0.0, 60.0);
        for (i = 0; i < a.crafts[ia].nparts; i++) {
            float x = fabsf(a.crafts[ia].parts[i].temp - b.crafts[ib].parts[i].temp);
            if (x > worst) worst = x;
        }
        CHECK_MSG(worst < 0.2f, "6000 x 0.01 s and 1 x 60 s differ by %.4f K", (double)worst);
    }
}

// ---- item 5: sun_rails includes the equipment heat ----

static int sun_equip(World *w, double rs) {
    int dr, cv, ci = equip_ship(w, 0, &dr, &cv);
    w->crafts[ci].soi = BODY_SUN;
    tf_place(w, ci, BODY_SUN, 0.4, g_bodies[BODY_SUN].radius * (rs - 1.0), 0, 0.0, 0.0);
    set_all(&w->crafts[ci], 300.0f);
    return ci;
}

TEST(aucost_sun_rails_equipment_heat_counts) {
    static World on, off;
    int ion = sun_equip(&on, 84.0), ioff = sun_equip(&off, 84.0), cvOn, cvOff;
    cvOn = tf_find(&on.crafts[ion], P_CONVERTER);
    cvOff = tf_find(&off.crafts[ioff], P_CONVERTER);
    on.crafts[ion].parts[cvOn].state |= PS_DEPLOYED;
    on.crafts[ion].resWhy = 0;
    heat_cool_rails(&on, ion, 60.0);
    heat_cool_rails(&off, ioff, 60.0);
    CHECK_MSG(on.crafts[ion].parts[cvOn].temp > off.crafts[ioff].parts[cvOff].temp + 40.0f,
              "refinery near the Sun: %.1f K working vs %.1f K idle", (double)on.crafts[ion].parts[cvOn].temp,
              (double)off.crafts[ioff].parts[cvOff].temp);
    // and the thermostat holds it there too: a long pass at the Sun never burns the working refinery up
    {
        int k;
        for (k = 0; k < 200; k++) heat_cool_rails(&on, ion, 60.0);
        CHECK(!(on.crafts[ion].parts[cvOn].state & PS_DESTROYED));
        CHECK(why_code(&on.crafts[ion], RES_WHY_CONV_SHIFT) == RES_WHY_TOO_HOT);
    }
}

// ---- item 2: the thermostat replaces the explosion ----

TEST(aucost_thermostat_stops_equipment_before_the_limit_on_rails) {
    static World w;
    int dr, cv, ci = equip_ship(&w, 0, &dr, &cv), k, seen = 0;
    Craft *c = &w.crafts[ci];
    float peak = 0.0f, lim = g_parts[P_CONVERTER].maxTemp;
    set_all(c, 290.0f);
    c->parts[dr].state |= PS_DEPLOYED;
    c->parts[cv].state |= PS_DEPLOYED;
    c->resWhy = 0;
    for (k = 0; k < 400; k++) {   // 400 x 60 s: far past the old 600 s explosion
        float f;
        heat_cool_rails(&w, ci, 60.0);
        f = heat_equip_frac(c);
        if (f > peak) peak = f;
        if (tripped(c)) seen = 1;
        c->parts[dr].state |= PS_DEPLOYED;   // the player never switches it off
        c->parts[cv].state |= PS_DEPLOYED;
    }
    CHECK(seen);
    CHECK(!c->needSplit && !(c->parts[dr].state & PS_DESTROYED) && !(c->parts[cv].state & PS_DESTROYED));
    CHECK_MSG(peak <= HEAT_TRIP + 0.005f, "peak %.3f of the limit (trip at %.2f)", (double)peak, (double)HEAT_TRIP);
    CHECK(c->parts[cv].temp < lim);
    heat_cool_rails(&w, ci, 1.0e7);   // one enormous warp step: still alive, finite
    CHECK(!c->needSplit && isfinite((double)c->parts[cv].temp));
}

TEST(aucost_thermostat_warns_in_stages_in_flight_steps) {
    static World w;
    int dr, cv, ci = equip_ship(&w, 0, &dr, &cv), k, stage, last = 0, order = 1, saw[4] = { 1, 0, 0, 0 };
    Craft *c = &w.crafts[ci];
    set_all(c, 290.0f);
    c->parts[cv].state |= PS_DEPLOYED;
    c->resWhy = 0;
    for (k = 0; k < 3000; k++) {
        heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0);
        stage = heat_equip_stage(c);
        if (stage < last && stage != 0) order = 0;
        if (stage > last) last = stage;
        saw[stage] = 1;
        CHECK_MSG(!(c->parts[cv].state & PS_DESTROYED), "burned up at %d s", k);
    }
    CHECK(order);
    CHECK_MSG(saw[1] && saw[2] && saw[3], "stages seen: warm %d critical %d shut off %d", saw[1], saw[2], saw[3]);
}

TEST(aucost_thermostat_hysteresis_and_stage_rules) {
    static World w;
    int dr, cv, ci = equip_ship(&w, 0, &dr, &cv);
    Craft *c = &w.crafts[ci];
    float lim = g_parts[P_DRILL_S].maxTemp;
#define AT(f) (290.0f + (float)(f) * (lim - 290.0f))
    set_all(c, 290.0f);
    CHECK(heat_equip_stage(c) == 0 && !heat_equip_hot(c, PK_DRILL));
    c->parts[dr].temp = AT(0.65); CHECK(heat_equip_stage(c) == 1 && !heat_equip_hot(c, PK_DRILL));
    c->parts[dr].temp = AT(0.85); CHECK(heat_equip_stage(c) == 2 && !heat_equip_hot(c, PK_DRILL));
    c->parts[dr].temp = AT(0.95); CHECK(heat_equip_hot(c, PK_DRILL));     // over the trip line without a marker: off
    c->parts[dr].temp = AT(0.70); CHECK(!heat_equip_hot(c, PK_DRILL));    // and warm without a marker: still allowed
    c->resWhy = RES_WHY_TOO_HOT << RES_WHY_DRILL_SHIFT;                   // tripped: stays off until it is under 50%
    CHECK(heat_equip_hot(c, PK_DRILL) && heat_equip_stage(c) == 3);
    c->parts[dr].temp = AT(0.55); CHECK(heat_equip_hot(c, PK_DRILL));
    c->parts[dr].temp = AT(0.45); CHECK(!heat_equip_hot(c, PK_DRILL));
    CHECK(!heat_equip_hot(c, PK_CONVERTER));                              // each kind on its own
#undef AT
}

TEST(aucost_hot_equipment_refuses_to_start_and_res_step_keeps_it_off) {
    static World w;
    int dr, cv, ci = equip_ship(&w, 0, &dr, &cv);
    Craft *c = &w.crafts[ci];
    float lim = g_parts[P_DRILL_S].maxTemp;
    char why[40];
    set_all(c, 290.0f);
    c->parts[dr].temp = 290.0f + 0.95f * (lim - 290.0f);
    CHECK(res_toggle(c, PK_DRILL, why, (int)sizeof why) == 0);
    CHECK_MSG(strcmp(why, "TOO HOT") == 0, "refusal text '%s'", why);
    // a drill that is on and gets hot is shown as TOO HOT by res_step (and stays so: the thermostat's mark survives)
    c->parts[dr].state |= PS_DEPLOYED;
    res_step(&w, ci, 0.0, 1.0, 0.0, 0);
    CHECK_MSG(res_why(c, PK_DRILL) != NULL && strcmp(res_why(c, PK_DRILL), "TOO HOT") == 0, "drill reason '%s'", res_why(c, PK_DRILL) ? res_why(c, PK_DRILL) : "(none)");
    c->parts[dr].temp = 300.0f;
    res_step(&w, ci, 0.0, 1.0, 0.0, 0);
    CHECK(res_why(c, PK_DRILL) == NULL || strcmp(res_why(c, PK_DRILL), "TOO HOT") != 0);   // cool again: back to its own reason
}

// ---- item 1: radiator count and the builder explanation ----

TEST(aucost_design_check_load_and_text) {
    Craft bp;
    HeatDesign d;
    char s[40];
    int pod, t;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    heat_design_check(&bp, &d);
    CHECK(d.nEquip == 0 && d.needRad == 0 && d.loadW == 0.0 && !heat_design_short(&d));
    heat_design_text(&d, 2, s, sizeof s);
    CHECK(s[0] == 0);   // a design with no heat sources says nothing
    t = blueprint_attach(&bp, P_TANK_2x6, pod, ATT_BOTTOM, 0.0f, 0);
    CHECK(blueprint_attach(&bp, P_DRILL_L, t, ATT_SIDE_R, 0.0f, 0) >= 0);
    CHECK(blueprint_attach(&bp, P_CONVERTER, t, ATT_BOTTOM, 0.0f, 0) >= 0);
    heat_design_check(&bp, &d);
    CHECK(d.nEquip == 2 && d.nRad == 0);
    CHECK_NEAR(d.loadW, 1.212e6 + 1.515e6, 2.0e3);                       // big drill + refinery running together
    CHECK_MSG(d.needRad >= 3 && d.needRad <= 5, "needs %d radiators", d.needRad);
    CHECK(heat_design_short(&d) && d.worst > 0.9f);
    heat_design_text(&d, 2, s, sizeof s);
    CHECK_MSG(strncmp(s, "ADD ", 4) == 0 && strstr(s, "RADIATOR") != NULL, "verdict '%s'", s);
    heat_design_text(&d, 0, s, sizeof s);
    CHECK_MSG(strstr(s, "MW") != NULL && strlen(s) <= 12, "load text '%s'", s);
    heat_design_text(&d, 1, s, sizeof s);
    CHECK_MSG(strstr(s, "kW") != NULL, "cooling text '%s'", s);
    CHECK(strlen("! TOO HOT") + strlen("ADD 5 RADIATORS") <= 26);   // builder row fits the 26 character panel
}

TEST(aucost_design_check_agrees_with_the_simulation) {
    int n, need0 = -1;
    for (n = 0; n <= 3; n++) {   // the same ship with 0..3 radiators, run to steady state in one long rails step
        static World w;
        int dr, cv, ci = equip_ship(&w, n, &dr, &cv);
        Craft *c = &w.crafts[ci];
        HeatDesign hd;
        float f;
        heat_design_check(c, &hd);
        CHECK(hd.nRad == n);
        if (n == 0) need0 = hd.needRad;
        CHECK_MSG(hd.needRad == need0, "%d radiators on the ship: needRad %d, with none it was %d", n, hd.needRad, need0);
        CHECK_MSG((hd.worst < HEAT_WARN) == (n >= need0), "%d radiators: design worst %.3f, need %d", n, (double)hd.worst, need0);
        set_all(c, 290.0f);
        c->parts[dr].state |= PS_DEPLOYED;
        c->parts[cv].state |= PS_DEPLOYED;
        c->resWhy = 0;
        heat_cool_rails(&w, ci, 1.0e6);
        f = heat_equip_frac(c);
        printf("  %d radiators: design worst %.3f need %d, simulated %.3f%s\n", n, (double)hd.worst, hd.needRad, (double)f,
               tripped(c) ? " (shut off)" : "");
        if (n >= need0) CHECK_MSG(f < HEAT_WARN && !tripped(c), "%d radiators (enough by the check): %.3f, tripped %d", n, (double)f, tripped(c));
        if (n == 0) CHECK(tripped(c));
        if (n < need0 && n > 0) CHECK_MSG(tripped(c) || f >= HEAT_TRIP * 0.5f, "%d radiators (too few by the check): %.3f, never got hot", n, (double)f);
    }
    CHECK_MSG(need0 >= 1 && need0 <= 3, "this ship needs %d radiators", need0);
}

// ---- Mars course corrections: the lead and check spacing measured on the host harness ----

int nav_test_orbit(World *w, int body, double alt, double ang);   // test_transfer.c

// Fly Earth to Mars; 90 s lead and checks at half the remaining time took 24560 / 21728 / 21740 frames and
// 8 / 6 / 6 corrections at these phases; 60 s and 0.7 takes 17448 / 17444 / 17452 and 5.
TEST(aucost_mars_course_corrections_are_few_and_quick) {
    static World w;
    static Autopilot ap;
    double angs[3] = { 1.0, 2.3, 4.0 };
    int a;
    for (a = 0; a < 3; a++) {
        ApControl k;
        Orbit o;
        const Craft *c;
        int f, ok;
        nav_test_orbit(&w, BODY_EARTH, 46000.0, angs[a]);
        memset(&k, 0, sizeof k);
        ap_start(&ap, &w, BODY_MARS);
        for (f = 0; f < 40000; f++) {
            ap_update(&ap, &w, TF_DT, &k);
            ap_apply(&w, &k);
            world_step(&w, TF_DT);
            w.nevents = 0;
            if (k.done || k.failed) break;
        }
        c = &w.crafts[w.active];
        ok = orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(&w, w.active), tf_rel_vel(&w, w.active), w.time) == 0;
        printf("  mars ang %.1f: %d frames, %d corrections\n", angs[a], f, ap.nMcc);
        CHECK_MSG(k.done && !k.failed, "ang %.1f: not done in 40000 frames ('%s')", angs[a], k.status);
        CHECK_MSG(f < 21000, "ang %.1f: %d frames (the 90 s / 0.5 default took 21.7k..24.6k)", angs[a], f);
        CHECK_MSG(ap.nMcc <= 7, "ang %.1f: %d corrections", angs[a], ap.nMcc);
        CHECK_MSG(c->soi == BODY_MARS && ok && o.e < 1.0 && o.rp - g_bodies[BODY_MARS].radius > 0.0, "ang %.1f: not in a closed Mars orbit above the ground", angs[a]);
    }
}
