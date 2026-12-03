// test_crossfeed.c - fuel lines (crossfeed.h): asparagus staging drains the booster before the core,
// the core is still full when the boosters let go, the builder stats show the gain, and nothing flows
// without a line.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/crossfeed.h"
#include "sim/physics.h"
#include "sim/simint.h"
#include "sim/staging.h"

// Probe / Tank 2x4 + Heron (core) with a Tank 1x4 + Kestrel booster on each side behind a side clamp.
// lines = 1: a Fuel Line on each booster's inner side, tip against the core. Autostaged: stage 0 lights
// the engines, stage 1 lets the boosters go.
static void asparagus(Craft *bp, int lines) {
    int pr, t, e, s, b, k;
    blueprint_clear(bp);
    pr = blueprint_place_root(bp, P_PROBE);
    t = blueprint_attach(bp, P_TANK_2x4, pr, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(bp, P_SIDESEP, t, ATT_SIDE_R, -1.0f, 1);
    b = blueprint_attach(bp, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
    k = blueprint_attach(bp, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
    if (lines) CHECK(blueprint_attach(bp, P_FUEL_LINE, b, ATT_SIDE_L, 1.2f, 1) >= 0);
    CHECK(e > 0 && k > 0);
    blueprint_autostage(bp);
}

static void light(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_ENGINE) c->parts[i].state |= PS_ACTIVE;
    c->throttle = 1.0f;
}

// Total fuel in the core tank (the 2x4) and in the boosters (the 1x4s).
static void tanks(const Craft *c, double *core, double *boost) {
    int i;
    *core = *boost = 0.0;
    for (i = 0; i < c->nparts; i++) {
        if (c->parts[i].def == P_TANK_2x4) *core += (double)c->parts[i].fuel;
        if (c->parts[i].def == P_TANK_1x4) *boost += (double)c->parts[i].fuel;
    }
}

static void burn(Craft *c, double sec) {
    Vec2d f;
    double tq;
    int i, n = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < n; i++) physics_engines(c, 0.0, 0.0, TF_DT, 0.0, 0.0, &f, &tq);
}

TEST(crossfeed_line_links_booster_to_core) {
    static Craft bp, c;
    FeedEdge e[FEED_MAX_EDGES];
    int lab[CRAFT_MAX_PARTS], i, ne, core, boosts = 0;
    asparagus(&bp, 1);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    sim_label(&c, lab, 1);
    ne = sim_feed_edges(&c, lab, e, FEED_MAX_EDGES);
    core = lab[tf_find(&c, P_TANK_2x4)];
    CHECK(ne == 2);                                   // one line per booster
    for (i = 0; i < ne; i++) {
        CHECK(e[i].to == core && e[i].from != core);
        boosts++;
    }
    CHECK(boosts == 2);
    asparagus(&bp, 0);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    sim_label(&c, lab, 1);
    CHECK(sim_feed_edges(&c, lab, e, FEED_MAX_EDGES) == 0);
}

TEST(crossfeed_core_engine_drains_booster_first) {
    static Craft bp, c;
    double core0, boost0, core, boost, prev;
    int i;
    asparagus(&bp, 1);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    light(&c);
    tanks(&c, &core0, &boost0);
    CHECK(boost0 > 3000.0);
    prev = boost0;
    for (i = 0; i < 40; i++) {                        // 40 s: boosters are being emptied
        burn(&c, 1.0);
        tanks(&c, &core, &boost);
        if (boost < 1.0) break;
        CHECK(boost < prev);                          // booster falls every second
        CHECK_NEAR(core, core0, 1e-3 * core0);        // core untouched while a booster has fuel
        prev = boost;
    }
    CHECK(i > 3 && i < 25);                           // it ran dry, but not instantly (Kestrels alone need > 30 s)
    printf("  boosters empty after %d s, core %.1f of %.1f kg\n", i + 1, core, core0);
    burn(&c, 3.0);
    tanks(&c, &core, &boost);
    CHECK(core < core0 - 10.0);                       // afterwards the core's own tank is used
    CHECK(boost < 1e-3);
}

TEST(crossfeed_no_line_no_flow) {
    static Craft bp, c;
    double core0, boost0, core, boost;
    asparagus(&bp, 0);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    light(&c);
    tanks(&c, &core0, &boost0);
    burn(&c, 5.0);
    tanks(&c, &core, &boost);
    CHECK(core < core0 - 100.0);                      // the core burns its own fuel at once
    CHECK(boost < boost0 - 10.0 && boost > 0.5 * boost0);   // the boosters only feed their own Kestrels
    burn(&c, 14.0);                                   // 19 s in: with lines the boosters are empty by now
    tanks(&c, &core, &boost);
    printf("  no line, 19 s: boosters %.0f of %.0f kg\n", boost, boost0);
    CHECK(boost > 0.25 * boost0);
}

TEST(crossfeed_core_full_when_boosters_let_go) {
    static World w;
    static Craft bp;
    Craft *c;
    double core0, boost0, core, boost, coreAfter, b2;
    int ci, i, ac;
    asparagus(&bp, 1);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.0, 200000.0, 1, 0.0, 0.0);   // high up, vacuum: pure fuel test
    c = &w.crafts[ci];
    tanks(c, &core0, &boost0);
    world_stage(&w);                                  // stage 0: engines
    c->throttle = 1.0f;
    for (i = 0; i < 60 * 60; i++) {
        tf_run(&w, 0.1);
        c = &w.crafts[ci];
        tanks(c, &core, &boost);
        if (boost < 20.0) break;                      // boosters nearly dry
    }
    CHECK(boost < 20.0);
    CHECK_NEAR(core, core0, 1e-3 * core0);            // core still full
    world_stage(&w);                                  // stage 1: the clamps let go
    tf_run(&w, 0.5);
    ac = w.active;
    c = &w.crafts[ac];
    CHECK(tf_count(&w, CRAFT_ROCKET) >= 1);
    CHECK(tf_find(c, P_PROBE) >= 0);
    CHECK(tf_find(c, P_TANK_1x4) < 0);                // boosters (and their lines) are gone from it
    tanks(c, &coreAfter, &b2);
    CHECK(coreAfter > 0.98 * core0);
    printf("  core after separation %.0f of %.0f kg\n", coreAfter, core0);
}

TEST(crossfeed_builder_stats_show_asparagus_gain) {
    static Craft bpL, bpN;
    float dvL[8], dvN[8], twr[8];
    float sumL = 0.0f, sumN = 0.0f;
    int n, i;
    asparagus(&bpN, 0);
    asparagus(&bpL, 1);
    n = craft_stage_stats(&bpN, 9.8f, dvN, twr, 8);
    CHECK(craft_stage_stats(&bpL, 9.8f, dvL, twr, 8) == n);
    for (i = 0; i < n; i++) { sumL += dvL[i]; sumN += dvN[i]; }
    printf("  delta-v: separate boosters %.0f m/s, asparagus %.0f m/s\n", (double)sumN, (double)sumL);
    CHECK(sumN > 100.0f);
    CHECK(sumL > sumN * 1.03f);                       // dropping empty boosters early pays
    CHECK(dvL[0] > dvN[0]);
}

// Chain: outer booster (5) -> inner booster (3) -> core (1) drains outermost first.
TEST(crossfeed_chain_drains_outermost_first) {
    FeedEdge e[3];
    double demand[6] = { 0 }, avail[6] = { 0 }, take[6], reach[6];
    int src[CRAFT_MAX_PARTS], n;
    e[0].from = 5; e[0].to = 3;
    e[1].from = 3; e[1].to = 1;
    n = sim_feed_sources(e, 2, 1, src, CRAFT_MAX_PARTS);
    CHECK(n == 3 && src[0] == 5 && src[1] == 3 && src[2] == 1);
    n = sim_feed_sources(e, 2, 3, src, CRAFT_MAX_PARTS);
    CHECK(n == 2 && src[0] == 5 && src[1] == 3);
    avail[5] = 100.0; avail[3] = 100.0; avail[1] = 1000.0;
    demand[1] = 150.0; demand[3] = 30.0;              // the inner booster's own engine draws first
    sim_feed_allocate(e, 2, 6, demand, avail, take, reach);
    CHECK_NEAR(reach[3], 200.0, 1e-9);
    CHECK_NEAR(reach[1], 1170.0, 1e-9);            // what the inner booster left + core
    CHECK_NEAR(take[5], 100.0, 1e-9);                 // outermost emptied first
    CHECK_NEAR(take[3], 80.0, 1e-9);
    CHECK_NEAR(take[1], 0.0, 1e-9);                   // core's own tank untouched
    e[2].from = 1; e[2].to = 5;                       // a loop must terminate
    n = sim_feed_sources(e, 3, 1, src, CRAFT_MAX_PARTS);
    CHECK(n == 3);
}

// A fuel line aims at the target tank's own size (Part.sizeW / sizeH), not the catalogue one: a
// core cut short no longer reaches the line's height, a core made narrow is out of the line's reach.
TEST(crossfeed_uses_resized_tank_size) {
    static Craft bp, c;
    FeedEdge e[FEED_MAX_EDGES];
    int lab[CRAFT_MAX_PARTS], core;
    asparagus(&bp, 1);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    core = tf_find(&c, P_TANK_2x4);
    sim_label(&c, lab, 1);
    CHECK(sim_feed_edges(&c, lab, e, FEED_MAX_EDGES) == 2);
    c.parts[core].sizeH = 0.5f;   // lines sit 1.2 m off the booster centre, well above 0.25 m
    CHECK(sim_feed_edges(&c, lab, e, FEED_MAX_EDGES) == 0);
    c.parts[core].sizeH = 0.0f;
    c.parts[core].sizeW = 1.0f;   // faces 0.5 m further from each line tip
    int ne = sim_feed_edges(&c, lab, e, FEED_MAX_EDGES);
    CHECK_MSG(ne == 0 || FEED_REACH > 0.5f, "narrow core: %d edges", ne);
    c.parts[core].sizeW = 0.0f;
    CHECK(sim_feed_edges(&c, lab, e, FEED_MAX_EDGES) == 2);
}

// A jet whose own tank is dry still runs on fuel piped in by a line: the spool target checks every
// group that can feed it, not just its own (it used to spool down to 0 here).
TEST(crossfeed_jet_runs_on_line_fed_fuel) {
    static Craft bp, c;
    Vec2d f;
    double tq, th = 0.0, core, boost0, boost;
    int i, jet, k;
    asparagus(&bp, 1);
    for (i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_ENG_HERON) bp.parts[i].def = P_JET_S;
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    jet = tf_find(&c, P_JET_S);
    CHECK(jet >= 0);
    c.parts[tf_find(&c, P_TANK_2x4)].fuel = 0.0f;      // the jet's own tank is empty
    c.parts[jet].state |= PS_ACTIVE;                    // only the jet burns
    c.throttle = 1.0f;
    tanks(&c, &core, &boost0);
    for (k = 0; k < 240; k++) th = physics_engines(&c, 1.0, 0.0, TF_DT, 0.0, 0.0, &f, &tq);
    tanks(&c, &core, &boost);
    printf("  line-fed jet after 4 s: %.0f N (rated %.0f), boosters %.2f -> %.2f kg\n", th,
           (double)g_parts[P_JET_S].thrust, boost0, boost);
    CHECK(c.parts[jet].anim > 0.9f);
    CHECK_NEAR(th, (double)g_parts[P_JET_S].thrust, 1.0);
    CHECK(boost < boost0 && core == 0.0);
}

// Two boosters feeding one core through a line each drain together, not one after the other: a
// one-sided drain shifts the centre of mass sideways and the thrust then tips the rocket over
// (the demo asparagus pitched ~85 deg by 2 km under SAS HOLD).
TEST(crossfeed_boosters_drain_evenly) {
    static Craft bp, c;
    double f[2], f0[2];
    int i, n = 0, ix[2] = { -1, -1 };
    asparagus(&bp, 1);
    blueprint_spawn(&bp, &c, 0.0, 0, 0);
    for (i = 0; i < c.nparts && n < 2; i++)
        if (c.parts[i].def == P_TANK_1x4) ix[n++] = i;
    CHECK(n == 2);
    if (n != 2) return;
    light(&c);
    for (i = 0; i < 2; i++) f0[i] = (double)c.parts[ix[i]].fuel;
    burn(&c, 8.0);
    for (i = 0; i < 2; i++) f[i] = (double)c.parts[ix[i]].fuel;
    printf("  boosters after 8 s: %.0f / %.0f kg (of %.0f / %.0f)\n", f[0], f[1], f0[0], f0[1]);
    CHECK(f[0] < f0[0] - 100.0 && f[1] < f0[1] - 100.0);   // both are being drained
    CHECK_NEAR(f[0], f[1], 0.01 * f0[0]);                   // and by the same amount
}
