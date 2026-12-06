// test_asteroids.c - Ceres, Vesta and Eros (ASK-A1): small worlds round the Sun you can fly to,
// warp to, land on and save on, and a version-7 save (15 bodies) still loads.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/goals.h"
#include "sim/orbit.h"
#include "sim/terrain.h"
#include "sim/transfer.h"
#include "../source/game/worldsave_fmt.h"

int nav_test_orbit(World *w, int body, double alt, double ang);   // test_transfer.c

static const int k_ast[3] = { BODY_CERES, BODY_VESTA, BODY_EROS };

TEST(asteroid_table) {
    int i;
    bodies_init();
    for (i = 0; i < 3; i++) {
        const Body *b = &g_bodies[k_ast[i]];
        CHECK(b->name != NULL && b->parent == BODY_SUN && b->hasSurface && b->atmoHeight == 0.0);
        CHECK_MSG(b->orbitRadius > g_bodies[BODY_EARTH].orbitRadius && b->orbitRadius < g_bodies[BODY_JUPITER].orbitRadius,
                  "%s is not between Earth and Jupiter", b->name);
        // never inside Mars's sphere of influence (Eros's orbit runs just inside Mars's)
        CHECK_MSG(fabs(b->orbitRadius - g_bodies[BODY_MARS].orbitRadius) > 4.0 * (g_bodies[BODY_MARS].soi + b->soi),
                  "%s runs too close to Mars", b->name);
        CHECK(b->soi >= 3.0 * b->radius);
        CHECK(body_surface_g(k_ast[i]) > 0.0 && body_surface_g(k_ast[i]) < 0.05 * 9.81);   // small worlds
    }
}

// The NAVIGATE TO planner finds a way from low Earth orbit to each asteroid, from many start angles.
TEST(asteroid_trip_plans) {
    static World w;
    int i, k;
    for (i = 0; i < 3; i++)
        for (k = 0; k < 6; k++) {
            TransferPlan p;
            int ci, ok;
            ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.5 + (double)k);
            w.time = 4.0e6 * (double)k;   // the planets stand elsewhere each time
            tf_place(&w, ci, BODY_EARTH, 0.5 + (double)k, 46000.0, 0, 0.0,
                     sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 46000.0)));
            ok = transfer_plan(&w, ci, k_ast[i], &p);
            printf("  [asteroid trip] %s start %d: ok %d enc %d, burn in %.0f d, dv %.0f, trip %.0f d, '%s'\n",
                   g_bodies[k_ast[i]].name, k, ok, p.encounter, (p.tBurn - w.time) / 86400.0, p.dv,
                   (p.tArrive - p.tBurn) / 86400.0, p.why);
            CHECK_MSG(ok && p.ok && p.encounter && p.legTarget == k_ast[i], "%s start %d: %s",
                      g_bodies[k_ast[i]].name, k, p.why);
        }
}

// A Sun orbit that passes `miss` metres from the asteroid's centre at time tHit, flying `vrel`
// m/s past it at angle `dir`. Returns the start state (around the Sun) at time tHit - dt.
static void aim_at(int body, double tHit, double dt, double vrel, double dir, double miss, Vec2d *r0, Vec2d *v0) {
    double gm = g_bodies[BODY_SUN].gm;
    Vec2d pk = v2d_sub(body_pos(body, tHit), body_pos(BODY_SUN, tHit));
    Vec2d vk = v2d_sub(body_vel(body, tHit), body_vel(BODY_SUN, tHit));
    Vec2d u = v2d(cos(dir), sin(dir)), side = v2d(-sin(dir), cos(dir)), want, rT, vT;
    int it;
    Orbit o;
    want = v2d_add(pk, v2d_scale(side, miss));
    *v0 = v2d_add(vk, v2d_scale(u, vrel));
    *r0 = v2d_sub(want, v2d_scale(*v0, dt));
    for (it = 0; it < 12; it++) {   // shoot: shift the start until the path passes the aim point
        orbit_from_state(&o, BODY_SUN, gm, *r0, *v0, tHit - dt);
        orbit_state_at(&o, tHit, &rT, &vT);
        *r0 = v2d_add(*r0, v2d_sub(want, rT));
    }
}

// The orbit predictor sees each asteroid coming, even tiny Eros (17 km wide sphere of
// influence), for many arrival times, directions and miss distances.
TEST(asteroid_encounter_found) {
    int i, k;
    bodies_init();
    for (i = 0; i < 3; i++) {
        int found = 0, tries = 0;
        for (k = 0; k < 24; k++) {
            double soi = g_bodies[k_ast[i]].soi, tHit = 3.0e6 + 1.7e6 * (double)k, dt = 2.0e5;
            double miss = soi * (0.1 + 0.07 * (double)(k % 10)), te = -1.0;
            Vec2d r0, v0;
            Orbit o;
            int child = -1;
            aim_at(k_ast[i], tHit, dt, 1500.0 + 300.0 * (double)(k % 7), 0.9 * (double)k, miss, &r0, &v0);
            orbit_from_state(&o, BODY_SUN, g_bodies[BODY_SUN].gm, r0, v0, tHit - dt);
            tries++;
            if (orbit_find_encounter(&o, tHit - dt, tHit + dt, &child, &te) && child == k_ast[i] && te < tHit) found++;
            else printf("  [asteroid enc] %s try %d missed (child %d at %.0f)\n", g_bodies[k_ast[i]].name, k, child, te);
        }
        printf("  [asteroid enc] %s: %d of %d seen\n", g_bodies[k_ast[i]].name, found, tries);
        CHECK_MSG(found == tries, "%s: only %d of %d encounters seen", g_bodies[k_ast[i]].name, found, tries);
    }
}

// Time warp at 100000x drops to 1x at each asteroid's edge and the craft enters its sphere.
TEST(asteroid_warp_stops_at_edge) {
    static World w;
    static Craft bp;
    int i, k;
    tf_ref2(&bp);
    for (i = 0; i < 3; i++)
        for (k = 0; k < 4; k++) {
            int ci, j, stops = 0, stepsIn = 0;
            double tHit = 5.0e6 + 2.3e6 * (double)k, dt = 2.0e5;
            Vec2d r0, v0;
            memset(&w, 0, sizeof w);
            ci = tf_spawn(&w, &bp);
            w.time = tHit - dt;
            aim_at(k_ast[i], tHit, dt, 1800.0, 1.3 * (double)k, 0.3 * g_bodies[k_ast[i]].soi, &r0, &v0);
            tf_place(&w, ci, BODY_SUN, 0.0, 1e10, 0, 0.0, 0.0);   // clears the pad state
            w.crafts[ci].pos = v2d_add(body_pos(BODY_SUN, w.time), r0);
            w.crafts[ci].vel = v2d_add(body_vel(BODY_SUN, w.time), v0);
            w.warpIndex = 10;
            for (j = 0; j < 200000 && w.time < tHit + dt; j++) {
                int e;
                world_step(&w, TF_DT);
                for (e = 0; e < w.nevents; e++)
                    if (w.events[e].type == EV_WARP_STOP && w.events[e].part == WARP_WHY_ENCOUNTER + k_ast[i]) stops++;
                w.nevents = 0;
                if (w.crafts[ci].soi == k_ast[i] && ++stepsIn > 5) break;
            }
            printf("  [asteroid warp] %s try %d: soi %d, warp %d, stops %d, %.0f s before the aim time\n",
                   g_bodies[k_ast[i]].name, k, w.crafts[ci].soi, w.warpIndex, stops, tHit - w.time);
            CHECK_MSG(w.crafts[ci].soi == k_ast[i] && w.warpIndex == 0 && stops == 1, "%s try %d: soi %d warp %d stops %d",
                      g_bodies[k_ast[i]].name, k, w.crafts[ci].soi, w.warpIndex, stops);
        }
}

// A legged lander let down gently comes to rest on each asteroid, whole, and stays there.
static void lander_bp(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(bp);
}

TEST(asteroid_landing_stays_put) {
    static World w;
    static Craft bp;
    int i, k, p;
    lander_bp(&bp);
    for (i = 0; i < 3; i++)
        for (k = 0; k < 4; k++) {
            int ci;
            double ang = 0.4 + 1.6 * (double)k, h;
            Craft *c;
            Vec2d rp;
            memset(&w, 0, sizeof w);
            ci = tf_spawn(&w, &bp);
            c = &w.crafts[ci];
            for (p = 0; p < c->nparts; p++)
                if (g_parts[c->parts[p].def].kind == PK_LEGS) { c->parts[p].state |= PS_ACTIVE; c->parts[p].anim = 1.0f; }
            craft_recompute(c);
            tf_place(&w, ci, k_ast[i], ang, 12.0, 1, -0.8, 0.0);
            c->sas = 1;
            tf_run(&w, 120.0);
            c = &w.crafts[ci];
            rp = tf_rel_pos(&w, ci);
            h = v2d_len(rp) - g_bodies[k_ast[i]].radius - terrain_height(k_ast[i], atan2(rp.y, rp.x));
            printf("  [asteroid land] %s site %d: alive %d grounded %d parts %d/%d, %.1f m up, %.2f m/s\n",
                   g_bodies[k_ast[i]].name, k, c->alive, c->grounded, c->nparts, bp.nparts, h, v2d_len(tf_rel_vel(&w, ci)));
            CHECK_MSG(c->alive && c->grounded && c->nparts == bp.nparts && c->soi == k_ast[i] && h < 10.0,
                      "%s site %d: not down whole", g_bodies[k_ast[i]].name, k);
            tf_run(&w, 300.0);   // and it stays
            CHECK_MSG(w.crafts[ci].alive && w.crafts[ci].grounded && v2d_len(tf_rel_vel(&w, ci)) < 0.2,
                      "%s site %d: drifted off", g_bodies[k_ast[i]].name, k);
        }
}

// ---------- saves ----------

// A world with a craft landed on Eros and goals on Vesta saves and loads with them.
TEST(asteroid_save_round_trip) {
    static World w;
    static Craft bp;
    static unsigned char buf[60000];
    char name[WSFMT_NAME_LEN];
    size_t n;
    int ci;
    memset(&w, 0, sizeof w);
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EROS, 1.0, 1.0, 1, 0.0, 0.0);
    w.crafts[ci].been = 1u << BODY_EROS;
    w.goals[BODY_VESTA] = 3;
    w.goals[BODY_EROS] = 2;
    n = wsfmt_encode(&w, &bp, "AST", buf, sizeof buf);
    CHECK(n > 0);
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK);
    CHECK(w.crafts[ci].soi == BODY_EROS && w.crafts[ci].been == 1u << BODY_EROS);
    CHECK(w.goals[BODY_VESTA] == 3 && w.goals[BODY_EROS] == 2 && w.goals[BODY_CERES] == 0);
}

// A version-7 save from 0.2.0 (15 bodies; made with the 0.2.0 code on 2026-12-03): a craft in
// orbit at Titan, all goals ticked except some at Titan, and one flag on Titan.
TEST(asteroid_v7_save_with_15_bodies_loads) {
    static World w;
    static Craft bp;
    static unsigned char buf[20000];
    char name[WSFMT_NAME_LEN];
    size_t n;
    int b, i, found = -1;
    FILE *f = fopen("tests/fixtures/worldsave_v7_15.sav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    CHECK(n > 5 && buf[4] == 7);
    memset(&w, 0x5A, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_OK);
    for (b = 0; b <= BODY_TITAN; b++)
        CHECK_MSG(w.goals[b] == (b == BODY_TITAN ? 3u : goals_possible(b) & 0xFFu), "%s goals lost", g_bodies[b].name);   // v7 held 8 kinds
    CHECK(w.goals[BODY_CERES] == 0 && w.goals[BODY_VESTA] == 0 && w.goals[BODY_EROS] == 0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive && w.crafts[i].soi == BODY_TITAN) found = i;
    CHECK(found >= 0);
    if (found < 0) return;
    CHECK(w.crafts[found].been == ((1u << BODY_TITAN) | (1u << BODY_MOON)));
    CHECK(w.crafts[found].rec.flown == 1 && w.crafts[found].rec.topAlt == 123456.0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)   // v7 had no debug-moved mark: nobody is marked
        if (w.crafts[i].alive) CHECK(w.crafts[i].teleported == 0);
    CHECK(w.nflags == 1 && w.flags[0].body == BODY_TITAN && strcmp(w.flags[0].label, "T1") == 0);
    CHECK(strcmp(name, "V7") == 0);
}
