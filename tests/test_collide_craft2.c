// test_collide_craft2.c - craft against craft, continued: own ladder, thin parts at high speed,
// docking ports, host cost, physics range, inactive crafts with open arrays, old fairing halves.
#include "test_collide_util.h"

TEST(cc_astronaut_on_its_own_ladder_is_left_alone) {
    static World w;
    Craft a;
    int ia, ie, k;
    Vec2d p0;
    world_init(&w);
    mk(&a, P_POD1);
    a.crew = 1;
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    ie = world_eva(&w);
    CHECK(ie >= 0 && w.crafts[ia].uid != 0);
    w.crafts[ie].evaHost = w.crafts[ia].uid;                // holding the pod's ladder
    for (k = 0; k < 600; k++) collide_craft_step(&w, DT);
    w.crafts[ie].pos = v2d_add(w.crafts[ia].pos, v2d(0.3, 0.0));   // deep inside the pod
    w.crafts[ie].vel = w.crafts[ia].vel;
    p0 = w.crafts[ie].pos;
    collide_craft_step(&w, DT);
    CHECK(w.crafts[ie].pos.x == p0.x && w.crafts[ie].pos.y == p0.y);   // not pushed out: it holds the ladder
}

TEST(cc_thin_wing_is_hit_at_high_speed_not_skipped) {
    static World w;
    Craft a, b;
    int ia, ib, wing;
    double x;
    world_init(&w);
    mk(&a, P_PROBE);
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    craft_recompute(&a);
    open_part(&a, wing);
    mk(&b, P_TANK_1x1);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    x = 4.0 - (double)w.crafts[ia].com.x;
    ib = place(&w, &b, x, -1.4, 0.0, -200.0);               // 3.3 m per step: starts above the wing, ends below it
    (void)ib;
    collide_craft_step(&w, DT);
    CHECK(alive_parts(&w.crafts[ia]) == 1);                 // swept: the wing was hit on the way
}

// Docking: ports inside the dock.h limits dock (nothing bounces), too fast / skewed ones collide.
static void ship_a(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static double g_port_vsep;   // dock_run with gap < 0: separation speed along the port axis after one collide step

static int dock_run(double gap, double closing, int *docked) {
    static World w;
    static Craft bpa, bpb;
    Craft cb, *a, *b;
    Vec2f ta, tb, na, nb;
    Vec2d fa, axis, fb;
    int ia, ib, k, pa, pb;
    const Body *e = &g_bodies[BODY_EARTH];
    ship_a(&bpa);
    ship_a(&bpb);
    ia = tf_spawn(&w, &bpa);
    tf_place(&w, ia, BODY_EARTH, 0.4, 3.0e5, 0, 0.0, sqrt(e->gm / (e->radius + 3.0e5)));
    blueprint_spawn(&bpb, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    tf_place(&w, ib, BODY_EARTH, 0.4, 3.0e5, 0, 0.0, sqrt(e->gm / (e->radius + 3.0e5)));
    a = &w.crafts[ia];
    b = &w.crafts[ib];
    pa = tf_find(a, P_DOCK_1);
    pb = tf_find(b, P_DOCK_1);
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return -1;
    fa = craft_local_to_world(a, ta);
    axis = v2d_rot(v2d(0.0, 1.0), a->rot);
    fb = v2d_add(fa, v2d_scale(axis, gap));
    b->rot = a->rot + SKY_PI;
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, closing));
    if (gap < 0.0) {
        collide_craft_step(&w, DT);
        g_port_vsep = v2d_dot(v2d_sub(w.crafts[ib].vel, w.crafts[ia].vel), axis);
        *docked = 0;
        return alive_parts(&w.crafts[ia]);
    }
    for (k = 0; k < 400; k++) { world_step(&w, DT); w.nevents = 0; }
    *docked = !w.crafts[ib].alive;
    return w.crafts[ia].alive ? alive_parts(&w.crafts[ia]) : 0;
}

TEST(cc_ports_in_limits_dock_instead_of_bouncing) {
    int docked = 0, parts, n0;
    static Craft bp;
    ship_a(&bp);
    n0 = bp.nparts;
    parts = dock_run(1.2, 0.5, &docked);                    // slow, lined up: docks
    CHECK(docked);
    CHECK(parts == 2 * n0);                                 // both crafts, every part
    parts = dock_run(1.2, 6.0, &docked);                    // far too fast: no dock
    CHECK(!docked);
    parts = dock_run(-0.02, 1.8, &docked);                  // faces touching at 1.8 m/s (over the dock limit, under 2x): soft
    CHECK(!docked && parts == n0);                          // no dock, nothing broke
    CHECK(g_port_vsep > 0.0 && g_port_vsep < 0.4);          // soft: pushed to 0.3 m/s, not bounced (hard would be 0.25 * 1.8 = 0.45)
}

// Host cost of the whole step: 12 crafts in a cluster, every circle overlapping, boxes mostly not.
TEST(cc_host_cost) {
    static World w;
    static Craft bp;
    int k, i, n = 0;
    clock_t t0;
    double us;
    world_init(&w);
    tf_ref2(&bp);
    for (i = 0; i < 12; i++) {
        Craft c = bp;
        craft_recompute(&c);
        place(&w, &c, (double)(i % 4) * 9.0, (double)(i / 4) * 60.0, 0.0, 0.0);
    }
    t0 = clock();
    for (k = 0; k < 2000; k++) n += collide_craft_step(&w, DT) >= 0;
    us = (double)(clock() - t0) * 1e6 / (double)CLOCKS_PER_SEC / 2000.0;
    printf("  collide_craft_step: %.1f us per call, 12 crafts (%d calls)\n", us, n);
    CHECK(us < 1500.0);
}

// A craft close to the active one is not put on rails (a rails craft cannot be rammed); a far one is.
TEST(cc_near_craft_stays_in_physics_far_one_goes_on_rails) {
    static World w;
    Craft a, b, c;
    int ia, ib, ic, k;
    world_init(&w);
    mk(&a, P_TANK_1x2);
    mk(&b, P_TANK_1x1);
    mk(&c, P_TANK_1x1);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    ib = place(&w, &b, 150.0, 0.0, 0.0, 0.0);
    ic = place(&w, &c, 2000.0, 0.0, 0.0, 0.0);
    w.active = ia;
    for (k = 0; k < 5; k++) world_step(&w, DT);
    CHECK(!w.crafts[ib].onRails);
    CHECK(w.crafts[ic].onRails);
    CHECK(collide_craft_keep_physics(&w, ib) && !collide_craft_keep_physics(&w, ic));
}

// Whole path through world_step: the other craft starts on rails 700 m off, drifts into an open array
// at 20 m/s, and the array becomes pieces while the probe stays.
TEST(cc_world_step_ram_of_inactive_craft_with_open_array) {
    static World w;
    Craft a, b;
    int ia, ib, wing, k;
    double tip;
    world_init(&w);
    mk(&a, P_PROBE);
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    open_part(&a, wing);
    craft_recompute(&a);
    mk(&b, P_TANK_1x1);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    tip = 0.8 + (double)g_parts[P_SOLAR_ARRAY].w * 0.5 + (double)g_parts[P_SOLAR_ARRAY].deployLen - (double)w.crafts[ia].com.x;
    ib = place(&w, &b, tip + 700.0, 0.0, -20.0, 0.0);
    w.active = ia;
    world_step(&w, DT);
    CHECK(w.crafts[ib].onRails);                         // far: on rails, like the game does
    for (k = 0; k < 60 * 60 && w.crafts[ia].nparts > 1; k++) world_step(&w, DT);
    CHECK_MSG(w.crafts[ia].nparts == 1, "no hit after %d ticks", k);
    CHECK(w.crafts[ia].parts[0].def == P_PROBE);
    CHECK(debris_count(&w) > 0);
}

// The old one-part fairing (aux > 0, from old saves): its two halves start around the payload.
TEST(cc_old_fairing_halves_leave_without_a_bump) {
    static World w;
    static Craft bp;
    int probe, base, ci, k, i, destroyed = 0, marked = 0, halves = 0;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    base = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_1x1, base, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.4, 3.0e5, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3.0e5)));
    base = tf_find(&w.crafts[ci], P_FAIRING_2);
    w.crafts[ci].parts[base].aux = 3.0f;
    w.crafts[ci].parts[base].stage = w.crafts[ci].nextStage;
    staging_fire(&w, ci);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        if (!w.crafts[i].alive || !(w.crafts[i].parts[0].state & PS_HALF)) continue;
        halves++;
        if (w.crafts[i].ncTime > 0.0f && w.crafts[i].ncGroup == w.crafts[ci].ncGroup) marked++;
    }
    CHECK_MSG(halves == 2, "halves %d", halves);
    CHECK_MSG(marked == 2, "marked %d", marked);
    for (k = 0; k < 240; k++) { world_step(&w, DT); destroyed += tf_events(&w, EV_EXPLODE, 1) + tf_events(&w, EV_SHATTER, 1); }
    CHECK(destroyed == 0);
}

// Someone walking under a landed ship is not stopped by its open legs (they could never get back to the pod).
// A rocket's part still hits them.
static double leg_pass_speed(int astronaut) {
    static World w;
    Craft a, b;
    int ia, ib, legs, k;
    Vec2f hg, ft;
    Vec2d at;
    world_init(&w);
    mk(&a, P_POD1);
    legs = add(&a, P_LEGS, 0.8f, -0.4f, 0);
    open_part(&a, legs);
    a.crew = 1;
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    if (astronaut) ib = world_eva(&w);
    else {
        mk(&b, P_BATT_1);
        ib = place(&w, &b, 30.0, 0.0, 0.0, 0.0);
    }
    CHECK(ib >= 0);
    for (k = 0; k < 600; k++) collide_craft_step(&w, DT);   // the grace after stepping out is over
    hg = part_leg_hinge(&w.crafts[ia].parts[legs]);
    ft = part_leg_foot(&w.crafts[ia].parts[legs]);
    at = v2d((double)((hg.x + ft.x) * 0.5f - w.crafts[ia].com.x) + 0.2, (double)((hg.y + ft.y) * 0.5f - w.crafts[ia].com.y));
    w.crafts[ib].pos = v2d_add(w.crafts[ia].pos, at);
    w.crafts[ib].vel = v2d_add(w.crafts[ia].vel, v2d(-1.0, 0.0));
    collide_craft_step(&w, DT);
    CHECK(alive_parts(&w.crafts[ia]) == 2 && w.crafts[ib].alive);
    return w.crafts[ib].vel.x - w.crafts[ia].vel.x;
}

TEST(cc_astronaut_walks_past_open_legs) {
    double person = leg_pass_speed(1), thing = leg_pass_speed(0);
    CHECK_MSG(fabs(person + 1.0) < 1e-6, "walking speed %.4f, must still be -1", person);
    CHECK_MSG(thing > -0.9, "a ship part came through the leg: %.4f", thing);
}
