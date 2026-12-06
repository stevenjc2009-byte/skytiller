// test_physics.c - pad stability, landings (chute, legs, hard impact), aero stability.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

static void count_destroyed_events(World *w, double sec, int *explosions) {
    int n = (int)(sec / TF_DT + 0.5), i;
    for (i = 0; i < n; i++) {
        world_step(w, TF_DT);
        *explosions += tf_events(w, EV_EXPLODE, 0) + tf_events(w, EV_BURNUP, 0);
        w->nevents = 0;
    }
}

TEST(physics_pad_stable_60s) {
    static World w;
    Craft bp;
    Vec2d r0, r1;
    int ci, ex = 0, np;
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    np = w.crafts[ci].nparts;
    tf_run(&w, 0.5); // settle onto the springs
    r0 = tf_rel_pos(&w, ci);
    count_destroyed_events(&w, 60.0, &ex);
    r1 = tf_rel_pos(&w, ci);
    printf("  pad drift over 60 s: %.4f m, rot %.5f, parts %d/%d\n", v2d_len(v2d_sub(r1, r0)),
           w.crafts[ci].rot, w.crafts[ci].nparts, np);
    CHECK_MSG(v2d_len(v2d_sub(r1, r0)) < 0.01, "drift %.4f m", v2d_len(v2d_sub(r1, r0)));
    CHECK(ex == 0);
    CHECK(w.crafts[ci].nparts == np);
    CHECK(fabs(w.crafts[ci].rot) < 1e-3);
    CHECK(w.crafts[ci].grounded);
    CHECK(tf_count(&w, -1) == 1);
}

// Drop craft bp (already staged as needed by `stages`) onto the pad from `alt` m with
// downward speed v0. Returns the speed just before the first ground contact.
static double drop(World *w, const Craft *bp, int stages, double alt, double v0, double sec,
                   int *ex) {
    int ci = tf_spawn(w, bp), i, n = (int)(sec / TF_DT), wasDown = 0;
    double vHit = -1.0;
    tf_place(w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, alt, 1, -v0, 0.0);
    for (i = 0; i < stages; i++) world_stage(w);
    for (i = 0; i < w->crafts[ci].nparts; i++) // legs were deployed well before touchdown
        if (g_parts[w->crafts[ci].parts[i].def].kind == PK_LEGS &&
            (w->crafts[ci].parts[i].state & PS_ACTIVE))
            w->crafts[ci].parts[i].anim = 1.0f;
    for (i = 0; i < n; i++) {
        double vb = v2d_len(tf_rel_vel(w, ci));
        world_step(w, TF_DT);
        *ex += tf_events(w, EV_EXPLODE, 1);
        if (!wasDown && w->crafts[ci].alive && w->crafts[ci].grounded) {
            wasDown = 1;
            vHit = vb;
        }
        if (!wasDown && !w->crafts[ci].alive) vHit = vb;
    }
    return vHit;
}

TEST(physics_chute_landing) {
    static World w;
    Craft bp;
    int pod, ex = 0;
    double v;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    v = drop(&w, &bp, 1, 2500.0, 150.0, 600.0, &ex);
    printf("  pod + 1 chute touchdown %.2f m/s, explosions %d\n", v, ex);
    CHECK_MSG(v > 0.0 && v < 8.0, "touchdown %.2f m/s", v);
    CHECK(ex == 0);
    CHECK(tf_find(&w.crafts[w.active], P_POD1) >= 0);
    CHECK(w.crafts[w.active].alive && w.crafts[w.active].grounded);
}

static void lander(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_autostage(bp);
}

TEST(physics_legs_landing_5ms) {
    static World w;
    Craft bp;
    int ex = 0, np;
    double v;
    lander(&bp);
    np = bp.nparts;
    v = drop(&w, &bp, 1, 2.2, 4.8, 8.0, &ex);
    printf("  legs touchdown %.2f m/s: explosions %d, parts %d/%d, resting %d\n", v, ex,
           w.crafts[w.active].nparts, np, w.crafts[w.active].restFrames);
    CHECK(v > 4.5);
    CHECK(ex == 0);
    CHECK(w.crafts[w.active].nparts == np);
    CHECK(w.crafts[w.active].grounded);
    CHECK(w.crafts[w.active].restFrames > 30);
}

TEST(physics_tank_no_legs_15ms_explodes) {
    static World w;
    Craft bp;
    int pod, ex = 0;
    double v;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    v = drop(&w, &bp, 0, 1.5, 15.0, 3.0, &ex);
    printf("  bare tank hit %.2f m/s: explosions %d\n", v, ex);
    CHECK(v > 12.5);   // 15 m/s less what the tank, broken first, took (sqrt(15^2 - 6^2) = 13.7)
    CHECK(ex >= 1);
    CHECK(tf_find(&w.crafts[w.active], P_TANK_2x2) < 0);
}

// Nose cone / Tank 2x4 / Heron, optionally 2 fins at the bottom; flying at 250 m/s with
// the nose 0.35 rad off the airflow, SAS off. Returns the largest angle of attack seen in
// the last 2 s (rad); *maxAoa = largest over the whole run.
static double aoa_after(int fins, double sec, double *maxAoa) {
    static World w;
    Craft bp;
    int nose, t, ci, i, n = (int)(sec / TF_DT);
    double a = 0.0;
    blueprint_clear(&bp);
    nose = blueprint_place_root(&bp, P_NOSE_2);
    t = blueprint_attach(&bp, P_TANK_2x4, nose, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    if (fins) blueprint_attach(&bp, P_FIN, t, ATT_SIDE_R, -1.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 4000.0, 1, 250.0, 0.0); // going straight up
    w.crafts[ci].rot += 0.35;
    w.crafts[ci].sas = 0;
    *maxAoa = 0.0;
    for (i = 0; i < n; i++) {
        Craft *c = &w.crafts[ci];
        Vec2d v, nz;
        world_step(&w, TF_DT);
        w.nevents = 0;
        v = v2d_norm(tf_rel_vel(&w, ci));
        nz = v2d(-sin(c->rot), cos(c->rot));
        double ai = fabs(atan2(v2d_cross(v, nz), v2d_dot(v, nz)));
        if (ai > *maxAoa) *maxAoa = ai;
        if (i * TF_DT > sec - 2.0 && ai > a) a = ai;
    }
    return a;
}

TEST(physics_aero_fins_stabilise) {
    double mx, a = aoa_after(1, 12.0, &mx);
    printf("  with fins: AoA 0.35 -> peak %.3f rad in the last 2 s (max %.3f)\n", a, mx);
    CHECK_MSG(a < 0.1, "finned rocket AoA %.3f", a);
    CHECK(mx < 0.6);
}

TEST(physics_aero_no_fins_flips) {
    double mx, a = aoa_after(0, 6.0, &mx);
    printf("  no fins: AoA 0.35 -> %.3f rad (max %.3f)\n", a, mx);
    CHECK_MSG(mx > 1.6, "finless rocket never flipped (max AoA %.3f)", mx);
}

// Landing legs: at rest on flat ground the drawn foot bottom (part_leg_foot, the point
// craftdraw_dev.c draws the foot's bottom at) sits on the terrain within 0.05 m.
static double leg_gap(int body, double ang) {
    static World w;
    Craft bp;
    int ci, j, pod, t, i;
    double worst = 0.0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LEGS, tf_find(&bp, P_TANK_2x2), ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(&bp, P_LEGS, tf_find(&bp, P_TANK_2x2), ATT_SIDE_L, 0.0f, 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, body, ang, 6.0, 1, -1.0, 0.0);
    for (j = 0; j < w.crafts[ci].nparts; j++)
        if (g_parts[w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            w.crafts[ci].parts[j].state |= PS_ACTIVE;
            w.crafts[ci].parts[j].anim = 1.0f;
        }
    for (i = 0; i < 60 * 12; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    for (j = 0; j < w.crafts[ci].nparts; j++) {
        Craft *c = &w.crafts[ci];
        Vec2d q, rel;
        double gap;
        if (g_parts[c->parts[j].def].kind != PK_LEGS) continue;
        q = craft_local_to_world(c, part_leg_foot(&c->parts[j]));
        rel = v2d_sub(q, body_pos(body, w.time));
        gap = v2d_len(rel) - (g_bodies[body].radius + terrain_height(body, atan2(rel.y, rel.x)));
        printf("  body %d leg %d foot gap %.4f m (grounded %d)\n", body, j, gap, c->grounded);
        if (fabs(gap) > fabs(worst)) worst = gap;
    }
    return worst;
}

TEST(physics_leg_feet_rest_on_ground) {
    static const int bodies[3] = { BODY_EARTH, BODY_MARS, BODY_MOON };
    int k;
    for (k = 0; k < 3; k++) {
        double a = 0.3, R = g_bodies[bodies[k]].radius, g;
        // dry ground 20 m either side (0.3 rad on Earth is under the sea since FEAT-7)
        while (terrain_sea_at(bodies[k], a - 20.0 / R) || terrain_sea_at(bodies[k], a + 20.0 / R)) a += 5.0 / R;
        g = leg_gap(bodies[k], a);
        // 0.025: since the legs reach further (wider stance) the feet give 2.2 cm on Earth, was 1.8
        CHECK_MSG(fabs(g) <= 0.025, "body %d foot gap %.4f m", bodies[k], g);
    }
}

static int craft_finite(const Craft *c) {
    return isfinite(c->pos.x) && isfinite(c->pos.y) && isfinite(c->vel.x) && isfinite(c->vel.y) &&
           isfinite(c->rot) && isfinite(c->angv);
}

// SIM-3: a NaN that gets into a flying craft (spin, velocity, rotation input, mass) must
// not poison its position: the step keeps the last good state and zeroes the bad rate.
// Before: one NaN made pos NaN and the craft vanished.
TEST(physics_nan_rate_recovers) {
    static World w;
    Craft bp;
    int ci, arm, i;
    for (arm = 0; arm < 4; arm++) {
        Vec2d p0;
        int ok = 1;
        tf_ref2(&bp);
        ci = tf_spawn(&w, &bp);
        tf_place(&w, ci, BODY_EARTH, 0.3, 4000.0, 1, 50.0, 100.0);
        tf_run(&w, 0.5);
        p0 = tf_rel_pos(&w, ci);
        if (arm == 0) w.crafts[ci].angv = NAN;
        else if (arm == 1) w.crafts[ci].vel.x = NAN;
        else if (arm == 2) w.crafts[ci].rotInput = NAN;
        else w.crafts[ci].mass = NAN;   // NaN made inside the step (forces / mass)
        for (i = 0; i < 60; i++) {
            world_step(&w, TF_DT);
            w.nevents = 0;
            ok &= craft_finite(&w.crafts[ci]);
        }
        printf("  NaN arm %d: finite every step %d, alive %d, moved %.1f m in 1 s\n", arm, ok,
               w.crafts[ci].alive, v2d_len(v2d_sub(tf_rel_pos(&w, ci), p0)));
        CHECK_MSG(ok, "arm %d: craft state went non-finite", arm);
        CHECK(w.crafts[ci].alive);
        CHECK_MSG(v2d_len(v2d_sub(tf_rel_pos(&w, ci), p0)) < 200.0, "arm %d: jumped", arm);
    }
}
