// test_audit_aurov.c - rover / wheel fixes of 2026-12-07 (aurov): the demo rover's com, driving on tiny moons,
// low-g lean, settling after a drop, turned (inv) wheel parts, the parking-brake step, four-wheel rebound.
// The demo rover comes from game/demo_show.c, which tests/test_show.c compiles in.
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
#include "game/demo.h"

static World s_w;
static Craft s_bp;
static Craft s_copy;
static int s_ci;
static Craft *cr(void) { return &s_w.crafts[s_ci]; }

// The demo rover (side R), or its mirror image (side L: the same rover built facing the other way).
static void rover(Craft *bp, int side) {
    blueprint_clear(bp);
    if (side == ATT_SIDE_R) {
        demo_show_build("show19", bp, NULL);
    } else {
        int cab = blueprint_place_root(bp, P_ROVER_CAB);
        int fr = blueprint_attach(bp, P_ROVER_CHASSIS, cab, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ROVER_WHEEL, cab, ATT_SIDE_L, 0.5f, 0);
        blueprint_attach(bp, P_ROVER_WHEEL, fr, ATT_SIDE_L, -0.5f, 0);
        blueprint_attach(bp, P_ROVER_LIGHTBAR, cab, ATT_SIDE_R, 0.5f, 0);
    }
    blueprint_autostage(bp);
}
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
static double ground_tilt(int body, double ang) {
    double s;
    terrain_height_slope(body, ang, &s);
    return atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
}
// Heading that puts the belly side of a plane on the ground (see wheel_spawn_turn).
static double stand_rot(int body, double ang, int side) {
    return ang - ground_tilt(body, ang) - SKY_PI * 0.5 + (side == ATT_SIDE_R ? -1.0 : 1.0) * (SKY_PI * 0.5);
}
static void place(int body, double ang, int side, double h) {
    tf_place(&s_w, s_ci, body, ang, wheel_spawn_depth(cr()) + h, 1, 0.0, 0.0);
    cr()->rot = stand_rot(body, ang, side);
}
static void setup(int body, double ang, int side, double h) {
    rover(&s_bp, side);
    s_ci = tf_spawn(&s_w, &s_bp);
    cr()->sas = 0;
    place(body, ang, side, h);
}
static void run(double sec, double dt) {
    int n = (int)(sec / dt + 0.5), i;
    for (i = 0; i < n; i++) { world_step(&s_w, dt); s_w.nevents = 0; }
}
static double way(void) { Vec2d r = tf_rel_pos(&s_w, s_ci); return -atan2(r.y, r.x) * v2d_len(r); }
static double speed(void) { return v2d_len(tf_rel_vel(&s_w, s_ci)); }
// Signed angle between the craft and the ground under it, 0 = standing on its tyres.
static double tilt_of(int side) {
    Vec2d r = tf_rel_pos(&s_w, s_ci);
    double an = atan2(r.y, r.x);
    return wrap_angle(cr()->rot - stand_rot(cr()->soi, an, side));
}
// Drive for sec seconds; returns the worst lean (|tilt|) on the way.
static double drive(double d, double sec, double dt, int side) {
    int n = (int)(sec / dt + 0.5), i;
    double lean = 0.0;
    for (i = 0; i < n; i++) {
        cr()->driveInput = drive_on_ground(cr()) ? (float)d : 0.0f;
        world_step(&s_w, dt);
        s_w.nevents = 0;
        if (fabs(tilt_of(side)) > lean) lean = fabs(tilt_of(side));
    }
    cr()->driveInput = 0.0f;
    return lean;
}
// Height of the com over the midpoint of the lowest and highest tyre along the craft (m).
static double com_off_wheels(const Craft *c) {
    float lo = 1e9f, hi = -1e9f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        float y;
        if (g_parts[c->parts[i].def].kind != PK_WHEEL) continue;
        y = wheel_hub(&c->parts[i]).y;
        if (y < lo) lo = y;
        if (y > hi) hi = y;
    }
    return fabs((double)c->com.y - 0.5 * ((double)lo + (double)hi));
}

// ---- 1: the demo rover carries its weight between its wheels ----------------------------------

TEST(aurov_demo_rover_com_between_wheels) {
    int side, nw = 0, i;
    for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--) {
        rover(&s_bp, side);
        s_ci = tf_spawn(&s_w, &s_bp);
        nw = 0;
        for (i = 0; i < cr()->nparts; i++) nw += g_parts[cr()->parts[i].def].kind == PK_WHEEL;
        CHECK(nw == 2);
        CHECK_MSG(com_off_wheels(cr()) < 0.1, "side %d: com %.3f m off the wheel midpoint (was 0.64: flipped on its roof)", side, com_off_wheels(cr()));
    }
}

// Forward, hard reverse, forward again, at both frame rates, on both sides: it stays on its tyres.
TEST(aurov_demo_rover_drives_and_turns) {
    static const double dts[2] = { 1.0 / 60.0, 1.0 / 30.0 };
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    int bi, k, side;
    for (bi = 0; bi < 3; bi++)
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--)
            for (k = 0; k < 2; k++) {
                double ang = gentle(bodies[bi], 0.3, 2.0), w0, lean, dir = side == ATT_SIDE_R ? 1.0 : -1.0;
                setup(bodies[bi], ang, side, 0.0);
                run(3.0, dts[k]);
                CHECK_MSG(fabs(tilt_of(side)) < 0.05, "%s side %d dt %.3f: not on its tyres at rest (%.3f)", g_bodies[bodies[bi]].name, side, dts[k], tilt_of(side));
                w0 = way();
                lean = drive(dir, 6.0, dts[k], side);
                CHECK_MSG(fabs(way() - w0) > 5.0, "%s side %d dt %.3f: forward went %.1f m", g_bodies[bodies[bi]].name, side, dts[k], fabs(way() - w0));
                CHECK_MSG(lean < 0.3, "%s side %d dt %.3f: forward lean %.3f", g_bodies[bodies[bi]].name, side, dts[k], lean);
                w0 = way();
                lean = drive(-dir, 8.0, dts[k], side);
                CHECK_MSG(lean < 0.3, "%s side %d dt %.3f: reverse lean %.3f", g_bodies[bodies[bi]].name, side, dts[k], lean);
                CHECK_MSG(cr()->nparts == 5, "%s side %d dt %.3f: parts lost (%d)", g_bodies[bodies[bi]].name, side, dts[k], cr()->nparts);
            }
}

// ---- 2 + 3: tiny moons: tyres grip, and nothing leans the rover over -------------------------

TEST(aurov_drives_on_tiny_moons) {
    static const int bodies[3] = { BODY_PHOBOS, BODY_DEIMOS, BODY_EROS };
    int bi, side, dirn;
    for (bi = 0; bi < 3; bi++)
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--)
            for (dirn = 1; dirn >= -1; dirn -= 2) {
                int b = bodies[bi];
                double ang = gentle(b, 0.3, 8.0), w0, lean, d = (double)dirn * (side == ATT_SIDE_R ? 1.0 : -1.0);
                if (ang < 0.0) { CHECK_MSG(0, "%s: no gentle ground", g_bodies[b].name); continue; }
                setup(b, ang, side, 0.01);
                run(3.0, 1.0 / 60.0);
                w0 = way();
                lean = drive(d, 20.0, 1.0 / 60.0, side);
                CHECK_MSG(fabs(way() - w0) > 1.0, "%s side %d dir %d: only %.2f m in 20 s (wheels slip in place)", g_bodies[b].name, side, dirn, fabs(way() - w0));
                CHECK_MSG(lean < 0.35, "%s side %d dir %d: leaned %.3f rad", g_bodies[b].name, side, dirn, lean);
                CHECK_MSG(cr()->grounded || speed() < 12.0, "%s side %d dir %d: flew off at %.1f m/s", g_bodies[b].name, side, dirn, speed());
            }
}

// Earth, Moon and Mars drive as before: the traction floor is for tiny moons only.
TEST(aurov_normal_worlds_drive_unchanged) {
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    int bi;
    for (bi = 0; bi < 3; bi++) {
        int b = bodies[bi];
        double ang = gentle(b, 0.3, 2.0), w0, lean;
        setup(b, ang, ATT_SIDE_R, 0.0);
        run(3.0, 1.0 / 60.0);
        w0 = way();
        lean = drive(1.0, 8.0, 1.0 / 60.0, ATT_SIDE_R);
        printf("aurov: %s drove %.2f m in 8 s, lean %.3f\n", g_bodies[b].name, fabs(way() - w0), lean);
        CHECK_MSG(lean < 0.2, "%s lean %.3f", g_bodies[b].name, lean);
        CHECK(fabs(way() - w0) > 10.0);
    }
}

TEST(aurov_low_gravity_lean_small) {
    static const int bodies[4] = { BODY_MOON, BODY_IO, BODY_EUROPA, BODY_MARS };
    int bi, side;
    for (bi = 0; bi < 4; bi++)
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--) {
            int b = bodies[bi];
            double ang = gentle(b, 0.3, 4.0), lean, dir = side == ATT_SIDE_R ? 1.0 : -1.0;
            setup(b, ang, side, 0.0);
            run(3.0, 1.0 / 60.0);
            lean = drive(dir, 8.0, 1.0 / 60.0, side);
            CHECK_MSG(lean < 0.15, "%s side %d: wheelie lean %.3f rad", g_bodies[b].name, side, lean);
        }
}

// ---- 4: a 0.6 m drop leaves the rover flat, not asleep on a tilt ------------------------------

TEST(aurov_drop_settles_flat) {
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    int bi, side, k;
    for (bi = 0; bi < 3; bi++)
        for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--)
            for (k = 0; k < 6; k++) {
                int b = bodies[bi];
                double dt = k & 1 ? 1.0 / 30.0 : 1.0 / 60.0, ang = gentle(b, 0.3 + 0.5 * k, 12.0);
                if (ang < 0.0) continue;
                setup(b, ang, side, 0.6);
                run(12.0, dt);
                CHECK_MSG(fabs(tilt_of(side)) < 0.1, "%s side %d ang %.2f dt %.3f: rests tilted %.3f rad (rest %d)", g_bodies[b].name, side, ang, dt, tilt_of(side), cr()->restFrames);
                CHECK_MSG(speed() < 0.05, "%s side %d ang %.2f dt %.3f: still moving at %.3f", g_bodies[b].name, side, ang, dt, speed());
            }
}

// ---- 5: turned wheel parts (Part.inv) count like flipped ones ---------------------------------

TEST(aurov_inv_wheels_stance) {
    int i, side;
    for (side = ATT_SIDE_R; side >= ATT_SIDE_L; side--) {
        double turn0, depth0;
        rover(&s_bp, side);
        s_ci = tf_spawn(&s_w, &s_bp);
        turn0 = wheel_spawn_turn(cr());
        depth0 = wheel_spawn_depth(cr());
        CHECK(fabs(turn0) > 1.0 && depth0 > 0.5);
        // flip and inv together put the tyre back where it was: same plane, same stance
        s_copy = *cr();
        for (i = 0; i < s_copy.nparts; i++) if (g_parts[s_copy.parts[i].def].kind == PK_WHEEL) { s_copy.parts[i].flip ^= 1; s_copy.parts[i].inv ^= 1; }
        CHECK_MSG(fabs(wheel_spawn_turn(&s_copy) - turn0) < 1e-9, "side %d: flip+inv turn %.4f vs %.4f", side, wheel_spawn_turn(&s_copy), turn0);
        CHECK(fabs(wheel_spawn_depth(&s_copy) - depth0) < 1e-9);
        // inv alone puts the tyre on the other side of the part (a hub that moved): the plane is no plane
        // or stands the other way round, never the same side
        s_copy = *cr();
        for (i = 0; i < s_copy.nparts; i++) if (g_parts[s_copy.parts[i].def].kind == PK_WHEEL) s_copy.parts[i].inv ^= 1;
        {
            Vec2f h0, h1;
            for (i = 0; i < s_copy.nparts; i++) if (g_parts[s_copy.parts[i].def].kind == PK_WHEEL) break;
            h0 = wheel_hub(&cr()->parts[i]);
            h1 = wheel_hub(&s_copy.parts[i]);
            CHECK(fabsf(h1.x - s_copy.parts[i].x) > 0.1f && (h1.x - s_copy.parts[i].x) * (h0.x - cr()->parts[i].x) < 0.0f);
        }
        CHECK(wheel_spawn_turn(&s_copy) * turn0 <= 0.0);
    }
}

// ---- 6: the parking brake lets go smoothly ----------------------------------------------------

TEST(aurov_wheel_mu_continuous) {
    static Craft c;
    Part p;
    double v, prev, worst = 0.0, grip = 0.8;
    memset(&c, 0, sizeof c);
    memset(&p, 0, sizeof p);
    CHECK(fabs(wheel_mu(&c, &p, grip, 0.0) - grip) < 1e-12);
    CHECK(fabs(wheel_mu(&c, &p, grip, WHEEL_PARK_V) - WHEEL_MU) < 1e-12);
    CHECK(fabs(wheel_mu(&c, &p, grip, -2.0) - WHEEL_MU) < 1e-12);
    prev = wheel_mu(&c, &p, grip, 0.0);
    for (v = 0.001; v < 1.0; v += 0.001) {
        double m = wheel_mu(&c, &p, grip, v), st = fabs(m - prev);
        if (st > worst) worst = st;
        CHECK_MSG(m <= prev + 1e-12, "mu rises with speed at %.3f", v);
        CHECK_MSG(fabs(wheel_mu(&c, &p, grip, -v) - m) < 1e-12, "mu not symmetric at %.3f", v);
        prev = m;
    }
    CHECK_MSG(worst < 0.02, "mu steps %.4f in 1 mm/s (was a %.2f jump at %.1f m/s)", worst, grip - WHEEL_MU, WHEEL_PARK_V);
    // powered or braked: unchanged
    c.driveNow = 1.0f;
    CHECK(fabs(wheel_mu(&c, &p, grip, 0.1) - WHEEL_MU) < 1e-12);
    c.driveNow = 0.0f;
    p.state |= PS_DEPLOYED;
    CHECK(fabs(wheel_mu(&c, &p, grip, 3.0) - grip) < 1e-12);
}

// ---- 7: many tyres on the ground at once still do not spring back -----------------------------

// A long rover: cab, two frames, four tyres (two on the first frame, two on the second).
static void long_rover(Craft *bp) {
    int cab, f1, f2;
    blueprint_clear(bp);
    cab = blueprint_place_root(bp, P_ROVER_CAB);
    f1 = blueprint_attach(bp, P_ROVER_CHASSIS, cab, ATT_BOTTOM, 0.0f, 0);
    f2 = blueprint_attach(bp, P_ROVER_CHASSIS, f1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, f1, ATT_SIDE_R, 0.9f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, f1, ATT_SIDE_R, -0.1f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, f2, ATT_SIDE_R, 0.9f, 0);
    blueprint_attach(bp, P_ROVER_WHEEL, f2, ATT_SIDE_R, -0.1f, 0);
    blueprint_autostage(bp);
}
static double up_speed(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci), v = tf_rel_vel(&s_w, s_ci);
    return v2d_dot(v, v2d_norm(r));
}
TEST(aurov_four_tyres_no_rebound) {
    static const int bodies[3] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    static const double dts[2] = { 1.0 / 60.0, 1.0 / 30.0 };
    int bi, k, i, nw;
    for (bi = 0; bi < 3; bi++)
        for (k = 0; k < 2; k++) {
            int b = bodies[bi];
            double ang = gentle(b, 0.3, 2.0), vimp = 0.0, vup = 0.0, dt = dts[k];
            int hit = 0;
            long_rover(&s_bp);
            s_ci = tf_spawn(&s_w, &s_bp);
            cr()->sas = 0;
            nw = 0;
            for (i = 0; i < cr()->nparts; i++) nw += g_parts[cr()->parts[i].def].kind == PK_WHEEL;
            CHECK_MSG(nw == 4, "%d tyres built", nw);
            place(b, ang, ATT_SIDE_R, 0.5);
            for (i = 0; i < (int)(6.0 / dt); i++) {
                double u;
                world_step(&s_w, dt);
                s_w.nevents = 0;
                u = up_speed();
                if (!hit && u < vimp) vimp = u;
                if (!hit && cr()->grounded) hit = 1;
                if (hit && u > vup) vup = u;
            }
            CHECK_MSG(vimp < -0.5, "%s dt %.3f: no impact (%.2f)", g_bodies[b].name, dt, vimp);
            CHECK_MSG(vup < 0.35 * -vimp, "%s dt %.3f: four tyres sprang back %.2f m/s after a %.2f m/s hit", g_bodies[b].name, dt, vup, -vimp);
        }
}
