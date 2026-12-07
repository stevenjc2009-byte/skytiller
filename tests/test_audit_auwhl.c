// test_audit_auwhl.c - audit of rover / wheel physics and ground contact (wheel.c, drive.c, collide.c).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/drive.h"
#include "sim/resources.h"
#include "sim/simint.h"
#include "sim/terrain.h"
#include "sim/wheel.h"
#include "sim/collide.h"

static World s_w;
static Craft s_bp;
static int s_ci;
static Craft *cr(void) { return &s_w.crafts[s_ci]; }

// Rover: Rover Cab (root), Rover Frame under it, two Rover Wheels on the frame's side, a Light Bar on the cab.
static void rover(Craft *bp, int side) {
    int cab, fr;
    blueprint_clear(bp);
    cab = blueprint_place_root(bp, P_ROVER_CAB);
    fr = blueprint_attach(bp, P_ROVER_CHASSIS, cab, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, fr, side, 0.9f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, fr, side, -0.9f, 0);
    blueprint_attach(bp, P_ROVER_LIGHTBAR, cab, side, 0.5f, 0);
    blueprint_autostage(bp);
}

static void setup(int body, double ang, int side, double alt) {
    double s;
    rover(&s_bp, side);
    s_ci = tf_spawn(&s_w, &s_bp);
    cr()->sas = 0;
    if (body >= 0) {
        terrain_height_slope(body, ang, &s);
        s = atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
        tf_place(&s_w, s_ci, body, ang, alt, 1, 0.0, 0.0);
        cr()->rot = ang - s - SKY_PI * 0.5 + (side == ATT_SIDE_R ? -1.0 : 1.0) * (SKY_PI * 0.5);
    }
}
static void run(double sec, double dt) {
    int n = (int)(sec / dt + 0.5), i;
    for (i = 0; i < n; i++) { world_step(&s_w, dt); s_w.nevents = 0; }
}
static double way(void) { Vec2d r = tf_rel_pos(&s_w, s_ci); return -atan2(r.y, r.x) * v2d_len(r); }
static double speed(void) { return v2d_len(tf_rel_vel(&s_w, s_ci)); }


static double sink_of(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci);
    double cs = cos(cr()->rot), sn = sin(cr()->rot), deep = -1e9;
    int i;
    for (i = 0; i < cr()->nparts; i++) {
        const Part *p = &cr()->parts[i];
        Vec2f h;
        Vec2d q;
        double d;
        if (g_parts[p->def].kind != PK_WHEEL || !part_alive(p)) continue;
        h = wheel_hub(p);
        h.x -= cr()->com.x;
        h.y -= cr()->com.y;
        q = v2d_add(r, v2d((double)h.x * cs - (double)h.y * sn, (double)h.x * sn + (double)h.y * cs));
        d = (g_bodies[cr()->soi].radius + terrain_height(cr()->soi, atan2(q.y, q.x))) - (v2d_len(q) - (double)wheel_radius(p));
        if (d > deep) deep = d;
    }
    return deep;
}
static void drv(double d, double sec, double dt) {
    int n = (int)(sec / dt + 0.5), i;
    for (i = 0; i < n; i++) {
        cr()->driveInput = drive_on_ground(cr()) ? (float)d : 0.0f;
        world_step(&s_w, dt);
        s_w.nevents = 0;
    }
    cr()->driveInput = 0.0f;
}
static double lean_of(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci);
    double up = atan2(r.y, r.x) - SKY_PI * 0.5;
    double a = fabs(wrap_angle(cr()->rot - up));   // 90 deg = lying on a side
    return fabs(a - SKY_PI * 0.5);
}


// ---- drop onto the ground: the tyre damper must not give the energy back ----------------------

static double gentle(int body, double a, double max_deg) {
    double R = g_bodies[body].radius, s;
    int k;
    for (; a < 7.0; a += 20.0 / R) {
        int ok = !terrain_sea_at(body, a) && !terrain_sea_at(body, a + 70.0 / R) && !terrain_sea_at(body, a - 70.0 / R);
        for (k = -60; k <= 60 && ok; k += 2) {
            terrain_height_slope(body, a + k / R, &s);
            ok = fabs(atan(s / R)) * 180.0 / SKY_PI < max_deg;
        }
        if (ok) return a;
    }
    return -1.0;
}
static double up_speed(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci), v = tf_rel_vel(&s_w, s_ci);
    return v2d_dot(v, v2d_norm(r));
}

// Drop the rover `h` m onto flat ground; returns the impact speed, the fastest climb after it and the
// highest the craft gets again (altitude above the start).
static void drop(int body, int side, double dt, double h, double *vimp, double *vup, double *above) {
    double ang = gentle(body, 0.3, 2.0), a0, depth, s, u;
    int i, hit = 0;
    setup(body, ang, side, 0.0);
    depth = wheel_spawn_depth(cr());
    tf_place(&s_w, s_ci, body, ang, depth + h, 1, 0.0, 0.0);
    terrain_height_slope(body, ang, &s);
    s = atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
    cr()->rot = ang - s - SKY_PI * 0.5 + (side == ATT_SIDE_R ? -1.0 : 1.0) * (SKY_PI * 0.5);
    a0 = 0.0;
    *vimp = 0.0;
    *vup = 0.0;
    *above = -1e9;
    for (i = 0; i < (int)(6.0 / dt); i++) {
        world_step(&s_w, dt);
        s_w.nevents = 0;
        if (i == 0) a0 = (double)cr()->altitude;
        u = up_speed();
        if (!hit && u < *vimp) *vimp = u;
        if (!hit && cr()->grounded) hit = 1;
        if (hit && u > *vup) *vup = u;
        if (hit && (double)cr()->altitude - a0 > *above) *above = (double)cr()->altitude - a0;
    }
}

// A rover that lands from 0.5 m must come to rest, not spring back (30 fps used to give the impact
// speed back: the tyre damper is explicit and ran 3 times too hard per sub-step at dt 1/30).
TEST(auwhl_drop_no_rebound) {
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    static const double dts[2] = { 1.0 / 60.0, 1.0 / 30.0 };
    int bi, k, side;
    for (bi = 0; bi < 3; bi++)
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--)
            for (k = 0; k < 2; k++) {
                double vimp, vup, above;
                drop(bodies[bi], side, dts[k], 0.5, &vimp, &vup, &above);
                CHECK_MSG(vimp < -0.5, "%s side %d dt %.4f: no impact (%.2f)", g_bodies[bodies[bi]].name, side, dts[k], vimp);
                CHECK_MSG(vup < 0.35 * -vimp, "%s side %d dt %.4f: sprang back %.2f m/s after a %.2f m/s hit",
                          g_bodies[bodies[bi]].name, side, dts[k], vup, -vimp);
                CHECK_MSG(above < 0.0, "%s side %d dt %.4f: climbed %.2f m above the drop point",
                          g_bodies[bodies[bi]].name, side, dts[k], above);
            }
}

// ---- rest, sleep, mirror, fps parity, coast, determinism --------------------------------------

TEST(auwhl_parked_rover_sleeps) {
    static const double dts[2] = { 1.0 / 60.0, 1.0 / 30.0 };
    int k, side;
    for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--)
        for (k = 0; k < 2; k++) {
            setup(-1, 0, side, 0);
            run(8.0, dts[k]);
            CHECK_MSG(speed() < 0.001, "side %d dt %.4f: still moving at %.4f", side, dts[k], speed());
            CHECK_MSG(cr()->restFrames > 30, "side %d dt %.4f: never went to sleep (%d)", side, dts[k], cr()->restFrames);
            CHECK(sink_of() < 0.02 && sink_of() > -0.02);
            CHECK(cr()->nparts == 5);
        }
}

// Drive R forwards and L backwards: the same way, the same lean, mirror images.
TEST(auwhl_mirror_rovers_drive_alike) {
    double wr, wl, lr = 0.0, ll = 0.0;
    int i;
    setup(-1, 0, ATT_SIDE_R, 0);
    run(3.0, 1.0 / 60);
    wr = way();
    for (i = 0; i < 360; i++) { drv(1.0, 1.0 / 60, 1.0 / 60); if (lean_of() > lr) lr = lean_of(); }
    wr = way() - wr;
    setup(-1, 0, ATT_SIDE_L, 0);
    run(3.0, 1.0 / 60);
    wl = way();
    for (i = 0; i < 360; i++) { drv(-1.0, 1.0 / 60, 1.0 / 60); if (lean_of() > ll) ll = lean_of(); }
    wl = wl - way();
    CHECK(wr > 20.0);
    CHECK_NEAR(wr, wl, 0.02 * wr);
    CHECK(lr < 0.05 && ll < 0.05);
    CHECK(cr()->nparts == 5);
}

// A rover covers the same ground at 30 fps as at 60.
TEST(auwhl_drive_same_at_30_and_60_fps) {
    double w60, w30, w0;
    setup(-1, 0, ATT_SIDE_R, 0);
    run(3.0, 1.0 / 60);
    w0 = way();
    drv(1.0, 6.0, 1.0 / 60);
    w60 = way() - w0;
    setup(-1, 0, ATT_SIDE_R, 0);
    run(3.0, 1.0 / 30);
    w0 = way();
    drv(1.0, 6.0, 1.0 / 30);
    w30 = way() - w0;
    CHECK(w60 > 20.0);
    CHECK_NEAR(w30, w60, 0.03 * w60);
}

// Letting go of the stick: the rover only ever slows (no energy from nothing), and stops.
TEST(auwhl_coast_never_speeds_up) {
    static const double dts[2] = { 1.0 / 60.0, 1.0 / 30.0 };
    int k, i;
    for (k = 0; k < 2; k++) {
        double v0, vmax = 0.0;
        setup(-1, 0, ATT_SIDE_R, 0);
        run(3.0, dts[k]);
        drv(1.0, 3.0, dts[k]);
        v0 = speed();
        CHECK(v0 > 3.0);
        for (i = 0; i < (int)(40.0 / dts[k]); i++) {
            run(dts[k], dts[k]);
            if (speed() > vmax) vmax = speed();
        }
        CHECK_MSG(vmax <= v0 + 0.05, "dt %.4f: coasting sped up %.3f -> %.3f", dts[k], v0, vmax);
        CHECK_MSG(speed() < 0.01, "dt %.4f: still rolling at %.3f after 40 s", dts[k], speed());
    }
}

// Every body with real gravity: the rover lands, stays whole, finite, and goes to sleep.
TEST(auwhl_rover_settles_on_every_body) {
    int b, side;
    for (b = 0; b < BODY_COUNT; b++) {
        double ang;
        if (!g_bodies[b].hasSurface || g_bodies[b].gm / (g_bodies[b].radius * g_bodies[b].radius) < 1.0) continue;
        ang = gentle(b, 0.3, 8.0);
        if (ang < 0.0) continue;
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--) {
            setup(b, ang, side, 2.2);
            run(15.0, 1.0 / 60);
            CHECK_MSG(isfinite(cr()->pos.x) && isfinite(cr()->pos.y) && isfinite(cr()->rot), "%s side %d: not finite", g_bodies[b].name, side);
            CHECK_MSG(cr()->nparts == 5, "%s side %d: lost parts (%d)", g_bodies[b].name, side, cr()->nparts);
            CHECK_MSG(speed() < 0.01, "%s side %d: still moving %.3f", g_bodies[b].name, side, speed());
            CHECK_MSG(sink_of() < 0.05, "%s side %d: tyres %.3f m into the ground", g_bodies[b].name, side, sink_of());
        }
    }
}

// The ground repeats exactly once round the planet (wrap-around at the seam).
TEST(auwhl_terrain_wraps_cleanly) {
    int b, i;
    for (b = 0; b < BODY_COUNT; b++) {
        double worst = 0.0, ws = 0.0;
        if (!g_bodies[b].hasSurface) continue;
        for (i = 0; i < 400; i++) {
            double a = -3.2 + 0.0161 * i, s0, s1, h0 = terrain_height_slope(b, a, &s0), h1 = terrain_height_slope(b, a + SKY_TAU, &s1);
            if (fabs(h1 - h0) > worst) worst = fabs(h1 - h0);
            if (fabs(s1 - s0) > ws) ws = fabs(s1 - s0);
        }
        CHECK_MSG(worst < 1e-3 && ws < 1e-3, "%s: ground differs round the seam (h %.6f s %.6f)", g_bodies[b].name, worst, ws);
    }
}

// The same run twice gives the same bits.
TEST(auwhl_rover_run_is_deterministic) {
    double a[3], b[3];
    int run_i;
    for (run_i = 0; run_i < 2; run_i++) {
        double *o = run_i ? b : a;
        setup(BODY_MOON, gentle(BODY_MOON, 0.3, 4.0), ATT_SIDE_R, 2.2);
        run(4.0, 1.0 / 60);
        drv(1.0, 3.0, 1.0 / 60);
        o[0] = cr()->pos.x; o[1] = cr()->pos.y; o[2] = cr()->rot;
    }
    CHECK(memcmp(a, b, sizeof a) == 0);
}
