// test_rover.c - NEW-7: rover motor wheels drive along the ground on charge, both ways, stop with
// the brakes, do nothing without charge, and keep a buggy upright on the Moon and on Earth.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/drive.h"
#include "sim/goals.h"
#include "sim/resources.h"
#include "sim/simint.h"
#include "sim/terrain.h"
#include "sim/wheel.h"
#include "../source/game/worldsave_fmt.h"

static World s_w;
static Craft s_bp;
static int s_ci;
static Craft *cr(void) { return &s_w.crafts[s_ci]; }

// A moon buggy: Acorn Pod, Battery Size 1 and a long tank lying on two wheels (of kind `wheel`) on
// the tank's right side, one in front of and one behind the centre of mass. It spawns lying on them.
static void buggy(Craft *bp, int wheel) {
    int pod, bat, tank;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    bat = blueprint_attach(bp, P_BATT_1, pod, ATT_BOTTOM, 0.0f, 0);
    tank = blueprint_attach(bp, P_TANK_1x4, bat, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, wheel, tank, ATT_SIDE_R, 2.0f, 0);
    blueprint_attach(bp, wheel, tank, ATT_SIDE_R, -0.3f, 0);
    blueprint_autostage(bp);
}

// The way gone along the ground (m), + = to the right of up (clockwise round the body).
static double way(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci);
    return -atan2(r.y, r.x) * v2d_len(r);
}
static double speed(void) { return v2d_len(tf_rel_vel(&s_w, s_ci)); }
static void brakes(int on) {
    int i;
    for (i = 0; i < cr()->nparts; i++)
        if (g_parts[cr()->parts[i].def].kind == PK_WHEEL)
            cr()->parts[i].state = (uint8_t)(on ? cr()->parts[i].state | PS_DEPLOYED : cr()->parts[i].state & ~PS_DEPLOYED);
}
static double charge(void) {
    double e = 0.0;
    int i;
    for (i = 0; i < cr()->nparts; i++)
        if (part_content(cr()->parts[i].def) == PC_EC) e += (double)cr()->parts[i].fuel;
    return e;
}
// How far the buggy leans from lying on its wheels (rad): 0 = wheels straight down.
static double lean(void) {
    Vec2d r = tf_rel_pos(&s_w, s_ci);
    return fabs(wrap_angle(cr()->rot - atan2(r.y, r.x) + SKY_PI));   // standing up: rot = up angle - 90 deg
}
// How deep the lowest tyre is in the ground (m, below 0 = above it).
static double sink(void) {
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
// Drive for sec seconds with the stick at d (as flight.c sets it each frame while on the ground).
// Keeps the deepest tyre sink and the biggest lean seen on any frame.
static double s_sink, s_lean;
static void drive(float d, double sec) {
    int i, n = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < n; i++) {
        cr()->driveInput = drive_on_ground(cr()) ? d : 0.0f;
        tf_run(&s_w, TF_DT);
        if (sink() > s_sink) s_sink = sink();
        if (lean() > s_lean) s_lean = lean();
    }
    cr()->driveInput = 0.0f;
}
static int spawn(int wheel) {
    buggy(&s_bp, wheel);
    s_ci = tf_spawn(&s_w, &s_bp);
    cr()->sas = 0;
    tf_run(&s_w, 2.0);
    return s_ci;
}

TEST(rover_spawns_lying_on_its_wheels) {
    spawn(P_ROVER_WHEEL);
    printf("  buggy %.0f kg, com %.2f %.2f, hubs %.2f %.2f / %.2f %.2f\n", (double)cr()->mass, (double)cr()->com.x,
           (double)cr()->com.y, (double)wheel_hub(&cr()->parts[3]).x, (double)wheel_hub(&cr()->parts[3]).y,
           (double)wheel_hub(&cr()->parts[4]).x, (double)wheel_hub(&cr()->parts[4]).y);
    CHECK(cr()->nparts == 5 && cr()->grounded);
    CHECK_MSG(lean() < 0.05, "lean %.3f", lean());
    CHECK(drive_on_ground(cr()) && drive_has_motor(cr()));
}

// Full stick right, then left: it goes that way, faster than a walk, not past its top speed.
TEST(rover_drives_both_ways) {
    int k;
    for (k = 0; k < 2; k++) {
        float d = k ? -1.0f : 1.0f;
        double w0, e0, gone;
        spawn(P_ROVER_WHEEL);
        w0 = way();
        e0 = charge();
        drive(d, 10.0);
        gone = (way() - w0) * (double)d;
        printf("  drive %+.0f for 10 s: %.1f m that way, %.2f m/s, %.1f EC used\n", k ? -1.0 : 1.0, gone, speed(), e0 - charge());
        CHECK(gone > 40.0 && gone < 85.0);
        CHECK(speed() > 5.0 && speed() < DRIVE_VTOP + 0.5);
        CHECK(e0 - charge() > 5.0);           // 2 wheels x 0.4 EC/s x 10 s = 8 EC
        CHECK(cr()->nparts == 5 && lean() < 0.1);
    }
}

// Brakes beat the motor: on from rest it does not move; on at speed it stops.
TEST(rover_brakes_stop_it) {
    double w0;
    spawn(P_ROVER_WHEEL);
    brakes(1);
    w0 = way();
    drive(1.0f, 5.0);
    printf("  brakes on, full drive 5 s: %.3f m\n", way() - w0);
    CHECK(fabs(way() - w0) < 0.1);
    brakes(0);
    drive(1.0f, 5.0);
    CHECK(speed() > 4.0);
    brakes(1);
    drive(1.0f, 4.0);
    w0 = way();
    drive(1.0f, 2.0);
    printf("  brakes on at speed: %.2f m/s after 4 s, %.3f m in the next 2 s\n", speed(), way() - w0);
    CHECK(speed() < 0.05 && fabs(way() - w0) < 0.05);
    cr()->driveNow = 1.0f;   // the motor itself: no push with its brakes on, a push to the right with them off
    CHECK(drive_push(cr(), &cr()->parts[3], 0.0) == 0.0);
    brakes(0);
    CHECK(drive_push(cr(), &cr()->parts[3], 0.0) > 0.0);
}

// No charge, no drive. Plain wheels (no motor) do not drive either; the stick then turns the craft.
TEST(rover_needs_charge_and_motor) {
    double w0;
    int i;
    spawn(P_ROVER_WHEEL);
    for (i = 0; i < cr()->nparts; i++)
        if (part_content(cr()->parts[i].def) == PC_EC) cr()->parts[i].fuel = 0.0f;
    w0 = way();
    drive(1.0f, 5.0);
    printf("  no charge, full drive 5 s: %.3f m\n", way() - w0);
    CHECK(fabs(way() - w0) < 0.1 && cr()->driveNow == 0.0f);
    spawn(P_WHEEL);
    CHECK(!drive_on_ground(cr()));
    w0 = way();
    cr()->driveInput = 1.0f;
    tf_run(&s_w, 5.0);
    CHECK(fabs(way() - w0) < 0.1);
}

// The first place from angle a on where the ground 60 m either way is no steeper than max_deg.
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

// Spawn a buggy and set it down lying on its wheels at angle ang of body, then let it settle.
static void place(int body, double ang) {
    double s;
    spawn(P_ROVER_WHEEL);
    terrain_height_slope(body, ang, &s);
    s = atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
    tf_place(&s_w, s_ci, body, ang, 2.2, 1, 0.0, 0.0);
    cr()->rot -= SKY_PI * 0.5 + s;
    tf_run(&s_w, 6.0);
}

// On the Moon (weak pull: the tyres press lightly) it still starts from rest and gets going.
TEST(rover_starts_from_rest_on_moon) {
    double ang = gentle(BODY_MOON, 0.3, 4.0), w0;
    CHECK(ang >= 0.0);
    place(BODY_MOON, ang);
    CHECK(speed() < 0.05);
    w0 = way();
    drive(1.0f, 8.0);
    printf("  Moon, from rest, full drive 8 s: %.1f m, %.2f m/s\n", way() - w0, speed());
    CHECK(way() - w0 > 8.0 && speed() > 2.0);
}

// Going faster than its top speed (say downhill) with the stick held that way, the motor holds it back.
TEST(rover_motor_holds_top_speed) {
    Vec2d r;
    double a;
    spawn(P_ROVER_WHEEL);
    r = tf_rel_pos(&s_w, s_ci);
    a = atan2(r.y, r.x);
    cr()->vel = v2d_add(cr()->vel, v2d(13.0 * sin(a), -13.0 * cos(a)));   // 13 m/s to the right
    drive(1.0f, 0.1);
    CHECK(speed() > 11.0);
    drive(1.0f, 4.0);
    printf("  13 m/s, full drive that way 4 s: %.2f m/s\n", speed());
    CHECK(speed() < DRIVE_VTOP + 0.5 && speed() > DRIVE_VTOP - 2.5);
}

// Drive right then left over many spots of the Moon and Earth (ground up to 15 deg steep): never on its
// back, nothing broken, never sunk into the ground. Settles first: placed lying on its wheels.
TEST(rover_stays_upright_on_moon_and_earth) {
    static const int bodies[2] = { BODY_MOON, BODY_EARTH };
    int b, k, n = 0, bad = 0;
    double worst = 0.0, deep = -1e9, far = 0.0;
    for (b = 0; b < 2; b++) {
        for (k = 0; k < 20; k++) {
            double ang = gentle(bodies[b], 0.3 + 0.31 * k, 15.0), w0;
            int t;
            if (ang < 0.0) continue;
            place(bodies[b], ang);
            s_sink = s_lean = -1e9;
            for (t = 0; t < 4; t++) {   // 8 s right, back left, right, left
                w0 = way();
                drive(t & 1 ? -1.0f : 1.0f, 8.0);
                if (fabs(way() - w0) > far) far = fabs(way() - w0);
            }
            if (!cr()->alive || cr()->nparts != 5 || s_lean > 1.2 || s_sink > 0.15) {
                bad++;
                printf("  %s %.2f rad: bad, parts %d, lean %.2f rad, tyre %.2f m deep\n", g_bodies[bodies[b]].name,
                       ang, cr()->nparts, s_lean, s_sink);
            }
            if (s_lean > worst) worst = s_lean;
            if (s_sink > deep) deep = s_sink;
            n++;
        }
    }
    printf("  %d spots driven: %d bad, worst lean %.2f rad, deepest tyre %.3f m, longest leg %.0f m\n", n, bad,
           worst, deep, far);
    CHECK(n >= 36 && bad == 0 && far > 30.0);
}

TEST(rover_part_id) { CHECK(P_ROVER_WHEEL == 126 && P_WHEEL == 125); CHECK(g_parts[P_ROVER_WHEEL].kind == PK_WHEEL); }

static int drive_goal(int body) { return (s_w.goals[body] >> GOAL_DRIVE) & 1; }

// NEW-8: 1 km driven on the Moon ticks its DRIVE goal, not before. Back and forth counts (the way
// driven, like a trip meter), on the same body.
TEST(rover_drive_goal_after_1_km_on_moon) {
    double ang = gentle(BODY_MOON, 0.3, 10.0), early = -1.0;
    int t;
    CHECK(ang >= 0.0);
    place(BODY_MOON, ang);
    s_w.goals[BODY_MOON] = 0;
    CHECK(cr()->driveM < 1.0f);
    for (t = 0; t < 80 && !drive_goal(BODY_MOON); t++) {
        drive(t & 1 ? -1.0f : 1.0f, 20.0);
        if (early < 0.0 && cr()->driveM > 900.0f) early = drive_goal(BODY_MOON);
    }
    printf("  Moon: DRIVE ticked after %.0f m, %d legs of 20 s\n", (double)cr()->driveM, t);
    CHECK(early == 0.0);
    CHECK(drive_goal(BODY_MOON) && !drive_goal(BODY_EARTH));
    CHECK(cr()->driveM >= 1000.0f && cr()->driveM < 1100.0f && cr()->driveBody == BODY_MOON);
}

// Rolling without driving does not count; driving on another body starts the count again.
TEST(rover_drive_goal_counts_only_driving_here) {
    Vec2d r;
    double a;
    spawn(P_ROVER_WHEEL);
    r = tf_rel_pos(&s_w, s_ci);
    a = atan2(r.y, r.x);
    cr()->vel = v2d_add(cr()->vel, v2d(6.0 * sin(a), -6.0 * cos(a)));   // rolling at 6 m/s, stick let go
    drive(0.0f, 5.0);
    CHECK(cr()->driveM == 0.0f);
    cr()->driveBody = BODY_MOON;   // 990 m driven on the Moon, now on Earth
    cr()->driveM = 990.0f;
    drive(1.0f, 3.0);
    printf("  on Earth after 990 m on the Moon: %.1f m counted\n", (double)cr()->driveM);
    CHECK(cr()->driveBody == BODY_EARTH && cr()->driveM > 1.0f && cr()->driveM < 50.0f);
    CHECK(!drive_goal(BODY_EARTH));
}

// The way driven so far and its body are kept in the world save (version 8 and later).
TEST(rover_drive_count_saved) {
    static World got;
    static Craft gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    spawn(P_ROVER_WHEEL);
    cr()->driveM = 640.5f;
    cr()->driveBody = BODY_MOON;
    n = wsfmt_encoded_size(&s_w, &s_bp);
    buf = (unsigned char *)malloc(n);
    CHECK(buf && wsfmt_encode(&s_w, &s_bp, "R", buf, n) == n && buf[4] == WSFMT_VERSION && WSFMT_VERSION >= WSFMT_V_DRIVE);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(got.crafts[s_ci].driveM == 640.5f && got.crafts[s_ci].driveBody == BODY_MOON);
    CHECK(got.crafts[s_ci].nparts == 5 && got.crafts[s_ci].parts[3].def == P_ROVER_WHEEL);
    free(buf);
}
