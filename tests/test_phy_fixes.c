// test_phy_fixes.c - open drill boxes, shared hit energy, loose pieces against crafts, tall-rocket
// crashes, boxes built once per step (stale ones would be wrong), and the kept drag order.
#include "test_collide_util.h"
#include "sim/aero.h"
#include "sim/collide_int.h"
#include "sim/net_hit.h"
#include "sim/terrain.h"

static World s_w;
static unsigned s_rs = 99;
static double rnd(void) {
    s_rs = s_rs * 1664525u + 1013904223u;
    return (double)(s_rs >> 8) / 16777216.0;
}

static int by_uid(int uid) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive && s_w.crafts[i].uid == uid) return i;
    return -1;
}

// ---- BUG-2: an open drill is solid ----
TEST(phy_open_drill_is_solid) {
    static const int drills[] = { P_DRILL_S, P_DRILL_L };
    int k, open;
    for (k = 0; k < 2; k++)
        for (open = 0; open < 2; open++) {
            const PartDef *d = &g_parts[drills[k]];
            Craft a, b;
            CcBox bx[CC_MAX_BOX];
            int dr, ia, ib, n;
            double ty, v0;
            world_init(&s_w);
            mk(&a, P_TANK_1x2);
            dr = add(&a, drills[k], 0.5f + d->w * 0.5f, 0.0f, 0);
            if (open) open_part(&a, dr);
            craft_recompute(&a);
            n = collide_craft_boxes(&a, bx, NULL);
            CHECK(n == 2 + open);
            if (open) {
                CHECK_NEAR(bx[2].cy + a.com.y + bx[2].hh, -d->h * 0.5f, 1e-4);              // from the housing ...
                CHECK_NEAR(bx[2].cy + a.com.y - bx[2].hh, -d->h * 0.5f - d->deployLen, 1e-4);   // ... down to the bit's tip
            }
            mk(&b, P_TANK_1x1);   // comes from the right at the height of the bit, below everything else
            ty = -(double)d->h * 0.5 - (double)d->deployLen + 0.1 - 0.5 * (double)g_parts[P_TANK_1x1].h;
            ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
            ib = place(&s_w, &b, 0.5 + (double)d->w + 1.0, ty - (double)s_w.crafts[ia].com.y, -2.0, 0.0);
            v0 = s_w.crafts[ia].vel.x;
            for (n = 0; n < 120; n++) {
                s_w.crafts[ib].pos.x += (s_w.crafts[ib].vel.x - v0) * DT;
                collide_craft_step(&s_w, DT);
            }
            if (open) CHECK_MSG(s_w.crafts[ib].vel.x - v0 > -1.8, "drill %d: %.3f", k, s_w.crafts[ib].vel.x - v0);   // the bit stopped it
            else CHECK_NEAR(s_w.crafts[ib].vel.x - v0, -2.0, 1e-9);
        }
}

// ---- BUG-3: the weak part takes the hit ----
// A pod flies into an open solar part at `v`; returns 1 = wing broke, 2 = pod broke.
static int pod_hits_wing(int wingDef, double v, int podFirst) {
    Craft a, b;
    int ia, ib, wing, r, i;
    double x;
    world_init(&s_w);
    mk(&a, P_PROBE);
    wing = add(&a, wingDef, 0.8f, 0.0f, 0);
    open_part(&a, wing);
    mk(&b, P_POD1);
    if (podFirst) ib = place(&s_w, &b, 0.0, 0.0, 0.0, 0.0);
    ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
    if (!podFirst) ib = place(&s_w, &b, 0.0, 0.0, 0.0, 0.0);
    x = 0.8 + (double)(g_parts[wingDef].w * 0.5f + g_parts[wingDef].deployLen) - (double)s_w.crafts[ia].com.x;
    s_w.crafts[ib].pos = v2d_add(s_w.crafts[ia].pos, v2d(x + 0.5 * (double)g_parts[P_POD1].w - 0.02, 0.0));
    s_w.crafts[ib].vel = v2d_add(s_w.crafts[ia].vel, v2d(-v, 0.0));
    i = s_w.crafts[ia].uid;
    r = s_w.crafts[ib].uid;
    collide_craft_step(&s_w, DT);
    ia = by_uid(i);
    ib = by_uid(r);
    return (ia < 0 || alive_parts(&s_w.crafts[ia]) < 2 ? 1 : 0) + (ib < 0 || alive_parts(&s_w.crafts[ib]) < 1 ? 2 : 0);
}

TEST(phy_weak_part_takes_the_hit) {
    static const int wings[] = { P_SOLAR_WING, P_SOLAR_ARRAY };
    int k, o;
    for (k = 0; k < 2; k++)
        for (o = 0; o < 2; o++) {
            CHECK(pod_hits_wing(wings[k], 2.0, o) == 0);
            CHECK(pod_hits_wing(wings[k], 9.0, o) == 1);    // over the pod's own 8 m/s: the panel takes it
            CHECK(pod_hits_wing(wings[k], 14.0, o) == 1);
            CHECK(pod_hits_wing(wings[k], 35.0, o) == 3);   // a really hard hit breaks both
        }
    CHECK_NEAR(collide_craft_share(P_POD1, P_TANK_1x1), 36.0 / 64.0, 1e-6);
    CHECK(collide_craft_share(P_TANK_1x1, P_POD1) == 1.0 && collide_craft_share(P_POD1, P_POD1) == 1.0);
}

// The owner of a ship in another player's message uses the same rule.
TEST(phy_net_hit_shares_too) {
    int t;
    for (t = 0; t < 3; t++) {   // 0: a panel at 14 m/s, 1: a panel at 35, 2: a pod at 14
        Craft a, b;
        int ia, ib, wing, uid;
        NetHit h;
        world_init(&s_w);
        mk(&a, t == 2 ? P_POD1 : P_PROBE);
        wing = t == 2 ? 0 : add(&a, P_SOLAR_WING, 0.8f, 0.0f, 0);
        mk(&b, P_POD1);
        ib = place(&s_w, &b, 0.0, 0.0, 0.0, 0.0);
        ia = place(&s_w, &a, 50.0, 0.0, 0.0, 0.0);
        s_w.crafts[ia].remote = 2;
        memset(&h, 0, sizeof h);
        h.from = s_w.crafts[ia].uid;
        h.to = uid = s_w.crafts[ib].uid;
        h.partFrom = wing;
        h.vin = t == 1 ? 35.0f : 14.0f;
        h.nx = 1.0f;
        h.impulse = 10.0f;
        h.t = s_w.time;
        CHECK(net_hit_apply(&s_w, &h) == 1);
        ib = by_uid(uid);
        CHECK_MSG((ib >= 0 && alive_parts(&s_w.crafts[ib]) == 1) == (t == 0), "case %d", t);
    }
}

// ---- BUG-4: loose pieces ----
static Shard *throw_piece(int ci, double x, double y, double vx, double vy, float wd, float ht, float rot) {
    Craft *c = &s_w.crafts[ci];
    Vec2d rel = v2d_sub(v2d_add(c->pos, v2d(x, y)), body_pos(c->soi, s_w.time));
    Vec2d vel = v2d_sub(v2d_add(c->vel, v2d(vx, vy)), body_vel(c->soi, s_w.time));
    Shard *s = &s_w.shards[debris_spawn(&s_w, c->soi, rel, vel, SH_PANEL, P_SOLAR_WING, 0, 0, wd, ht, rot, 0.0f)];
    s->life -= 1.0f;
    return s;
}

TEST(phy_pieces_bounce_and_push) {
    int k, in = 0;
    for (k = 0; k < 300; k++) {   // any side, speed and turn: it never gets through, and pushes the ship away
        Craft a;
        int ia, i;
        double ang = rnd() * SKY_TAU, v = 1.0 + rnd() * 60.0, d, best = 1e9, m, p0, p1;
        Vec2d dir = v2d(cos(ang), sin(ang)), v0, vs0;
        Shard *s;
        world_init(&s_w);
        mk(&a, P_TANK_2x4);
        ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
        v0 = s_w.crafts[ia].vel;
        s = throw_piece(ia, dir.x * 5.0, dir.y * 5.0, -dir.x * v, -dir.y * v, 1.0f, 0.5f, (float)(rnd() * 6.0));
        vs0 = s->vel;
        m = 8.0 * 0.5;
        for (i = 0; i < 600; i++) {
            s->rel = v2d_add(s->rel, v2d_scale(v2d_sub(s->vel, v2d_sub(s_w.crafts[ia].vel, body_vel(BODY_EARTH, s_w.time))), DT));
            collide_craft_step(&s_w, DT);
            d = v2d_len(v2d_sub(debris_world_pos(s, s_w.time), s_w.crafts[ia].pos));
            if (d < best) best = d;
            if (d > 12.0) break;
        }
        if (best < 1.0) in++;                                                            // tank half width 1 m
        CHECK(v2d_dot(v2d_sub(s->vel, vs0), dir) > 0.2 * v);                             // thrown back
        CHECK(v2d_dot(v2d_sub(s_w.crafts[ia].vel, v0), dir) < 0.0);                      // the ship goes the other way
        p0 = m * v2d_dot(v2d_sub(s->vel, vs0), dir);
        p1 = (double)s_w.crafts[ia].mass * v2d_dot(v2d_sub(s_w.crafts[ia].vel, v0), dir);
        CHECK_NEAR(p0 + p1, 0.0, 1e-6 * p0 + 1e-6);                                      // nothing gained or lost
        CHECK(alive_parts(&s_w.crafts[ia]) == 1 && !s_w.crafts[ia].needSplit);           // no damage, at any speed
    }
    CHECK_MSG(in == 0, "%d of 300 pieces got inside", in);
}

TEST(phy_fast_pieces_do_not_pass_through) {   // 5 m a step at a tank 1 m wide, over every phase of the step
    int k, i, through = 0;
    for (k = 0; k < 100; k++) {
        Craft a;
        int ia;
        Shard *s;
        world_init(&s_w);
        mk(&a, P_TANK_1x4);
        ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
        s = throw_piece(ia, 20.0 + 0.05 * k, 0.0, -300.0, 0.0, 0.5f, 0.5f, 0.0f);
        for (i = 0; i < 8; i++) {
            s->rel = v2d_add(s->rel, v2d_scale(v2d_sub(s->vel, v2d_sub(s_w.crafts[ia].vel, body_vel(BODY_EARTH, s_w.time))), DT));
            collide_craft_step(&s_w, DT);
        }
        if (v2d_sub(debris_world_pos(s, s_w.time), s_w.crafts[ia].pos).x < 0.0) through++;
    }
    CHECK_MSG(through == 0, "%d of 100 went through", through);
}

TEST(phy_pieces_leave_resting_and_foreign_ships) {
    int t;
    for (t = 0; t < 5; t++) {   // 0 parked, 1 another player's, 2 standing, 3 other body, 4 new piece
        Craft a;
        int ia;
        Vec2d p0, v0, vs;
        Shard *s;
        world_init(&s_w);
        mk(&a, P_TANK_2x4);
        ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
        if (t == 0) s_w.crafts[ia].parked = 1;
        if (t == 1) s_w.crafts[ia].remote = 3;
        if (t == 2) { s_w.crafts[ia].grounded = 1; s_w.crafts[ia].restFrames = 50; }
        p0 = s_w.crafts[ia].pos;
        v0 = s_w.crafts[ia].vel;
        s = throw_piece(ia, 1.2, 0.0, -40.0, 0.0, 1.0f, 1.0f, 0.0f);
        if (t == 3) {   // same place, but another body's piece
            s->rel = v2d_sub(debris_world_pos(s, s_w.time), body_pos(BODY_MOON, s_w.time));
            s->vel = v2d_sub(v2d_add(s->vel, body_vel(BODY_EARTH, s_w.time)), body_vel(BODY_MOON, s_w.time));
            s->body = BODY_MOON;
        }
        if (t == 4) s->life = SHARD_LIFE;
        vs = s->vel;
        collide_craft_step(&s_w, DT);
        CHECK(s_w.crafts[ia].pos.x == p0.x && s_w.crafts[ia].pos.y == p0.y);
        CHECK(s_w.crafts[ia].vel.x == v0.x && s_w.crafts[ia].vel.y == v0.y && s_w.crafts[ia].angv == 0.0);
        CHECK(s_w.crafts[ia].parked == (t == 0) && s_w.crafts[ia].restFrames == (t == 2 ? 50 : 0));
        if (t < 3) CHECK(s->vel.x > vs.x + 40.0);   // the piece still bounces
        else CHECK(s->vel.x == vs.x);
    }
}

TEST(phy_pieces_cost) {   // the whole pool in among eight 60-part ships, the pieces' own time alone
    Craft a;
    int i, k, ia = 0;
    clock_t t0;
    world_init(&s_w);
    mk(&a, P_TANK_1x2);
    for (i = 1; i < 60; i++) add(&a, P_TANK_1x2, 0.0f, (float)i * -2.0f, 0);
    for (i = 0; i < 8; i++) {
        ia = place(&s_w, &a, 6.0 * i, 0.0, 0.0, 0.0);
        s_w.crafts[ia].grounded = 1;   // stays where it is
    }
    collide_craft_step(&s_w, DT);
    t0 = clock();
    for (k = 0; k < 20000; k++) {
        if (k % 20 == 0)
            for (i = 0; i < SHARD_MAX; i++) throw_piece(ia, -rnd() * 44.0, (rnd() - 0.5) * 110.0, rnd() - 0.5, rnd() - 0.5, 1.0f, 0.6f, 0.0f);
        debris_hit_step(&s_w, DT);
    }
    printf("  %d pieces among 8 ships of 60 parts: %.1f us per step\n", SHARD_MAX,
           (double)(clock() - t0) / CLOCKS_PER_SEC / 20000.0 * 1e6);
    CHECK(debris_count(&s_w) == SHARD_MAX);
}

// ---- BUG-5: a tall rocket crashing ----
static int parts_left(void) {
    int i, k = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive) k += alive_parts(&s_w.crafts[i]);
    return k;
}

static int tall(int tanks, double v, double tilt) {
    Craft bp;
    int p, t, i, ci;
    float a, b, x, y;
    blueprint_clear(&bp);
    t = p = blueprint_place_root(&bp, P_POD1);
    for (i = 0; i < tanks; i++) t = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_KESTREL, t, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&s_w, &bp);
    craft_bounds(&s_w.crafts[ci], &a, &b, &x, &y);
    tf_place(&s_w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE,
             tilt > 1.0 ? 1.0 : (double)(s_w.crafts[ci].com.y - b) + 0.2, 1, -v, 0.0);
    s_w.crafts[ci].rot += tilt;
    s_w.crafts[ci].sas = 0;
    return s_w.crafts[ci].nparts;
}

TEST(phy_tall_crash_breaks_the_bottom) {
    static const double V[] = { 8.0, 12.0, 20.0, 30.0 };
    static const int least[] = { 1, 1, 3, 5 }, most[] = { 3, 3, 4, 7 };
    int k, n, left, i, engine;
    for (k = 0; k < 4; k++) {
        n = tall(20, V[k], 0.0);
        tf_run(&s_w, 1.0);
        left = parts_left();
        printf("  22 parts at %.0f m/s: %d broke in the first second\n", V[k], n - left);
        CHECK_MSG(n - left >= least[k] && n - left <= most[k], "%.0f m/s broke %d", V[k], n - left);   // all 22 before
        for (i = engine = 0; i < s_w.crafts[0].nparts; i++) engine |= s_w.crafts[0].parts[i].def == P_ENG_KESTREL;
        CHECK(!engine);                                   // the bottom went ...
        CHECK(s_w.crafts[0].parts[0].def == P_POD1);      // ... and the top did not
        CHECK(tf_count(&s_w, -1) == 1);                   // one piece still
    }
    for (k = 0; k < 2; k++) {                             // a fast hit still leaves nothing
        n = tall(20, k ? 120.0 : 60.0, 0.0);
        tf_run(&s_w, 3.0);
        CHECK(parts_left() == 0);
    }
}

TEST(phy_tall_crash_flat_and_again) {
    int n = tall(20, 9.0, 0.5 * SKY_PI), left, i;
    float x0, y0, x1, y1;
    double up = 0.0;
    for (i = 0; i < 60; i++) {
        double u = v2d_dot(tf_rel_vel(&s_w, 0), v2d_norm(tf_rel_pos(&s_w, 0)));
        tf_run(&s_w, DT);
        if (u > up) up = u;
    }
    left = parts_left();
    printf("  lying flat at 9 m/s: %d of %d broke, back up at %.1f m/s\n", n - left, n, up);
    CHECK(n - left >= 1 && n - left <= 6);   // all 22 in one step before
    CHECK(up < 4.0);                         // stopped, not thrown back up
    n = tall(20, 12.0, 0.0);                 // a second crash, no harder than the first, breaks more
    tf_run(&s_w, 1.0);
    left = parts_left();
    s_w.time += 3.0;                         // the first crash is over by then
    craft_bounds(&s_w.crafts[0], &x0, &y0, &x1, &y1);
    tf_place(&s_w, 0, BODY_EARTH, TERRAIN_PAD_ANGLE, (double)(s_w.crafts[0].com.y - y0) + 0.3, 1, -12.0, 0.0);
    tf_run(&s_w, 1.0);
    CHECK_MSG(parts_left() < left, "%d then %d", left, parts_left());
}

// ---- PERF-2: boxes kept for the step are never stale ----
TEST(phy_boxes_of_a_broken_part_are_gone) {
    Craft a, b, c;
    int ia, ib, ic, wing;
    double x;
    Vec2d v0;
    world_init(&s_w);
    mk(&a, P_PROBE);
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    open_part(&a, wing);
    mk(&b, P_TANK_1x1);
    mk(&c, P_TANK_1x1);
    ia = place(&s_w, &a, 0.0, 0.0, 0.0, 0.0);
    x = 0.8 + (double)(g_parts[P_SOLAR_ARRAY].w * 0.5f + g_parts[P_SOLAR_ARRAY].deployLen) - (double)s_w.crafts[ia].com.x;
    ib = place(&s_w, &b, x + 0.5 * (double)g_parts[P_TANK_1x1].w - 0.02, 0.0, -10.0, 0.0);
    ic = place(&s_w, &c, 4.0, 0.0, 0.0, 0.0);   // in among the panels B breaks in the same step
    s_w.crafts[ic].pos.y += 0.5 * (double)g_parts[P_TANK_1x1].h;
    v0 = s_w.crafts[ic].pos;
    collide_craft_step(&s_w, DT);
    CHECK(alive_parts(&s_w.crafts[ia]) == 1);
    CHECK(s_w.crafts[ic].pos.x == v0.x && s_w.crafts[ic].pos.y == v0.y);   // nothing left there to push it
    (void)ib;
}

TEST(phy_shared_boxes_are_the_craft_boxes) {   // small and full pools: every craft gets its own boxes
    int big;
    for (big = 0; big < 2; big++) {
        Craft a;
        int i, k, ids[22];
        const CcBox *lo = NULL, *hi = NULL;
        world_init(&s_w);
        for (i = 0; i < 22; i++) {
            mk(&a, P_TANK_1x2);
            for (k = 1; k < (big ? 98 : 5) + i; k++) add(&a, P_TANK_1x2, 0.0f, (float)k * -2.0f - (float)i, 0);
            ids[i] = place(&s_w, &a, 3.0 * i, 0.0, 0.0, 0.0);
        }
        collide_craft_step(&s_w, DT);
        for (i = 0; i < 22; i++) {
            CcBox mine[CC_MAX_BOX];
            const CcBox *got;
            float r0, r1;
            int n0 = collide_craft_boxes(&s_w.crafts[ids[i]], mine, &r0), n1;
            got = collide_craft_shared_boxes(&s_w, ids[i], &n1, &r1);
            CHECK(n0 == n1 && r0 == r1 && memcmp(mine, got, (size_t)n0 * sizeof(CcBox)) == 0);
            if (!lo || got < lo) lo = got;
            if (!hi || got + n1 > hi) hi = got + n1;
        }
        CHECK(hi - lo <= 4 * CC_MAX_BOX);   // all inside the pool
    }
}

// ---- PERF-1: the kept drag order gives the very same forces as sorting from scratch ----
TEST(phy_kept_drag_order_is_exact) {
    Craft bp, c, f;
    int p, t, i, k, bad = 0, n = 0, moved = 0;
    double dir = 0.3;
    uint8_t last[CRAFT_MAX_PARTS];
    blueprint_clear(&bp);
    t = p = blueprint_place_root(&bp, P_POD1);
    for (i = 0; i < 12; i++) {
        t = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
        if (i % 2) blueprint_attach(&bp, P_FIN, t, ATT_SIDE_R, 0.0f, 1);
        if (i % 3 == 0) blueprint_attach(&bp, P_SOLAR_WING, t, ATT_SIDE_R, 0.0f, 1);
    }
    blueprint_attach(&bp, P_ENG_KESTREL, t, ATT_BOTTOM, 0.0f, 0);
    tf_spawn(&s_w, &bp);
    c = s_w.crafts[0];
    c.rot = 0.0;
    for (k = 0; k < 20000; k++) {
        AeroOut a, b;
        if (k % 5 == 0) dir = 0.5 * SKY_PI * (double)(int)(rnd() * 4.0);   // straight along the craft: edges level with each other
        dir += k % 50 == 0 ? rnd() * SKY_TAU : k % 5 == 0 ? 0.0 : k % 50 ? (rnd() - 0.5) * 0.02 : rnd() * SKY_TAU;
        if (k % 7 == 0) c.parts[(int)(rnd() * c.nparts)].state ^= PS_SHIELDED;
        if (k % 1501 == 0) c.nparts = s_w.crafts[0].nparts - (int)(rnd() * 3.0);
        f = c;
        f.aeroN = 0;   // nothing kept: sorts from scratch
        memcpy(last, c.aeroOrd, sizeof last);
        aero_compute(&c, v2d(300.0 * cos(dir), 300.0 * sin(dir)), 0.6, &a);
        aero_compute(&f, v2d(300.0 * cos(dir), 300.0 * sin(dir)), 0.6, &b);
        if (memcmp(&a, &b, sizeof a) != 0) bad++;
        for (i = 0; i < c.nparts; i++) if (c.parts[i].exposed != f.parts[i].exposed) bad++;
        moved += memcmp(last, c.aeroOrd, sizeof last) != 0;
        n++;
    }
    CHECK_MSG(bad == 0, "%d differences in %d steps", bad, n);
    CHECK(moved > 1000);   // the order really did change along the way
}
