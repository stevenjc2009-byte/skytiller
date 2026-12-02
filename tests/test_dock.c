// test_dock.c - docking ports (GAME-3): a slow, lined-up approach docks with mass and
// momentum conserved; too fast / turned / off to the side does not; undock splits the craft
// back into the two it was; crew transfer moves crew between pods within the seat limits.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/staging.h"
#include "sim/simint.h"

#define ALT 300000.0

// A: pod1 (1 seat) / tank 1x2 / Wren engine, docking port on the pod's nose.
static void ship_a(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// B: pod3 (3 seats) / tank 1x1 / Wren, port on the nose.
static void ship_b(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD3);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x1, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// A in a circular orbit; B nose to nose with it: B's port face `gap` m in front of A's,
// `lat` m to the side, turned `turnDeg` off exactly facing, closing at `closing` m/s.
static int setup(World *w, double gap, double lat, double turnDeg, double closing, int *ib) {
    static Craft bpa, bpb;
    Craft cb;
    Craft *a, *b;
    Vec2f ta, tb, na, nb;
    Vec2d fa, axis, side, fb;
    int ia, pa, pb;
    const Body *e = &g_bodies[BODY_EARTH];
    ship_a(&bpa);
    ship_b(&bpb);
    ia = tf_spawn(w, &bpa);
    tf_place(w, ia, BODY_EARTH, 0.4, ALT, 0, 0.0, sqrt(e->gm / (e->radius + ALT)));
    blueprint_spawn(&bpb, &cb, 0.0, 77);
    *ib = world_add_craft(w, &cb);
    a = &w->crafts[ia];
    b = &w->crafts[*ib];
    tf_place(w, *ib, BODY_EARTH, 0.4, ALT, 0, 0.0, sqrt(e->gm / (e->radius + ALT)));
    pa = tf_find(a, P_DOCK_1);
    pb = tf_find(b, P_DOCK_1);
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return -1;
    fa = craft_local_to_world(a, ta);
    axis = v2d_rot(v2d(0.0, 1.0), a->rot);
    side = v2d_perp(axis);
    fb = v2d_add(fa, v2d_add(v2d_scale(axis, gap), v2d_scale(side, lat)));
    b->rot = a->rot + SKY_PI + turnDeg * SKY_PI / 180.0;
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, closing));
    return ia;
}

static double ang_mom(const World *w, const int *idx, int n, Vec2d c, Vec2d v) {
    double L = 0.0;
    int k;
    for (k = 0; k < n; k++) {
        const Craft *o = &w->crafts[idx[k]];
        L += (double)o->inertia * o->angv +
             (double)o->mass * v2d_cross(v2d_sub(o->pos, c), v2d_sub(o->vel, v));
    }
    return L;
}

TEST(dock_slow_approach_conserves_mass_and_momentum) {
    static World w;
    int ib, ia = setup(&w, 0.0, 0.0, 0.0, 0.3, &ib), idx[2];
    Craft *a = &w.crafts[ia], *b = &w.crafts[ib];
    double M, L0, L1;
    Vec2d P, C;
    int na = a->nparts, nb = b->nparts, crew = a->crew + b->crew;
    CHECK(ia >= 0);
    a->angv = 0.01;
    b->angv = -0.02;
    b->vel = v2d_add(b->vel, v2d_scale(v2d_rot(v2d(1.0, 0.0), a->rot), 0.2));   // drifting sideways too
    M = (double)a->mass + (double)b->mass;
    P = v2d_add(v2d_scale(a->vel, (double)a->mass), v2d_scale(b->vel, (double)b->mass));
    C = v2d_scale(v2d_add(v2d_scale(a->pos, (double)a->mass), v2d_scale(b->pos, (double)b->mass)), 1.0 / M);
    idx[0] = ia;
    idx[1] = ib;
    L0 = ang_mom(&w, idx, 2, C, v2d_scale(P, 1.0 / M));
    CHECK(dock_check(&w) == ib);
    CHECK(!w.crafts[ib].alive && a->alive && w.active == ia);
    CHECK(a->nparts == na + nb && a->crew == crew);
    CHECK_NEAR((double)a->mass, M, M * 1e-5);
    CHECK_NEAR(v2d_len(v2d_sub(a->pos, C)), 0.0, 1e-3);                  // same centre of mass
    CHECK_NEAR(v2d_len(v2d_sub(v2d_scale(a->vel, M), P)) / M, 0.0, 1e-6); // linear momentum
    L1 = ang_mom(&w, idx, 1, C, v2d_scale(P, 1.0 / M));
    CHECK_NEAR(L1, L0, fabs(L0) * 1e-4 + 1.0);                            // angular momentum
    CHECK(fabs(L0) > 100.0);                                              // (a real spin to keep)
    CHECK(dock_pairs(a) == 1);
    CHECK(a->parts[na].inv == 1 && a->parts[0].inv == 0);                 // B joined turned around
}

TEST(dock_snaps_faces_together_and_happens_in_flight) {
    static World w;
    int ib, ia = setup(&w, 0.45, 0.1, 5.0, 0.3, &ib), pa, k, docked = 0;
    Craft *a = &w.crafts[ia];
    pa = tf_find(a, P_DOCK_1);
    for (k = 0; k < 120 && !docked; k++) {   // world_step docks by itself (phys_tick)
        world_step(&w, TF_DT);
        docked = !w.crafts[ib].alive;
    }
    CHECK(docked);
    CHECK(tf_events(&w, EV_DOCKED, 1) == 1);
    {
        int pb = a->parts[pa].dockWith - 1;
        float da = g_parts[a->parts[pa].def].h * 0.5f, db = g_parts[a->parts[pb].def].h * 0.5f;
        CHECK(pb > pa && a->parts[pb].dockWith == pa + 1);
        CHECK_NEAR((double)a->parts[pb].x, (double)a->parts[pa].x, 1e-4);   // on one axis
        CHECK_NEAR((double)(a->parts[pb].y - a->parts[pa].y), (double)(da + db), 1e-4); // touching
    }
}

// A long approach (8 m at 0.4 m/s, 20 s): the other craft must not go on rails while it is
// near, or the conic and the physics step drift about 0.07 m/s apart sideways and the ports
// miss each other (found in the emulator).
TEST(dock_long_approach_stays_lined_up) {
    static World w;
    int ib, k, docked = 0;
    setup(&w, 8.0, 0.0, 0.0, 0.4, &ib);
    for (k = 0; k < (int)(25.0 / TF_DT) && !docked; k++) {
        world_step(&w, TF_DT);
        CHECK(!w.crafts[ib].alive || !w.crafts[ib].onRails);
        docked = !w.crafts[ib].alive;
    }
    CHECK(docked);
}

TEST(dock_refused_too_fast_turned_or_off_axis) {
    static World w;
    int ib;
    setup(&w, 0.3, 0.0, 0.0, 1.5, &ib);
    CHECK(dock_check(&w) == -1);                 // 1.5 m/s: too fast
    setup(&w, 0.3, 0.0, 25.0, 0.3, &ib);
    CHECK(dock_check(&w) == -1);                 // 25 deg off facing
    setup(&w, 0.3, 0.4, 0.0, 0.3, &ib);
    CHECK(dock_check(&w) == -1);                 // 0.4 m to the side
    setup(&w, 0.9, 0.0, 0.0, 0.3, &ib);
    CHECK(dock_check(&w) == -1);                 // still 0.9 m apart
    setup(&w, 0.3, 0.0, 10.0, 0.6, &ib);
    CHECK(dock_check(&w) == ib);                 // inside every limit
}

TEST(dock_undock_splits_back_into_two) {
    static World w;
    Craft orig;
    int ib, ia = setup(&w, 0.0, 0.0, 0.0, 0.2, &ib), nb, k, other;
    Vec2d V0, rel0, axis;
    double M;
    orig = w.crafts[ib];
    nb = orig.nparts;
    strcpy(w.crafts[ia].name, "SHIP A");
    strcpy(w.crafts[ib].name, "SHIP B");
    CHECK(dock_check(&w) == ib);
    M = (double)w.crafts[ia].mass;
    V0 = w.crafts[ia].vel;   // momentum is measured relative to this (float masses vs 30 km/s)
    axis = v2d_rot(v2d(0.0, 1.0), w.crafts[ia].rot);
    other = world_undock(&w, ia, -1);
    CHECK(other >= 0 && other != ia && w.crafts[other].alive && w.crafts[ia].alive);
    CHECK(w.crafts[other].nparts == nb && w.crafts[ia].nparts == 4);
    CHECK(dock_pairs(&w.crafts[ia]) == 0 && dock_pairs(&w.crafts[other]) == 0);
    // each half gets its own name back (2026-12-02: both kept the merged craft's name)
    CHECK(strcmp(w.crafts[ia].name, "SHIP A") == 0 && strcmp(w.crafts[other].name, "SHIP B") == 0);
    for (k = 0; k < nb; k++) {   // turned back upright, same shape as before docking
        const Part *p = &w.crafts[other].parts[k];
        CHECK(p->inv == 0);
        CHECK_NEAR((double)(p->x - w.crafts[other].com.x), (double)(orig.parts[k].x - orig.com.x), 1e-3);
        CHECK_NEAR((double)(p->y - w.crafts[other].com.y), (double)(orig.parts[k].y - orig.com.y), 1e-3);
    }
    CHECK_NEAR(fabs(wrap_angle(w.crafts[other].rot - orig.rot)), 0.0, 1e-6);
    {   // pushed apart at DOCK_PUSH along the port axis; momentum unchanged
        const Craft *c1 = &w.crafts[ia], *c2 = &w.crafts[other];
        Vec2d P1 = v2d_add(v2d_scale(v2d_sub(c1->vel, V0), (double)c1->mass),
                           v2d_scale(v2d_sub(c2->vel, V0), (double)c2->mass));
        rel0 = v2d_sub(c2->vel, c1->vel);
        CHECK_NEAR(v2d_dot(rel0, axis), DOCK_PUSH, 1e-3);
        CHECK_NEAR(v2d_len(P1) / M, 0.0, 1e-6);
        CHECK(c1->dockLock > 0.0f && c2->dockLock > 0.0f);
    }
    CHECK(dock_check(&w) == -1);   // no instant re-dock
    {   // each half's engine is in its current stage again: the HUD's DELTA-V reads it
        LiveStats st;
        CHECK(w.crafts[ia].nextStage == 0 && w.crafts[other].nextStage == 0);
        CHECK(craft_live_stats(&w.crafts[ia], 9.0f, 0.0f, &st) && st.dv > 0.0f);
        CHECK(craft_live_stats(&w.crafts[other], 9.0f, 0.0f, &st) && st.dv > 0.0f);
    }
}

TEST(dock_crew_transfer_respects_seats) {
    static World w;
    int ib, ia = setup(&w, 0.0, 0.0, 0.0, 0.2, &ib), podA, podB, other;
    Craft *a;
    w.crafts[ia].crew = 1;
    w.crafts[ib].crew = 0;   // B arrives empty
    CHECK(dock_check(&w) == ib);
    a = &w.crafts[ia];
    podA = tf_find(a, P_POD1);
    podB = tf_find(a, P_POD3);
    crew_sync(a);
    CHECK(crew_in_pod(a, podA) == 1 && crew_in_pod(a, podB) == 0);
    CHECK(world_crew_transfer(&w, ia, podA) == podB);
    CHECK(crew_in_pod(a, podA) == 0 && crew_in_pod(a, podB) == 1 && a->crew == 1);
    CHECK(world_crew_transfer(&w, ia, podB) == podA);   // and back
    CHECK(world_crew_transfer(&w, ia, podA) == podB);
    a->crew = 4;                                        // every seat taken: nowhere to go
    crew_sync(a);
    CHECK(world_crew_transfer(&w, ia, podA) == -1 && world_crew_transfer(&w, ia, podB) == -1);
    CHECK(crew_in_pod(a, podA) == 1 && crew_in_pod(a, podB) == 3);
    a->crew = 1;   // trim: the last pods empty first -> the one left sits in pod A
    crew_sync(a);
    CHECK(crew_in_pod(a, podA) == 1 && crew_in_pod(a, podB) == 0);
    CHECK(world_crew_transfer(&w, ia, -1) == podB);
    other = world_undock(&w, ia, -1);                   // crew leave with their pod
    CHECK(other >= 0);
    CHECK(w.crafts[ia].crew + w.crafts[other].crew == 1);
    CHECK((w.crafts[ia].crew == 1) == (tf_find(&w.crafts[ia], P_POD3) >= 0));
}

TEST(dock_no_fuel_across_pair_and_stages_follow) {
    static World w;
    int ib, ia = setup(&w, 0.0, 0.0, 0.0, 0.2, &ib), tA, maxA;
    const int eB = 7;   // parts: A pod, port, tank, engine (0-3), then B's four (4-7)
    float f, cap;
    maxA = craft_max_stage(&w.crafts[ia]);
    CHECK(dock_check(&w) == ib);
    tA = tf_find(&w.crafts[ia], P_TANK_1x2);
    craft_fuel_group(&w.crafts[ia], tA, &f, &cap);
    CHECK_NEAR((double)cap, (double)g_parts[P_TANK_1x2].fuelMax, 1e-3);   // B's tank not included
    CHECK(w.crafts[ia].parts[eB].def == P_ENG_WREN && w.crafts[ia].parts[eB].inv);
    CHECK(w.crafts[ia].parts[eB].stage > maxA);                            // B's stage after A's
}

// A port hanging under a stack faces down (its art is drawn turned over); on top it faces up.
TEST(dock_face_down_only_when_hung_below) {
    static Craft c;
    Vec2f pt, n;
    memset(&c, 0, sizeof c);
    c.nparts = 2;
    c.parts[0].def = P_TANK_1x4;
    c.parts[0].parent = -1;
    c.parts[1].def = P_DOCK_1;
    c.parts[1].parent = 0;
    c.parts[1].attach = ATT_BOTTOM;   // under the tank
    CHECK(dock_face_down(&c, 1) == 1);
    CHECK(dock_face(&c, 1, &pt, &n) && n.y < 0.0f);   // agrees with the docking face
    c.parts[1].attach = ATT_TOP;      // on the tank's nose
    CHECK(dock_face_down(&c, 1) == 0);
    CHECK(dock_face(&c, 1, &pt, &n) && n.y > 0.0f);
    CHECK(dock_face_down(&c, 0) == 0);   // not a port
}
