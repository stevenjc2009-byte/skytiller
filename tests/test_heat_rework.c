// test_heat_rework.c - the heat rework (agent heat-a): the bottom-screen gauge layout, the HUD heat
// bar reading active equipment only, a part that reaches maxTemp blowing up (fireball + shake +
// boom, not a silent vanish), and the small bar drawn on a hot part (its fraction rule).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/heat.h"
#include "sim/resources.h"
#include "sim/staging.h"
#include "game/hud_layout.h"
#include "game/flight_shake.h"
#include "game/flight_snd_logic.h"

// ---- gauge layout (bottom screen panel, hud_gauges.c) ----

typedef struct { const char *name; int x, y, w, h; } GRect;

static const GRect k_gauges[] = {
    { "stage", HUDG_COL_X(0), HUDG_ROW1_Y, HUDG_COL_W, HUDG_GAUGE_H },
    { "fuel", HUDG_COL_X(1), HUDG_ROW1_Y, HUDG_COL_W, HUDG_GAUGE_H },
    { "mono", HUDG_COL_X(2), HUDG_ROW1_Y, HUDG_COL_W, HUDG_GAUGE_H },
    { "ore/gas", HUDG_COL_X(3), HUDG_ROW1_Y, HUDG_COL_W, HUDG_GAUGE_H },
    { "power", HUDG_POWER_X, HUDG_ROW2_Y, HUDG_HALF_W, HUDG_GAUGE_H },
    { "heat", HUDG_HEAT_X, HUDG_ROW2_Y, HUDG_HALF_W, HUDG_GAUGE_H },
};
#define NGAUGE ((int)(sizeof k_gauges / sizeof k_gauges[0]))

static int goverlap(const GRect *a, const GRect *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

TEST(heatgauge_layout_inside_panel_and_apart) {
    int i, j;
    for (i = 0; i < NGAUGE; i++) {
        const GRect *g = &k_gauges[i];
        CHECK_MSG(g->x >= 0 && g->y >= 0 && g->x + g->w <= HUDG_PANEL_W && g->y + g->h <= HUDG_PANEL_H,
                  "gauge %s outside the %d x %d panel", g->name, HUDG_PANEL_W, HUDG_PANEL_H);
        for (j = i + 1; j < NGAUGE; j++)
            CHECK_MSG(!goverlap(g, &k_gauges[j]), "gauges %s and %s overlap", g->name, k_gauges[j].name);
    }
}

TEST(heatgauge_layout_heat_under_mono_and_half_width) {
    // heat sits in the bottom row under MONO, power beside it, each half of the row
    CHECK(HUDG_ROW2_Y > HUDG_ROW1_Y);
    CHECK(HUDG_HEAT_X == HUDG_COL_X(2));
    CHECK(HUDG_POWER_X == HUDG_COL_X(0));
    CHECK(HUDG_HEAT_X >= HUDG_POWER_X + HUDG_HALF_W);          // power ends before heat starts
    CHECK(HUDG_HEAT_X + HUDG_HALF_W == HUDG_COL_X(3) + HUDG_COL_W);   // heat ends where the last column ends
    CHECK(HUDG_COL_X(3) + HUDG_COL_W + HUDG_PAD <= HUDG_PANEL_W);
}

// ---- helpers ----

// Pod + tank + radial drill + refinery, upright. Returns the craft index.
static int with_equipment(World *w, int *tank, int *drill, int *conv) {
    Craft bp;
    int pod, t;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    *tank = t;
    *drill = blueprint_attach(&bp, P_DRILL_S, t, ATT_SIDE_R, 0.0f, 0);
    *conv = blueprint_attach(&bp, P_CONVERTER, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(t >= 0 && *drill >= 0 && *conv >= 0);   // every attach found room
    {
        int ci = tf_spawn(w, &bp);
        w->crafts[ci].rot = 0.0;
        CHECK(w->crafts[ci].nparts == 4);
        return ci;
    }
}

static void all_cool(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) c->parts[i].temp = 290.0f;
}

// ---- part bar fraction ----

TEST(heatbar_fraction_hidden_below_threshold_and_clamped) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv);
    Part *p = &w.crafts[ci].parts[tank];
    float lim = g_parts[p->def].maxTemp;
    p->temp = 290.0f;
    CHECK(heat_bar_frac(p) == 0.0f);
    p->temp = 3.0f;                                     // colder than the reference: still 0, never negative
    CHECK(heat_bar_frac(p) == 0.0f && heat_part_frac(p) == 0.0f);
    p->temp = 290.0f + 0.39f * (lim - 290.0f);          // just under the threshold: hidden
    CHECK(heat_bar_frac(p) == 0.0f);
    CHECK_NEAR(heat_part_frac(p), 0.39, 1e-4);          // ... though the part is a little warm
    p->temp = 290.0f + 0.5f * (lim - 290.0f);           // shown, proportional
    CHECK_NEAR(heat_bar_frac(p), 0.5, 1e-4);
    p->temp = lim;                                      // at the limit: full
    CHECK_NEAR(heat_bar_frac(p), 1.0, 1e-4);
    p->temp = lim * 3.0f;                               // way over: clamped to 1
    CHECK(heat_bar_frac(p) == 1.0f && heat_part_frac(p) == 1.0f);
}

// ---- HUD heat = active equipment only ----

TEST(heathud_reads_equipment_heat_not_reentry) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv);
    Craft *c = &w.crafts[ci];
    float before, lim = g_parts[c->parts[drill].def].maxTemp;
    CHECK(heat_has_equipment(c));
    all_cool(c);
    before = heat_equip_frac(c);
    CHECK_NEAR(before, 0.0, 1e-6);
    // re-entry cooks the hull (pod, tank): the HUD number must not move
    c->parts[0].temp = g_parts[c->parts[0].def].maxTemp * 0.95f;
    c->parts[tank].temp = g_parts[c->parts[tank].def].maxTemp * 0.95f;
    CHECK_NEAR(heat_equip_frac(c), before, 1e-6);
    // an equipment part warming up does move it, in proportion to its own limit
    c->parts[drill].temp = 290.0f + 0.5f * (lim - 290.0f);
    CHECK_NEAR(heat_equip_frac(c), 0.5, 1e-3);
    // hottest equipment part wins
    c->parts[conv].temp = 290.0f + 0.8f * (g_parts[c->parts[conv].def].maxTemp - 290.0f);
    CHECK_NEAR(heat_equip_frac(c), 0.8, 1e-3);
}

TEST(heathud_no_equipment_means_no_gauge) {
    static World w;
    Craft bp;
    int pod, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    CHECK(!heat_has_equipment(&w.crafts[ci]));
    w.crafts[ci].parts[0].temp = 1000.0f;
    CHECK(heat_equip_frac(&w.crafts[ci]) == 0.0f);
}

// ---- equipment actually heats up (only while it works) and the radiator hook ----

TEST(heatequip_active_equipment_warms_and_idle_does_not) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv), i;
    Craft *c = &w.crafts[ci];
    float t0;
    all_cool(c);
    // off: nothing happens
    for (i = 0; i < 600; i++) heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0);
    CHECK_NEAR(heat_equip_frac(c), 0.0, 1e-3);
    // refinery switched on and working (no reason to idle): it heats, drill (off) and hull do not
    c->parts[conv].state |= PS_DEPLOYED;
    c->resWhy = 0;
    t0 = c->parts[conv].temp;
    for (i = 0; i < 120; i++) heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0);
    CHECK_MSG(c->parts[conv].temp > t0 + 20.0f, "refinery %.1f -> %.1f K", (double)t0, (double)c->parts[conv].temp);
    CHECK(c->parts[drill].temp < 292.0f && c->parts[tank].temp < 292.0f);
    CHECK(heat_equip_frac(c) > 0.05f);
    // the same refinery told "NO ORE" (idle): it stops adding heat and slowly gives it up
    c->resWhy = RES_WHY_NO_ORE << RES_WHY_CONV_SHIFT;
    t0 = c->parts[conv].temp;
    for (i = 0; i < 120; i++) heat_step(&w, ci, 0.0, 0.0, 0.0, 1.0);
    CHECK(c->parts[conv].temp <= t0);
}

TEST(heatequip_on_rails_exact_step_matches_and_never_nan) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv);
    Craft *c = &w.crafts[ci];
    all_cool(c);
    c->parts[drill].state |= PS_DEPLOYED;
    c->resWhy = 0;
    heat_cool_rails(&w, ci, 60.0);
    CHECK(c->parts[drill].temp > 300.0f && isfinite((double)c->parts[drill].temp));
    CHECK(c->parts[tank].temp < 292.0f);
    heat_cool_rails(&w, ci, 1e7);                         // a huge warp step: exact, so no NaN and no overshoot;
    CHECK(!c->needSplit && !(c->parts[drill].state & PS_DESTROYED));      // the thermostat shut it off at 90% (aucost 2026-12-07)
    CHECK(isfinite((double)c->parts[drill].temp) && c->parts[drill].temp < g_parts[c->parts[drill].def].maxTemp);
}

TEST(heatequip_radiator_hook_defaults_to_zero) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv);
    CHECK(heat_radiator_power(&w.crafts[ci].parts[tank]) == 0.0);
    CHECK(heat_radiator_power(&w.crafts[ci].parts[conv]) == 0.0);
}

// ---- reaching maxTemp = a blast, not a silent vanish ----

TEST(heatblast_part_at_max_temp_explodes_and_is_removed) {
    static World w;
    int tank, drill, conv, ci = with_equipment(&w, &tank, &drill, &conv), i, n0, alive = 0;
    Craft *c = &w.crafts[ci];
    Part *p = &c->parts[tank];
    WorldEvent *e = NULL;
    all_cool(c);
    n0 = c->nparts;
    for (i = 0; i < n0; i++) c->parts[i].exposed = 0.0f;   // only the tank meets the flow
    p->exposed = 1.0f;
    p->temp = g_parts[p->def].maxTemp - 1.0f;
    w.nevents = 0;
    heat_step(&w, ci, 3000.0, 0.5, 1.0, 1.0);
    CHECK(p->state & PS_DESTROYED);
    CHECK(c->needSplit);
    for (i = 0; i < w.nevents; i++)
        if (w.events[i].type == EV_BURNUP) e = &w.events[i];
    CHECK(e != NULL);
    if (e) {
        CHECK(event_is_blast(e->type));                       // fireball + shake + boom
        CHECK(e->size >= 1.0f);                               // a 2 m tank is a real explosion
        CHECK(e->craft == ci && e->part == p->def);
    }
    CHECK(event_is_blast(EV_EXPLODE));
    CHECK(!event_is_blast(EV_SEPARATE) && !event_is_blast(EV_SHATTER) && !event_is_blast(EV_LANDED));
    world_split(&w, ci, NULL);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        int k;
        if (!w.crafts[i].alive) continue;
        for (k = 0; k < w.crafts[i].nparts; k++) {
            CHECK(!(w.crafts[i].parts[k].state & PS_DESTROYED));
            alive++;
        }
    }
    CHECK_MSG(alive == n0 - 1, "%d parts left of %d, want one less", alive, n0);
}

TEST(heatblast_makes_a_shake_and_a_boom) {
    // shake: the view hook gets the event, and a part-sized blast gives a visible kick
    float x, y, m = 0.0f, t;
    flight_shake_reset();
    flight_shake_crash(2.0, 20.0, 0.0);                       // what flight_view_crash passes for a 2 m part up high
    for (t = 0.0f; t < 0.3f; t += 0.01f) {
        flight_shake_offset(&x, &y);
        if (sqrtf(x * x + y * y) > m) m = sqrtf(x * x + y * y);
        flight_shake_update(0.01f);
    }
    CHECK_MSG(m > 1.0f && m <= SHAKE_MAX, "shake %.2f px", (double)m);
    flight_shake_reset();
    // boom: a burn-up event is heard as an explosion (small for a small part, big for a big one)
    {
        static World w;
        FlightEar ear;
        FlightSndMem mem;
        FlightSnd o;
        int pass;
        for (pass = 0; pass < 2; pass++) {
            WorldEvent *e;
            bodies_init();
            memset(&w, 0, sizeof w);
            memset(&mem, 0, sizeof mem);
            w.time = 1000.0;
            w.crafts[0].alive = 1;
            w.crafts[0].uid = 5;
            w.crafts[0].soi = BODY_EARTH;
            ear.body = BODY_EARTH;
            ear.rel = v2d(0.0, g_bodies[BODY_EARTH].radius + 1000.0);
            ear.air = 1.0f;
            w.crafts[0].pos = v2d_add(body_pos(BODY_EARTH, w.time), ear.rel);
            w.crafts[0].vel = body_vel(BODY_EARTH, w.time);
            e = &w.events[w.nevents++];
            memset(e, 0, sizeof *e);
            e->type = EV_BURNUP;
            e->t = w.time - 1.0;
            e->pos = v2d_add(body_pos(BODY_EARTH, e->t), ear.rel);
            e->size = pass ? 4.0f : 1.0f;
            flight_snd_collect(&w, &ear, 0, 0, &mem, &o);
            CHECK_MSG(o.gain[pass ? SND_BOOM_BIG : SND_BOOM_SMALL] > 0.9f, "burn-up pass %d boom gain %.2f", pass,
                      (double)o.gain[pass ? SND_BOOM_BIG : SND_BOOM_SMALL]);
        }
    }
}
