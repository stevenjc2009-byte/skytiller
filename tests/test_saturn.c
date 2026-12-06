// test_saturn.c - Saturn and Titan, and that every table indexed by body knows every body.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "core/mathx.h"
#include "core/vec.h"
#include "sim/atmo.h"
#include "sim/bodies.h"
#include "sim/goals.h"
#include "sim/heat.h"
#include "sim/resources.h"
#include "sim/terrain.h"
#include "sim/transfer.h"
#include "render/planettex.h"
#include "render/rocks.h"
#include "render/skydetail.h"
#include "../source/game/mapview_fmt.h"
#include "../source/game/mapview_touch.h"
#include "../source/game/worldsave_fmt.h"

void nav_test_rocket(Craft *bp, int full);                         // test_transfer.c
int nav_test_orbit(World *w, int body, double alt, double ang);

// ---------- tables ----------

TEST(saturn_ids_at_the_end) {
    CHECK(g_bodies[BODY_TITAN].name != NULL);
    if (!g_bodies[BODY_TITAN].name) return;
    CHECK(BODY_CALLISTO == 12 && BODY_SATURN == 13 && BODY_TITAN == 14 &&
          BODY_CERES == 15 && BODY_VESTA == 16 && BODY_EROS == 17 && BODY_COUNT == 18);
    CHECK(strcmp(g_bodies[BODY_SATURN].name, "Saturn") == 0 && strcmp(g_bodies[BODY_TITAN].name, "Titan") == 0);
    CHECK(g_bodies[BODY_SATURN].parent == BODY_SUN && !g_bodies[BODY_SATURN].hasSurface);
    CHECK(g_bodies[BODY_TITAN].parent == BODY_SATURN && g_bodies[BODY_TITAN].hasSurface);
    // real radii, one twentieth like the rest; 1 g = 10.44, Titan 1.352 (real figures)
    CHECK_NEAR(g_bodies[BODY_SATURN].radius, 58232e3 / 20.0, 1.0);
    CHECK_NEAR(g_bodies[BODY_TITAN].radius, 2574.7e3 / 20.0, 100.0);
    CHECK((goals_possible(BODY_SATURN) & 7u) == 1u << GOAL_ORBIT && (goals_possible(BODY_TITAN) & 7u) == 7u);   // orbit, land, flag
}

TEST(saturn_every_table_knows_every_body) {
    int b, c;
    for (b = 0; b < BODY_COUNT; b++) {
        const Body *p = &g_bodies[b];
        CHECK_MSG(p->name != NULL && p->radius > 0.0 && p->gm > 0.0, "body %d has no row", b);
        if (!p->name) return;
        Vec2d bp = body_pos(b, 0.0), up = v2d(p->radius + 10.0, 0.0);
        CHECK_MSG(p->mapColor.r || p->mapColor.g || p->mapColor.b, "%s: no map colour", p->name);
        for (c = 0; c < b; c++) {
            CHECK_MSG(strcmp(p->name, g_bodies[c].name) != 0, "%s twice", p->name);
            CHECK_MSG(p->seed != g_bodies[c].seed, "%s and %s share a seed", p->name, g_bodies[c].name);
            CHECK_MSG(pt_tex_index(b) != pt_tex_index(c), "%s and %s share a picture", p->name, g_bodies[c].name);
        }
        if (b > 0 && p->atmoHeight > 0.0) {
            CHECK_MSG(fabs(heat_ambient(b, bp, v2d_add(bp, up), 1.0, 0) - heat_ambient(b, bp, v2d_add(bp, up), 0.0, 0)) > 0.01,
                      "%s: no air temperature", p->name);
            CHECK_MSG(sk_cover(b) > 0.0f, "%s: no clouds", p->name);
            CHECK_MSG(p->skyLow.r || p->skyLow.g || p->skyLow.b, "%s: no sky colour", p->name);
        }
        if (p->hasSurface) {
            CHECK_MSG(res_ore_richness(b) > 0.0f, "%s: no ore", p->name);
            CHECK_MSG(rock_chance(b) > 0.0, "%s: no rocks", p->name);
            CHECK_MSG(p->surface.r || p->surface.g || p->surface.b, "%s: no ground colour", p->name);
            CHECK_MSG(p->terrainAmp > 0.0, "%s: flat", p->name);
        }
        CHECK(goals_possible(b) != 0);
    }
    CHECK(res_ore_richness(BODY_SATURN) == 0.0f);
    CHECK(rock_chance(BODY_SATURN) == 0.0);
}

// The picture number of each body is its line in gfx/planets.t3s.
TEST(saturn_picture_list_matches) {
    char line[128], want[32];
    int n = 0, b, i;
    FILE *f = fopen("gfx/planets.t3s", "r");
    CHECK(f != NULL);
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "planets/", 8) != 0) continue;
        for (b = 0; b < BODY_COUNT && pt_tex_index(b) != n; b++) {}
        CHECK_MSG(b < BODY_COUNT, "picture %d (%s) belongs to no body", n, line);
        if (b < BODY_COUNT) {
            snprintf(want, sizeof want, "planets/%s.png", g_bodies[b].name);
            for (i = 8; want[i]; i++) if (want[i] >= 'A' && want[i] <= 'Z') want[i] = (char)(want[i] + 32);
            CHECK_MSG(strncmp(line, want, strlen(want)) == 0, "%s has picture %s", g_bodies[b].name, line);
        }
        n++;
    }
    fclose(f);
    CHECK(n == BODY_COUNT);
}

// The map zooms out far enough for the farthest planet, and the BODIES list stays on screen.
TEST(saturn_map_fits) {
    int b, l[BODY_COUNT];
    for (b = 0; b < BODY_COUNT; b++) {
        double fit = mv_fit_radius(b), sc = 110.0 / fit;
        CHECK_MSG(sc >= MV_SCALE_MIN, "%s: the map cannot zoom out to fit", g_bodies[b].name);
        if (g_bodies[b].parent == BODY_SUN)
            CHECK_MSG(g_bodies[b].orbitRadius * 110.0 / mv_fit_radius(BODY_SUN) < 118.0, "%s's orbit is off the map", g_bodies[b].name);
        CHECK_MSG(20 + 14 * mv_cycle_list(b, l) <= 216, "%s: body list too tall", g_bodies[b].name);   // MV_BAR_Y - 2
    }
}

// ---------- saves ----------

// A version-6 save written before Saturn existed (13 goal bytes; made by the 2026-12-03 base build).
TEST(saturn_save_with_13_bodies_loads) {
    static World w;
    static Craft bp;
    static unsigned char buf[20000], out[40000];
    char name[WSFMT_NAME_LEN];
    size_t n, m;
    int b;
    FILE *f = fopen("tests/fixtures/worldsave_v6_13.sav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK);
    for (b = 0; b <= BODY_CALLISTO; b++) CHECK_MSG(w.goals[b] == (goals_possible(b) & GOALS_V4_MASK), "%s goals lost", g_bodies[b].name);
    CHECK(w.goals[BODY_SATURN] == 0 && w.goals[BODY_TITAN] == 0);
    CHECK(w.crafts[5].uid == 55 && w.nflags == 2);
    // saved again, with the new goals, it comes back
    w.goals[BODY_TITAN] = 7;
    w.goals[BODY_SATURN] = 1;
    m = wsfmt_encode(&w, &bp, name, out, sizeof out);
    CHECK(m >= n + 2);   // two more goal bytes, and the fields newer than this file
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(out, m, &w, &bp, name) == WSF_OK);
    CHECK(w.goals[BODY_TITAN] == 7 && w.goals[BODY_SATURN] == 1 && w.goals[BODY_EARTH] == 7);
}

// ---------- Titan's air and ground ----------

TEST(titan_thick_air) {
    CHECK(atmo_density(BODY_TITAN, 0.0) > 4.0 * atmo_density(BODY_EARTH, 0.0));
    CHECK(atmo_density(BODY_TITAN, 0.0) < atmo_density(BODY_VENUS, 0.0));
    CHECK(g_bodies[BODY_TITAN].atmoHeight > g_bodies[BODY_EARTH].atmoHeight);
    CHECK(atmo_density(BODY_TITAN, g_bodies[BODY_TITAN].atmoHeight + 1.0) == 0.0);
}

TEST(titan_dunes) {
    double R = g_bodies[BODY_TITAN].radius, lo = 1e9, hi = -1e9, steep = 0.0, flat = 0.0, up = 0.0, down = 0.0;
    int i, n = 40000;
    for (i = 0; i < n; i++) {
        double a = SKY_TAU * (double)i / n, h = terrain_height(BODY_TITAN, a), s;
        double d = 5.0 / R;
        s = (terrain_height(BODY_TITAN, a + d) - terrain_height(BODY_TITAN, a - d)) / 10.0;
        if (s > 0.0) up += s * s * s; else down -= s * s * s;
        s = fabs(s);
        if (h < lo) lo = h;
        if (h > hi) hi = h;
        if (s > steep) steep = s;
        if (s < 0.06) flat += 1.0 / n;
    }
    printf("  [titan ground] %.0f .. %.0f m, steepest %.2f, gentle (< 6 in 100) %.0f%%\n", lo, hi, steep, 100.0 * flat);
    CHECK(hi - lo > 400.0 && hi <= g_bodies[BODY_TITAN].terrainAmp && lo >= -g_bodies[BODY_TITAN].terrainAmp);
    CHECK(steep > 0.12 && steep < 1.2);
    CHECK(flat > 0.10);       // room to land
    CHECK_MSG(down > 1.4 * up, "dunes: steep side %.3f, gentle side %.3f", down, up);   // gentle up, steep down
}

// ---------- Titan landings ----------

static const double k_site[] = { 0.4, 1.3, 2.2, 3.5, 5.1 };
#define SITES ((int)(sizeof k_site / sizeof k_site[0]))

static double pod_height(const World *w, int ci) {
    Vec2d p = tf_rel_pos(w, ci);
    return v2d_len(p) - g_bodies[BODY_TITAN].radius - terrain_height(BODY_TITAN, atan2(p.y, p.x));
}

// Pod + chute + heat shield, let go from a low Titan orbit's speed on a path into the air.
// arm > 0: the parachute is armed when the pod is that many metres above the ground. Returns the pod alive at the end; *hit = last speed before ground.
static int pod_down(double ang, double arm, double *hit, double *secs, float *hot) {
    static World w;
    Craft bp, *c;
    int pod, ci, i, ch, touched = 0;
    double R = g_bodies[BODY_TITAN].radius + 62000.0, v = sqrt(g_bodies[BODY_TITAN].gm / R);
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    craft_recompute(c);
    tf_place(&w, ci, BODY_TITAN, ang, 62000.0, 0, -40.0, 0.8 * v);
    c->rot = ang + SKY_PI * 0.5 - SKY_PI * 0.5;      // shield towards the flight path
    ch = tf_find(c, P_CHUTE);
    *hit = 0.0;
    *hot = 0.0f;
    for (i = 0; i < 60 * 3600; i++) {
        c = &w.crafts[ci];
        if (!c->alive) break;
        touched |= c->grounded;
        if (!touched) *hit = v2d_len(tf_rel_vel(&w, ci));
        if (pod_height(&w, ci) < arm && c->nparts > ch)
            c->parts[ch].state |= PS_ARMED;
        if (c->nparts && c->parts[0].temp > *hot) *hot = c->parts[0].temp;
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (c->alive && c->grounded && v2d_len(tf_rel_vel(&w, ci)) < 0.1) break;
    }
    *secs = i * TF_DT;
    c = &w.crafts[ci];
    return c->alive && c->nparts > 0 && g_parts[c->parts[0].def].kind == PK_POD && !(c->parts[0].state & PS_DESTROYED) &&
           c->grounded;
}

TEST(titan_chute_landing) {
    int k;
    for (k = 0; k < SITES; k++) {
        double hit, secs;
        float hot;
        int ok = pod_down(k_site[k], 400.0, &hit, &secs, &hot);
        printf("  [titan chute] site %.1f: touchdown %.1f m/s after %.0f s, hottest %.0f K, %s\n", k_site[k], hit, secs, (double)hot, ok ? "safe" : "LOST");
        CHECK_MSG(ok && hit < 6.0, "site %.1f: %s at %.1f m/s", k_site[k], ok ? "down" : "lost", hit);
    }
}

// Without the parachute the pod falls shield first and hits several times harder: it breaks (ASK-A5).
TEST(titan_no_chute_is_hard) {
    int k;
    for (k = 0; k < SITES; k++) {
        double hit, secs;
        float hot;
        int ok = pod_down(k_site[k], 0.0, &hit, &secs, &hot);
        printf("  [titan no chute] site %.1f: %.1f m/s, %s\n", k_site[k], hit, ok ? "safe" : "lost");
        CHECK(!ok && hit > 4.0 && hit < 8.0);
    }
}

// A lander on its engine alone (no parachute), from 3 km up at 60 m/s.
static int rocket_down(double ang, double *hit, double *used) {
    static World w;
    Craft bp, *c;
    int pod, t, ci, i, k;
    float f0 = 0.0f, f1 = 0.0f;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LEGS, t, ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    c = &w.crafts[ci];
    craft_recompute(c);
    tf_place(&w, ci, BODY_TITAN, ang, 3000.0, 1, -50.0, 30.0);
    for (k = 0; k < c->nparts; k++) {
        PartKind kind = g_parts[c->parts[k].def].kind;
        if (kind == PK_LEGS) { c->parts[k].state |= PS_ACTIVE; c->parts[k].anim = 1.0f; }
        if (kind == PK_ENGINE) c->parts[k].state |= PS_ACTIVE;
        if (kind == PK_TANK) f0 += c->parts[k].fuel;
    }
    c->sas = 1;
    *hit = 0.0;
    for (i = 0; i < 60 * 400; i++) {
        Vec2d p, v, u, tg;
        double vr, vt, h, g, want, acc;
        c = &w.crafts[ci];
        if (!c->alive) return 0;
        p = tf_rel_pos(&w, ci); v = tf_rel_vel(&w, ci);
        u = v2d_norm(p); tg = v2d(-u.y, u.x);
        vr = v2d_dot(v, u); vt = v2d_dot(v, tg);
        h = v2d_len(p) - g_bodies[BODY_TITAN].radius - terrain_height(BODY_TITAN, atan2(p.y, p.x)) - 4.0;
        g = body_surface_g(BODY_TITAN);
        want = -fmax(1.5, sqrt(2.0 * 1.0 * fmax(h - 6.0, 0.0)));   // a steady 1 m/s^2 slow-down
        acc = g + 2.0 * (want - vr);
        c->throttle = (float)clampd(acc * (double)c->mass / 30000.0, 0.0, 1.0);
        if (c->grounded) c->throttle = 0.0f;
        tf_steer(c, atan2(u.y, u.x) - SKY_PI * 0.5 + clampd(0.06 * vt, -0.35, 0.35));
        if (!c->grounded) *hit = v2d_len(v);
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (w.crafts[ci].grounded && v2d_len(tf_rel_vel(&w, ci)) < 0.05) break;
    }
    c = &w.crafts[ci];
    for (k = 0; k < c->nparts; k++) if (g_parts[c->parts[k].def].kind == PK_TANK) f1 += c->parts[k].fuel;
    *used = (double)(f0 - f1);
    return c->alive && c->grounded && c->nparts == bp.nparts;
}

TEST(titan_rocket_landing) {
    int k;
    for (k = 0; k < SITES; k++) {
        double hit, used = 0.0;
        int ok = rocket_down(k_site[k], &hit, &used);
        printf("  [titan rocket] site %.1f: touchdown %.1f m/s, %.0f kg of fuel, %s\n", k_site[k], hit, used, ok ? "whole" : "BROKEN");
        CHECK_MSG(ok, "site %.1f: %.1f m/s", k_site[k], hit);
    }
}

// ---------- getting there ----------

TEST(saturn_trip_plans) {
    static World w;
    static const struct { int from; double alt; int to, leg, multi; } k[] = {
        { BODY_EARTH, 46000.0, BODY_SATURN, BODY_SATURN, 0 }, { BODY_EARTH, 46000.0, BODY_TITAN, BODY_SATURN, 1 },
        { BODY_SATURN, 300000.0, BODY_TITAN, BODY_TITAN, 0 }, { BODY_TITAN, 70000.0, BODY_SATURN, BODY_SATURN, 0 },
        { BODY_JUPITER, 300000.0, BODY_SATURN, BODY_SATURN, 0 }, { BODY_SATURN, 300000.0, BODY_EARTH, BODY_EARTH, 0 },
        { BODY_TITAN, 70000.0, BODY_EARTH, BODY_SATURN, 1 } };
    unsigned i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        TransferPlan p;
        int ci = nav_test_orbit(&w, k[i].from, k[i].alt, 1.0);
        int ok = transfer_plan(&w, ci, k[i].to, &p);
        printf("  [trip] %s -> %s: ok %d enc %d leg %s, burn in %.1f d, dv %.0f, capture %.0f, trip %.0f d, '%s'\n",
               g_bodies[k[i].from].name, g_bodies[k[i].to].name, ok, p.encounter, g_bodies[p.legTarget].name,
               (p.tBurn - w.time) / 86400.0, p.dv, p.dvCapture, (p.tArrive - p.tBurn) / 86400.0, p.why);
        CHECK_MSG(ok && p.ok, "%s -> %s: %s", g_bodies[k[i].from].name, g_bodies[k[i].to].name, p.why);
        CHECK(p.legTarget == k[i].leg && p.multiLeg == k[i].multi);
        if (p.legKind == LEG_SIBLING)
            CHECK_MSG(fabs(p.rpArrive - p.rpGoal) < 0.1 * p.rpGoal, "%s -> %s: arrives at %.0f km, wanted %.0f", g_bodies[k[i].from].name,
                      g_bodies[k[i].to].name, p.rpArrive / 1e3, p.rpGoal / 1e3);
        CHECK_MSG(p.legKind == LEG_PARENT || p.encounter, "%s -> %s misses", g_bodies[k[i].from].name, g_bodies[k[i].to].name);
    }
}
