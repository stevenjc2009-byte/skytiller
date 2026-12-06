// test_terrain_pads.c - the second launch pad (multiplayer only): terrain_set_pads / terrain_pads /
// terrain_pad_angle. With one pad the ground must be exactly what it was before the second pad existed.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "terrain_hash.h"
#include "sim/terrain.h"

#define HASH_ONE_PAD 0x892cceffb132932bull   // terrain_pad_hash() with the runway (ASK-A11); 0x159325cfef58adfaull before it,
                                             // which TERRAIN_STRIP_LEN 40 (no runway) still gives

static double metres(double ang_diff) { return ang_diff * g_bodies[BODY_EARTH].radius; }

// Largest |slope| (m per m, real gradient) and largest height step between 0.25 m samples, +-260 m around a pad.
static void edge_stats(int pad, double *maxSlope, double *maxStep) {
    double R = g_bodies[BODY_EARTH].radius, c = terrain_pad_angle(pad), sl, prev = 0.0;
    *maxSlope = *maxStep = 0.0;
    for (int i = -1040; i <= 1040; i++) {
        double h = terrain_height_slope(BODY_EARTH, c + (double)i * 0.25 / R, &sl);
        if (fabs(sl) / R > *maxSlope) *maxSlope = fabs(sl) / R;   // slope is per radian: divide by R for m per m
        if (i > -1040 && fabs(h - prev) > *maxStep) *maxStep = fabs(h - prev);
        prev = h;
    }
}

TEST(terrain_pads_one_pad_is_bit_identical) {
    CHECK(terrain_pads() == 1);                   // the default: no second pad unless multiplayer asks
    CHECK(terrain_pad_hash() == HASH_ONE_PAD);
    terrain_set_pads(1);
    CHECK(terrain_pads() == 1);
    CHECK(terrain_pad_hash() == HASH_ONE_PAD);
    terrain_set_pads(2);
    CHECK(terrain_pads() == 2);
    CHECK(terrain_pad_hash() != HASH_ONE_PAD);   // the hash does see pad 1
    terrain_set_pads(1);
    CHECK(terrain_pad_hash() == HASH_ONE_PAD);   // back to one pad restores the ground exactly
    terrain_set_pads(7);                          // out of range counts as all four
    CHECK(terrain_pads() == 4);
    terrain_set_pads(0);                          // and below one as one
    CHECK(terrain_pads() == 1);
    CHECK(terrain_pad_hash() == HASH_ONE_PAD);
}

TEST(terrain_pads_second_pad_geometry) {
    double a0 = terrain_pad_angle(0), a1 = terrain_pad_angle(1);
    CHECK(a0 == TERRAIN_PAD_ANGLE);
    CHECK_NEAR(metres(a1 - a0), 600.0, 1e-6);
    CHECK(metres(a1 - a0) > 2.0 * 240.0);   // each flat zone is the pad half width + 200 m blend
    for (int pad = 1; pad < TERRAIN_MAX_PADS; pad++) {
        CHECK_NEAR(metres(terrain_pad_angle(pad) - terrain_pad_angle(pad - 1)), 600.0, 1e-6);
        for (int i = -300; i <= 300; i += 5)
            CHECK(!terrain_sea_at(BODY_EARTH, terrain_pad_angle(pad) + i / g_bodies[BODY_EARTH].radius));
    }
    CHECK(terrain_pad_angle(99) == terrain_pad_angle(TERRAIN_MAX_PADS - 1));
}

TEST(terrain_pads_both_pads_are_flat_and_pad_zero_unchanged) {
    double R = g_bodies[BODY_EARTH].radius, s0, st0, s1, st1, sl;
    double before[81], maxd = 0.0;
    terrain_set_pads(1);
    for (int i = 0; i <= 80; i++) before[i] = terrain_height(BODY_EARTH, terrain_pad_angle(0) + (double)(i - 40) * 5.0 / R);
    edge_stats(0, &s0, &st0);
    terrain_set_pads(TERRAIN_MAX_PADS);
    for (int i = 0; i <= 80; i++) {
        double d = fabs(terrain_height(BODY_EARTH, terrain_pad_angle(0) + (double)(i - 40) * 5.0 / R) - before[i]);
        if (d > maxd) maxd = d;
    }
    CHECK(maxd == 0.0);   // pad 0's ground does not care about the others
    for (int pad = 0; pad < TERRAIN_MAX_PADS; pad++) {
        double hc = terrain_height(BODY_EARTH, terrain_pad_angle(pad)), worst = 0.0, worstSl = 0.0;
        for (int i = -160; i <= 160; i++) {        // +-40 m: the pad itself
            double h = terrain_height_slope(BODY_EARTH, terrain_pad_angle(pad) + (double)i * 0.25 / R, &sl);
            if (fabs(h - hc) > worst) worst = fabs(h - hc);
            if (fabs(sl) > worstSl) worstSl = fabs(sl);
        }
        CHECK_MSG(worst < 1e-9 && worstSl < 1e-6, "pad %d not flat: dh %.3g slope %.3g", pad, worst, worstSl);
    }
    edge_stats(0, &s0, &st0);
    for (int pad = 1; pad < TERRAIN_MAX_PADS; pad++) {
        edge_stats(pad, &s1, &st1);
        printf("    pad 0 edge: max slope %.3f, max 0.25 m step %.3f m | pad %d: %.3f, %.3f m\n", s0, st0, pad, s1, st1);
        CHECK(s1 <= 2.0 * s0 + 0.1 && st1 <= 2.0 * st0 + 0.05);   // no cliff that pad 0 does not have
        CHECK(s1 < 1.0 && st1 < 0.25);                            // and nothing steeper than 45 degrees at all
    }
    terrain_set_pads(1);
}

static void rests_on(int pad) {
    Craft bp, c;
    static World w;
    double rot0, maxMove = 0.0, maxTilt = 0.0, maxVel = 0.0;
    Vec2d p0;
    terrain_set_pads(TERRAIN_MAX_PADS);
    tf_ref2(&bp);
    world_init(&w);
    blueprint_spawn(&bp, &c, 0.0, 3, pad);
    w.active = world_add_craft(&w, &c);
    CHECK(w.active >= 0);
    rot0 = w.crafts[w.active].rot;
    p0 = tf_rel_pos(&w, w.active);
    CHECK(fabs(atan2(p0.y, p0.x) - terrain_pad_angle(pad)) < 1e-4);
    for (int s = 0; s < 30 * 60; s++) {
        Vec2d p, d;
        tf_run(&w, TF_DT);
        p = tf_rel_pos(&w, w.active);
        d = v2d(p.x - p0.x, p.y - p0.y);
        if (sqrt(d.x * d.x + d.y * d.y) > maxMove) maxMove = sqrt(d.x * d.x + d.y * d.y);
        if (fabs(w.crafts[w.active].rot - rot0) > maxTilt) maxTilt = fabs(w.crafts[w.active].rot - rot0);
        {
            Vec2d v = tf_rel_vel(&w, w.active);
            if (sqrt(v.x * v.x + v.y * v.y) > maxVel) maxVel = sqrt(v.x * v.x + v.y * v.y);
        }
    }
    printf("    pad %d, 30 s: max move %.4f m, max tilt %.5f rad, max speed %.4f m/s\n", pad, maxMove, maxTilt, maxVel);
    CHECK(maxMove < 0.05 && maxTilt < 0.01 && maxVel < 0.1);   // no sinking, jitter or tilt
    CHECK(w.crafts[w.active].alive && w.crafts[w.active].grounded);
    terrain_set_pads(1);
}

TEST(terrain_pads_craft_rests_still_on_pads) {
    for (int pad = 1; pad < TERRAIN_MAX_PADS; pad++) rests_on(pad);
}
