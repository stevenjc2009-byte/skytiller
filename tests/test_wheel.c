// test_wheel.c - PLANE-1: wheels roll, brake and hold, and a plane takes off from and lands on them.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/resources.h"
#include "sim/simint.h"
#include "sim/terrain.h"
#include "sim/wheel.h"

static World s_w;
static Craft s_bp;

// A small plane: Acorn Pod, two tanks, Swift Jet, a Long Wing on top, an Elevator pair at the tail, a
// nose wheel and a main wheel just behind the centre of mass on the belly (ATT_SIDE_R = nose right).
static void wheel_plane(Craft *bp, int belly) {
    int top = belly == ATT_SIDE_R ? ATT_SIDE_L : ATT_SIDE_R, pod, tank, tail;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    tank = blueprint_attach(bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    tail = blueprint_attach(bp, P_TANK_1x2, tank, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_JET_S, tail, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_WING_L, tank, top, -0.2f, 0);
    blueprint_attach(bp, P_ELEVATOR, tail, ATT_SIDE_R, -0.3f, 1);
    blueprint_attach(bp, P_WHEEL, tank, belly, 1.5f, 0);
    blueprint_attach(bp, P_WHEEL, tank, belly, -1.75f, 0);
    blueprint_autostage(bp);
}

// How far the nose points above the horizon (rad) and the way gone along the ground (m) from the pad.
static double pitch(const Craft *c, Vec2d r, int belly) {
    double up = wrap_angle(c->rot - atan2(r.y, r.x) + SKY_PI * 0.5);   // 0 = nose up
    return SKY_PI * 0.5 - (belly == ATT_SIDE_R ? -up : up);
}
static double way(Vec2d r) { return -(atan2(r.y, r.x) - SKY_PI * 0.5) * v2d_len(r); }

static int s_ci;
static Craft *cr(void) { return &s_w.crafts[s_ci]; }
static double way_now(void) { return way(tf_rel_pos(&s_w, s_ci)); }
static double speed(void) { return v2d_len(tf_rel_vel(&s_w, s_ci)); }
static void brakes(int on) {
    int i;
    for (i = 0; i < cr()->nparts; i++)
        if (cr()->parts[i].def == P_WHEEL)
            cr()->parts[i].state = (uint8_t)(on ? cr()->parts[i].state | PS_DEPLOYED : cr()->parts[i].state & ~PS_DEPLOYED);
}
static int wheels_left(void) {
    int i, n = 0;
    for (i = 0; i < cr()->nparts; i++) n += cr()->parts[i].def == P_WHEEL && part_alive(&cr()->parts[i]);
    return n;
}
// The plane `alt` m up over the ground at angle ang, lying along it, going right at vt, down at vd.
static void over_ground(double ang, double alt, double vt, double vd) {
    double s;
    wheel_plane(&s_bp, ATT_SIDE_R);
    s_ci = tf_spawn(&s_w, &s_bp);
    terrain_height_slope(BODY_EARTH, ang, &s);
    s = atan(s / (g_bodies[BODY_EARTH].radius + terrain_height(BODY_EARTH, ang)));
    tf_place(&s_w, s_ci, BODY_EARTH, ang, alt, 1, -vd, -vt);
    cr()->rot -= SKY_PI * 0.5 + s;
    cr()->sas = 0;
}

// Straight from the builder a plane stands on its wheels, still, the way its wheels point.
TEST(wheel_plane_spawns_on_its_wheels) {
    int k, i;
    for (k = 0; k < 2; k++) {
        int belly = k ? ATT_SIDE_L : ATT_SIDE_R;
        double w0;
        wheel_plane(&s_bp, belly);
        s_ci = tf_spawn(&s_w, &s_bp);
        CHECK(cr()->nparts == 9);
        CHECK(cr()->parts[6].def == P_ELEVATOR && (cr()->parts[7].flip != 0) == k);
        tf_run(&s_w, 2.0);
        w0 = way_now();
        CHECK_NEAR(pitch(cr(), tf_rel_pos(&s_w, s_ci), belly), 0.0, 0.02);
        // nose to the right (wheels on the right) or to the left
        CHECK(sin(cr()->rot) * (k ? 1.0 : -1.0) > 0.99);
        CHECK(cr()->grounded && cr()->nparts == 9 && wheels_left() == 2);
        for (i = 0; i < cr()->nparts; i++) CHECK(part_alive(&cr()->parts[i]));
        tf_run(&s_w, 60.0);
        CHECK_MSG(fabs(way_now() - w0) < 0.01, "crept %.4f m", way_now() - w0);
        CHECK(fabs(w0) < 0.5);
    }
}

// Anything that is not a plane on its wheels still starts nose up.
TEST(wheel_others_spawn_upright) {
    int k, t;
    for (k = 0; k < 5; k++) {
        blueprint_clear(&s_bp);
        t = blueprint_attach(&s_bp, P_TANK_1x4, blueprint_place_root(&s_bp, P_POD1), ATT_BOTTOM, 0.0f, 0);
        if (k == 0) blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, -1.5f, 1);                // one each side
        if (k == 4) { blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, -1.5f, 1);              // two each side
                      blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, 1.5f, 1); }
        if (k == 1) blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, 1.5f, 0);                 // one only
        if (k == 2) { blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, -1.0f, 0);              // both behind
                      blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, -2.0f, 0); }
        if (k == 3) { blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, 1.6f, 0);               // a side tank hangs lower
                      blueprint_attach(&s_bp, P_WHEEL, t, ATT_SIDE_R, -1.6f, 0);
                      CHECK(blueprint_attach(&s_bp, P_TANK_2x2, blueprint_attach(&s_bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 0), ATT_SIDE_R, 0.0f, 0) >= 0); }
        blueprint_autostage(&s_bp);
        s_ci = tf_spawn(&s_w, &s_bp);
        CHECK_MSG(fabs(cr()->rot) < 1e-9, "case %d rot %.3f", k, cr()->rot);
    }
}

// Jet on: it rolls off by itself, runs to flying speed on its wheels and lifts off the ground.
TEST(wheel_plane_takes_off) {
    double v5 = 0.0, off = 0.0, offv = 0.0;
    int i;
    wheel_plane(&s_bp, ATT_SIDE_R);
    s_ci = tf_spawn(&s_w, &s_bp);
    tf_run(&s_w, 1.0);
    cr()->sas = 1;
    cr()->throttle = 1.0f;
    world_stage(&s_w);
    for (i = 0; i < 25 * 60; i++) {
        double p = pitch(cr(), tf_rel_pos(&s_w, s_ci), ATT_SIDE_R);
        cr()->rotInput = speed() > 70.0 && p < 0.15 ? 0.3f : 0.0f;   // gently: full up on flat ground hits the jet
        tf_run(&s_w, TF_DT);
        if (i == 5 * 60) v5 = speed();
        if (off <= 0.0 && cr()->altitude > 5.0f) { off = way_now(); offv = speed(); }
    }
    printf("  take-off: %.1f m/s after 5 s, off the ground in %.0f m at %.0f m/s, %.0f m up after 25 s\n",
           v5, off, offv, (double)cr()->altitude);
    CHECK(cr()->alive && cr()->nparts == 9 && wheels_left() == 2);
    CHECK(v5 > 35.0);
    CHECK(off > 100.0 && off < TERRAIN_STRIP_LEN);   // to the right, still over the runway
    CHECK(cr()->altitude > 200.0f);
}

// Touch down at v m/s: every part survives. Returns the way rolled in the next `sec` s, brakes as asked.
static double landing(double v, double down, int brake, double sec, double *vend) {
    double w0;
    int i;
    over_ground(SKY_PI * 0.5, 2.3, v, down);
    for (i = 0; i < 180 && !cr()->grounded; i++) tf_run(&s_w, TF_DT);
    CHECK(cr()->grounded);
    brakes(brake);
    w0 = way_now();
    tf_run(&s_w, sec);
    *vend = speed();
    CHECK_MSG(cr()->alive && cr()->nparts == 9 && wheels_left() == 2, "v %.0f down %.1f brake %d: %d parts %d wheels",
              v, down, brake, cr()->nparts, wheels_left());
    return way_now() - w0;
}

TEST(wheel_plane_lands_rolls_and_brakes) {
    double v, d, ve, vb, roll, stop;
    for (v = 20.0; v <= 60.0; v += 20.0) {
        for (d = 1.0; d <= 3.0; d += 1.0) {
            roll = landing(v, d, 0, 4.0, &ve);
            stop = landing(v, d, 1, 20.0, &vb);
            printf("  land %.0f m/s, %.0f down: rolls %.0f m in 4 s (%.1f m/s left), braked stop %.0f m\n", v, d, roll, ve, stop);
            CHECK(ve > v * 0.6);
            CHECK(roll > v * 4.0 * 0.75);
            CHECK(vb < 0.05);
            CHECK(stop > 5.0 && stop < v * v / 8.0 + 5.0);
        }
    }
}

// On a 6 to 9 deg hill: brakes hold, the parking brake holds, and a rolling plane rolls down, not up.
static double hill(double lo) {
    double a, s, s0, R = g_bodies[BODY_EARTH].radius;
    for (a = 0.2; a < 6.0; a += 1.0 / R) {
        int k, ok = !terrain_sea_at(BODY_EARTH, a);
        terrain_height_slope(BODY_EARTH, a, &s0);
        for (k = -14; k <= 14 && ok; k += 2) {
            terrain_height_slope(BODY_EARTH, a + k / R, &s);
            s = atan(s0 > 0.0 ? s / R : -s / R) * 180.0 / SKY_PI;   // all one way
            ok = s > lo && s < lo + 3.0;
        }
        if (ok) return a;
    }
    return -1.0;
}

TEST(wheel_holds_on_a_slope) {
    double lo;
    for (lo = 3.0; lo <= 9.0; lo += 3.0) {
        double ang = hill(lo), w0, down, s;
        int b;
        CHECK_MSG(ang > 0.0, "no %.0f deg hill", lo);
        if (ang < 0.0) continue;
        terrain_height_slope(BODY_EARTH, ang, &s);
        for (b = 0; b < 2; b++) {                       // parking brake alone, then brakes on
            over_ground(ang, 1.95, 0.0, 0.0);
            brakes(b);
            tf_run(&s_w, 4.0);
            w0 = way_now();
            tf_run(&s_w, 60.0);
            CHECK_MSG(cr()->alive && fabs(way_now() - w0) < 0.02, "%.0f deg brakes %d crept %.3f m", lo, b, way_now() - w0);
        }
        tf_run(&s_w, 1.0);
        for (b = 1; b >= 0; b--) {                      // given a 3 m/s push: brakes stop it, else it rolls off
            over_ground(ang, 1.9, 0.0, 0.0);
            down = s > 0.0 ? 1.0 : -1.0;                // ground rises CCW = downhill is to the right
            tf_run(&s_w, 1.0);
            brakes(b);
            cr()->vel = v2d_add(cr()->vel, v2d_scale(v2d(sin(ang), -cos(ang)), 3.0 * down));
            cr()->restFrames = 0;
            cr()->parked = 0;
            w0 = way_now();
            tf_run(&s_w, 2.0);
            printf("  %.0f deg hill, 3 m/s push downhill, brakes %d: %.2f m in 2 s, then %.2f m/s\n", lo, b, (way_now() - w0) * down, speed());
            if (b) CHECK((way_now() - w0) * down > 0.2 && (way_now() - w0) * down < 2.0 && speed() < 0.05);
            else CHECK((way_now() - w0) * down > 6.0 && speed() > 3.0);
        }
    }
}

// Brakes on hold the plane against a little power, brakes off let it go.
TEST(wheel_brakes_hold_against_power) {
    int b;
    for (b = 1; b >= 0; b--) {
        wheel_plane(&s_bp, ATT_SIDE_R);
        s_ci = tf_spawn(&s_w, &s_bp);
        tf_run(&s_w, 1.0);
        brakes(b);
        cr()->throttle = 0.15f;
        world_stage(&s_w);
        tf_run(&s_w, 10.0);
        printf("  15 %% power, brakes %d: %.2f m in 10 s\n", b, way_now());
        if (b) CHECK(fabs(way_now()) < 0.2);
        else CHECK(way_now() > 20.0);
    }
}

TEST(wheel_part_id) { CHECK(P_WHEEL == 125 && P_LEGS_XL == 124); CHECK(PK_WHEEL == g_parts[P_WHEEL].kind); }
