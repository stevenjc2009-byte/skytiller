// test_collide_craft.c - craft against craft (collide_craft.c): impulse conserves momentum and
// angular momentum, restitution + friction, impact damage over crashTol, no bounce for crafts that
// were one a moment ago (split, stage, undock, fairing, EVA), soft astronaut bumps, parked and
// railed crafts left alone, open panels / antennas / legs as real boxes.
#include "test_collide_util.h"

TEST(cc_conserves_momentum_and_angular_momentum) {
    static World w;
    int ix[2], k, n;
    Vec2d at[2];
    double px0, py0, px1, py1, L0, L1, dvx;
    const double dys[3] = { 0.0, 0.7, -0.45 };
    for (k = 0; k < 3; k++) {
        ram(&w, 0.02, dys[k], 3.0, &ix[0], &ix[1]);
        w.crafts[ix[1]].angv = 0.3;   // spinning too
        at[0] = w.crafts[ix[0]].pos;
        at[1] = w.crafts[ix[1]].pos;
        px0 = lin_mom(&w, ix, 2, &py0);
        L0 = ang_mom(&w, ix, 2, at, at[0]);
        dvx = w.crafts[ix[1]].vel.x - w.crafts[ix[0]].vel.x;
        n = collide_craft_step(&w, DT);
        px1 = lin_mom(&w, ix, 2, &py1);
        L1 = ang_mom(&w, ix, 2, at, at[0]);
        CHECK(n == 1);
        CHECK_NEAR(px1, px0, fabs(px0) * 1e-9 + 1e-3);
        CHECK_NEAR(py1, py0, fabs(py0) * 1e-9 + 1e-3);
        CHECK_NEAR(L1, L0, 1e-6 * (fabs(L0) + 1e5));
        CHECK(w.crafts[ix[1]].vel.x - w.crafts[ix[0]].vel.x > dvx);   // they parted
    }
}

TEST(cc_bounce_restitution_and_friction) {
    static World w;
    int ia, ib;
    double vin = 3.0, vsep, vt0 = 2.0, vt1;
    ram(&w, 0.02, 0.0, vin, &ia, &ib);
    collide_craft_step(&w, DT);
    vsep = w.crafts[ib].vel.x - w.crafts[ia].vel.x;
    CHECK_NEAR(vsep, NC_E * vin, 0.05);                    // head-on through both coms: pure bounce, e = 0.25
    // sliding contact (B moving up along A's side while pressed in): friction slows the slide
    ram(&w, 0.02, 0.0, 3.0, &ia, &ib);
    w.crafts[ib].vel.y += vt0;
    collide_craft_step(&w, DT);
    vt1 = w.crafts[ib].vel.y - w.crafts[ia].vel.y;
    CHECK(vt1 < vt0 - 0.2);                                // slowed
    CHECK(vt1 > 0.0);                                      // ... in the same direction, never reversed
    // slow touch: no bounce at all (below NC_E_MIN_V)
    ram(&w, 0.02, 0.0, 0.5, &ia, &ib);
    collide_craft_step(&w, DT);
    CHECK_NEAR(w.crafts[ib].vel.x - w.crafts[ia].vel.x, 0.0, 0.03);
}

TEST(cc_friction_is_capped_by_the_normal_force) {
    static World w;
    int ia, ib;
    double vt0 = 20.0, vt1;
    ram(&w, 0.02, 0.0, 3.0, &ia, &ib);
    w.crafts[ib].vel.y += vt0;
    collide_craft_step(&w, DT);
    vt1 = w.crafts[ib].vel.y - w.crafts[ia].vel.y;
    CHECK(vt1 > 0.8 * vt0);                                // a hard slide is slowed only a little (18.5 of 20; uncapped 10.8)
}

TEST(cc_a_fast_scrape_alone_breaks_a_part) {
    static World w;
    int ia, ib;
    double tol = (double)g_parts[P_TANK_1x1].crashTol;
    ram(&w, 0.02, 0.0, 0.5 * tol, &ia, &ib);               // gentle normal speed ...
    w.crafts[ib].parts[0].fuel = 0.0f;
    w.crafts[ib].vel.y += 4.0 * tol;                       // ... but a fast slide: 0.25 * 4 tol = tol of normal-equivalent
    collide_craft_step(&w, DT);
    CHECK(tf_events(&w, EV_EXPLODE, 1) >= 1);
}

TEST(cc_overlapping_crafts_are_pushed_apart) {
    static World w;
    int ia, ib;
    double gap0, gap1;
    ram(&w, 0.3, 0.0, 0.0, &ia, &ib);
    gap0 = w.crafts[ib].pos.x - w.crafts[ia].pos.x;
    collide_craft_step(&w, DT);
    gap1 = w.crafts[ib].pos.x - w.crafts[ia].pos.x;
    CHECK(gap1 - gap0 > 0.1);                              // 0.8 of the 0.29 beyond the slop
}

TEST(cc_damage_over_crash_tolerance_only) {
    static World w;
    int ia, ib, k;
    double tol = (double)g_parts[P_TANK_1x1].crashTol;
    const double sp[2] = { tol * 0.6, tol * 1.6 };
    for (k = 0; k < 2; k++) {
        ram(&w, 0.02, 0.0, sp[k], &ia, &ib);
        w.crafts[ib].parts[0].fuel = 0.0f;   // keep masses of the same order
        collide_craft_step(&w, DT);
        if (k == 0) {
            CHECK(alive_parts(&w.crafts[ia]) == 1 && alive_parts(&w.crafts[ib]) == 1);
            CHECK(tf_events(&w, EV_EXPLODE, 1) == 0);
        } else {   // both tanks hit above their tolerance: both parts are gone
            CHECK(!w.crafts[ia].alive || alive_parts(&w.crafts[ia]) == 0);
            CHECK(!w.crafts[ib].alive || alive_parts(&w.crafts[ib]) == 0);
            CHECK(tf_events(&w, EV_EXPLODE, 1) >= 2);
        }
    }
}

TEST(cc_open_panel_is_a_real_box_and_breaks_alone) {
    static World w;
    Craft a, b;
    int ia, ib, wing;
    float rFolded, rOpen;
    CcBox bx[CC_MAX_BOX];
    double tip, tol = (double)g_parts[P_SOLAR_ARRAY].crashTol;
    world_init(&w);
    mk(&a, P_PROBE);
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    craft_recompute(&a);
    collide_craft_boxes(&a, bx, &rFolded);
    open_part(&a, wing);
    CHECK(collide_craft_boxes(&a, bx, &rOpen) == 3);   // probe, array, open wing
    CHECK(rOpen > rFolded + 4.0f);
    // B hits the open wing's tip (local x = 7.0), well beyond the probe: only the wing can be touched
    mk(&b, P_TANK_1x1);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    tip = 7.0 - (double)w.crafts[ia].com.x;
    ib = place(&w, &b, tip + 0.6 + 0.3, 0.0, -(tol + 0.8), 0.0);   // 0.3 m clear of the tip
    collide_craft_step(&w, DT);
    CHECK(alive_parts(&w.crafts[ia]) == 2 && !w.crafts[ia].needSplit);
    w.crafts[ib].pos = v2d_add(w.crafts[ia].pos, v2d(tip + 0.6 - 0.02, 0.0));   // 0.02 m inside the tip
    w.crafts[ib].vel.x = w.crafts[ia].vel.x - (tol + 0.8);
    w.crafts[ib].vel.y = w.crafts[ia].vel.y;
    collide_craft_step(&w, DT);
    CHECK(alive_parts(&w.crafts[ia]) == 1);            // the wing is gone ...
    CHECK(w.crafts[ia].alive && w.crafts[ia].parts[0].def == P_PROBE);   // ... the probe is not
    CHECK(alive_parts(&w.crafts[ib]) == 1);            // the tank (tol 6) holds at ~4.8 m/s
}

TEST(cc_leg_foot_and_antenna_mast_are_boxes) {
    Craft a;
    CcBox bx[CC_MAX_BOX];
    int legs, ant, n0, n1, n2, k, lb = -1;
    mk(&a, P_TANK_1x2);
    legs = add(&a, P_LEGS, 0.9f, -0.8f, 0);
    ant = add(&a, P_ANT_WHIP, -0.7f, 0.5f, 1);
    craft_recompute(&a);
    n0 = collide_craft_boxes(&a, bx, NULL);
    CHECK(n0 == 3);                                     // stowed: part rectangles only
    a.parts[legs].anim = 1.0f;
    n1 = collide_craft_boxes(&a, bx, NULL);
    CHECK(n1 == 4);                                     // + the leg
    for (k = 0; k < n1; k++) if (bx[k].part == legs) lb = k;   // the leg box is the part's last box
    CHECK(lb >= 0 && bx[lb].hw > 0.1f && bx[lb].hh > 0.1f);   // a real box, not an empty one
    a.parts[ant].anim = 1.0f;
    a.parts[ant].state |= PS_DEPLOYED;
    n2 = collide_craft_boxes(&a, bx, NULL);
    CHECK(n2 == 5);                                     // + the mast
}

// Crafts that were one a moment ago pass through each other, then only push apart softly.
TEST(cc_split_pieces_pass_then_push_softly) {
    static World w;
    int ia, ib, k;
    ram(&w, 0.3, 0.0, 0.0, &ia, &ib);
    collide_craft_mark_pair(&w.crafts[ia], &w.crafts[ib]);
    for (k = 0; k < 60; k++) collide_craft_step(&w, DT);   // 1 s inside the grace
    CHECK(alive_parts(&w.crafts[ia]) == 1 && alive_parts(&w.crafts[ib]) == 1);
    CHECK_NEAR(w.crafts[ia].vel.x - w.crafts[ib].vel.x, 0.0, 1e-9);   // untouched: no push, no bounce
    w.crafts[ib].vel.x -= 8.0;                              // rams through at a speed that would destroy a tank
    for (k = 0; k < 40; k++) collide_craft_step(&w, DT);   // grace over (1.5 s), now soft
    CHECK(alive_parts(&w.crafts[ia]) == 1 && alive_parts(&w.crafts[ib]) == 1);
    CHECK(tf_events(&w, EV_EXPLODE, 1) == 0);
    for (k = 0; k < 600; k++) collide_craft_step(&w, DT);   // after the soft window: ordinary again
    CHECK(w.crafts[ia].ncGroup == 0);
}

TEST(cc_stage_separation_and_undock_do_not_explode_parts) {
    static World w;
    static Craft bp;
    int ci, k, before, after, i, n0, destroyed = 0;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.4, 3.0e5, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3.0e5)));
    n0 = w.crafts[ci].nparts;
    for (k = 0; k < 4; k++) staging_fire(&w, ci);           // through the stack: engines, splitters ...
    for (i = 0, k = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive) { k++; CHECK(w.crafts[i].ncGroup != 0); }
    CHECK(k >= 2);                                          // the stack split, and every piece is in a grace group
    for (k = 0; k < 300; k++) { world_step(&w, DT); destroyed += tf_events(&w, EV_EXPLODE, 1); }
    before = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive) before += alive_parts(&w.crafts[i]);
    after = n0;
    CHECK(destroyed == 0);
    CHECK(before >= after - 4);                             // nothing lost beyond what staging itself drops
}

TEST(cc_fairing_halves_leave_without_exploding) {
    static World w;
    static Craft bp;
    int probe, base, ci, k, destroyed = 0;
    blueprint_clear(&bp);
    probe = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, probe, ATT_BOTTOM, 0.0f, 0);
    base = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_1x1, base, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_L, 0.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.4, 3.0e5, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3.0e5)));
    staging_fire(&w, ci);
    {
        int g = 0, n = 0, i;
        world_step(&w, DT);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive && (w.crafts[i].parts[0].state & PS_HALF)) { n++; g = w.crafts[i].ncGroup; }
        CHECK(n >= 1 && g != 0 && g == w.crafts[w.active].ncGroup);   // half and rocket share a grace group
    }
    for (k = 0; k < 240; k++) { world_step(&w, DT); destroyed += tf_events(&w, EV_EXPLODE, 1) + tf_events(&w, EV_SHATTER, 1); }
    CHECK(destroyed == 0);
    CHECK(tf_count(&w, CRAFT_DEBRIS) >= 1);                 // the halves are free pieces
}

TEST(cc_astronaut_bump_is_gentle) {
    static World w;
    Craft a;
    int ia, ie, k, n0;
    world_init(&w);
    mk(&a, P_POD1);
    a.crew = 1;
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    ie = world_eva(&w);
    CHECK(ie >= 0);
    n0 = alive_parts(&w.crafts[ia]);
    CHECK(w.crafts[ie].ncGroup != 0 && w.crafts[ie].ncGroup == w.crafts[ia].ncGroup);   // stepping out is not a bump
    for (k = 0; k < 600; k++) collide_craft_step(&w, DT);   // grace and soft window over: only the astronaut rule is left
    w.crafts[ie].pos = v2d_add(w.crafts[ia].pos, v2d(0.9, 0.0));
    w.crafts[ie].vel = v2d_add(w.crafts[ia].vel, v2d(-4.0, 0.0));   // flies into the pod at 4 m/s
    for (k = 0; k < 30; k++) collide_craft_step(&w, DT);
    CHECK(w.crafts[ie].alive && alive_parts(&w.crafts[ie]) == 1);
    CHECK(alive_parts(&w.crafts[ia]) == n0);
    CHECK(tf_events(&w, EV_EXPLODE, 1) == 0);
    CHECK(w.crafts[ie].vel.x - w.crafts[ia].vel.x > -1.0);          // stopped, not rebounding fast
    CHECK(w.crafts[ie].vel.x - w.crafts[ia].vel.x < 0.5);
}

TEST(cc_parked_stay_parked_and_rails_are_skipped) {
    static World w;
    int ia, ib, k;
    Vec2d pa0, pb0;
    ram(&w, 0.05, 0.0, 0.0, &ia, &ib);
    w.crafts[ia].parked = 1;
    w.crafts[ib].parked = 1;
    pa0 = w.crafts[ia].pos;
    pb0 = w.crafts[ib].pos;
    w.crafts[ib].vel.x -= 12.0;                             // closing hard, but both are parked
    for (k = 0; k < 300; k++) collide_craft_step(&w, DT);
    CHECK(w.crafts[ia].parked && w.crafts[ib].parked);
    CHECK(tf_events(&w, EV_EXPLODE, 1) == 0 && alive_parts(&w.crafts[ia]) == 1 && alive_parts(&w.crafts[ib]) == 1);
    w.crafts[ib].vel.x += 12.0;
    CHECK(w.crafts[ia].pos.x == pa0.x && w.crafts[ib].pos.x == pb0.x);
    // one parked, one resting against it very slowly: still parked
    w.crafts[ib].parked = 0;
    w.crafts[ib].vel.x -= 0.1;
    collide_craft_step(&w, DT);
    CHECK(w.crafts[ia].parked);
    // hit hard: wakes
    w.crafts[ib].pos = v2d_add(pa0, v2d(1.2 * 0.5 + 1.2 * 0.5 - 0.02, 0.0));
    w.crafts[ib].vel.x = w.crafts[ia].vel.x - 3.0;
    collide_craft_step(&w, DT);
    CHECK(!w.crafts[ia].parked);
    // on rails: nothing happens
    ram(&w, 0.3, 0.0, 5.0, &ia, &ib);
    w.crafts[ib].onRails = 1;
    pb0 = w.crafts[ib].pos;
    CHECK(collide_craft_step(&w, DT) == 0);
    CHECK(w.crafts[ib].pos.x == pb0.x && alive_parts(&w.crafts[ia]) == 1);
}

TEST(cc_split_marks_both_pieces_as_one_group) {
    static World w;
    Craft c;
    int ci, t, e, n = 0, i, g = 0, same = 1;
    mk(&c, P_PROBE);
    t = add(&c, P_TANK_1x1, 0.0f, -1.0f, 0);
    c.parts[t].attach = ATT_BOTTOM;
    e = add(&c, P_ENG_WREN, 0.0f, -2.0f, 0);
    c.parts[e].parent = (int8_t)t;
    c.parts[e].attach = ATT_BOTTOM;
    world_init(&w);
    ci = place(&w, &c, 0.0, 0.0, 0.0, 0.0);
    w.crafts[ci].parts[t].state |= PS_DESTROYED;            // the middle goes: probe and engine part ways
    w.crafts[ci].needSplit = 1;
    world_split(&w, ci, NULL);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w.crafts[i].alive) {
        n++;
        if (!g) g = w.crafts[i].ncGroup;
        if (w.crafts[i].ncGroup != g || g == 0) same = 0;
    }
    CHECK(n == 2);
    CHECK(same);
}
