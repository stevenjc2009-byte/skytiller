// test_starters.c - the built-in designs (GAME-2, 2026-12-03) really fly.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot.h"
#include "sim/bodies.h"
#include "sim/design_info.h"
#include "sim/starters.h"
#include "sim/terrain.h"

static float total_dv(const Craft *bp, float *dv, float *twr, int *n) {
    float sum = 0.0f;
    *n = craft_stage_stats(bp, 9.81f, dv, twr, 16);
    for (int s = 0; s < *n; s++) sum += dv[s];
    return sum;
}

TEST(starter_designs_build) {
    static Craft bp;
    char msg[48];
    for (int k = 0; k < STARTER_COUNT; k++) {
        float dv[16], twr[16];
        int n;
        CHECK_MSG(starter_build(k, &bp), "design %d", k);
        msg[0] = 0;
        CHECK_MSG(blueprint_validate(&bp, msg, (int)sizeof msg), "%s: %s", starter_name(k), msg);
        float sum = total_dv(&bp, dv, twr, &n);
        printf("  %s: %d parts, %.0f m/s, lift-off TWR %.2f, leg gap %.2f\n", bp.name, bp.nparts,
               (double)sum, (double)twr[0], (double)design_leg_gap(&bp));
        CHECK_MSG(strcmp(bp.name, starter_name(k)) == 0, "%s", bp.name);
        if (k >= 1) CHECK_MSG(sum > 3000.0f, "%s: %.0f m/s", bp.name, (double)sum);
        CHECK(design_leg_gap(&bp) == 0.0f);
        CHECK_MSG(twr[0] > 1.2f && twr[0] < 3.0f, "%s twr %.2f", starter_name(k), (double)twr[0]);
        CHECK(bp.parts[0].parent < 0 && craft_seats(&bp) > 0);
    }
    CHECK(!starter_build(-1, &bp) && !starter_build(STARTER_COUNT, &bp));
}


static Craft *act(World *w) { return &w->crafts[w->active]; }

static int crew_alive(World *w) { return act(w)->alive && !act(w)->destroyedFlag && craft_seats(act(w)) > 0; }

static double height(World *w) {
    return v2d_len(tf_rel_pos(w, w->active)) - g_bodies[act(w)->soi].radius;
}

static void point(World *w, Vec2d d) { tf_steer(act(w), atan2(-d.x, d.y)); }   // nose along d

static int has_kind(const Craft *c, int kind) {
    for (int i = 0; i < c->nparts; i++)
        if ((int)g_parts[c->parts[i].def].kind == kind) return 1;
    return 0;
}

static void step(World *w) {
    world_step(w, TF_DT);
    w->nevents = 0;
}

// Drops everything below the pod, falls shield first, then lands under the parachute.
// Returns the speed (m/s) when it touched down; -1 = the pod was lost or never came down.
static double come_home(World *w, double maxTime) {
    double end = w->time + maxTime, last = 0.0;
    int rest = 0, chute = 0;
    act(w)->throttle = 0.0f;
    for (int g = 0; g < 8 && has_kind(act(w), PK_DECOUPLER); g++) {
        world_stage(w);
        tf_run(w, 0.5);
    }
    while (w->time < end) {
        Vec2d v = tf_rel_vel(w, w->active);
        if (!crew_alive(w)) return -1.0;
        if (!chute && height(w) < 6000.0 && v2d_dot(v, tf_rel_pos(w, w->active)) < 0.0) {
            world_stage(w);
            chute = 1;
        }
        if (!act(w)->grounded) last = v2d_len(v);
        if (v2d_len(v) > 200.0) point(w, v2d_scale(v, -1.0));
        else act(w)->rotInput = 0.0f;
        step(w);
        rest = act(w)->grounded ? rest + 1 : 0;
        if (rest > 300) return last;
    }
    return -1.0;
}

// Straight up, every drop burnt: well over the top of the air, and the pilot lives.
TEST(starter_hopper_reaches_space) {
    static World w;
    static Craft bp;
    double top = 0.0;
    CHECK(starter_build(0, &bp));
    tf_spawn(&w, &bp);
    act(&w)->throttle = 1.0f;
    world_stage(&w);
    for (int i = 0; i < 60 * 1200; i++) {
        Vec2d r = tf_rel_pos(&w, w.active);
        if (!crew_alive(&w)) break;
        point(&w, r);
        if (height(&w) > top) top = height(&w);
        else if (i > 600 && v2d_dot(tf_rel_vel(&w, w.active), r) < 0.0) break;
        step(&w);
    }
    double air = g_bodies[BODY_EARTH].atmoHeight;
    CHECK_MSG(top > air * 1.5, "top %.0f m", top);
    double hit = come_home(&w, 3000.0);
    printf("  hopper: top %.1f km (the air ends at %.0f km), down at %.1f m/s\n", top / 1000.0, air / 1000.0, hit);
    CHECK_MSG(hit >= 0.0 && hit < 10.0, "touchdown %.1f m/s", hit);
    CHECK(crew_alive(&w));
}

// Up to orbit, enough left to come back, through the air and down.
TEST(starter_orbiter_orbits_and_returns) {
    static World w;
    static Craft bp;
    float dv[16], twr[16];
    int n;
    CHECK(starter_build(1, &bp));
    tf_spawn(&w, &bp);
    double pe = tf_ascend(&w, 40000.0, 1500.0);
    CHECK_MSG(pe > g_bodies[BODY_EARTH].atmoHeight + 5000.0, "periapsis %.0f m", pe);
    float left = total_dv(act(&w), dv, twr, &n);
    printf("  orbiter: periapsis %.1f km, %.0f m/s left\n", pe / 1000.0, (double)left);
    CHECK_MSG(left > 300.0f, "%.0f m/s left", (double)left);
    for (int i = 0; i < 60 * 300 && crew_alive(&w); i++) {   // brake until the path dips into the air
        Vec2d v = tf_rel_vel(&w, w.active);
        point(&w, v2d_scale(v, -1.0));
        act(&w)->throttle = i > 1200 ? 1.0f : 0.0f;
        if (act(&w)->orbit.rp - g_bodies[BODY_EARTH].radius < 8000.0) break;
        step(&w);
    }
    double hit = come_home(&w, 4000.0);
    printf("  orbiter: down at %.1f m/s\n", hit);
    CHECK_MSG(hit >= 0.0 && hit < 10.0, "touchdown %.1f m/s", hit);
    CHECK(crew_alive(&w));
}

// Flies itself (autopilot) to `target`. 1 = in orbit there.
static int fly_to(World *w, int target, double maxSim) {
    static Autopilot ap;
    ApControl k;
    double end = w->time + maxSim;
    if (!ap_start(&ap, w, target)) return 0;
    for (int f = 0; f < 600000 && w->time < end; f++) {
        ap_update(&ap, w, TF_DT, &k);
        ap_apply(w, &k);
        step(w);
        if (k.done || k.failed) break;
    }
    if (!k.done) printf("  autopilot: %s\n", k.status);
    return k.done && !k.failed && act(w)->soi == target;
}

// Brakes out of a low orbit and sets the craft down on its legs. Returns the touchdown speed, -1 = lost.
static double set_down(World *w) {
    double g = g_bodies[act(w)->soi].gm, last = 0.0, hit = -1.0;
    int rest = 0;
    for (int f = 0; f < 60 * 2400; f++) {
        Craft *c = act(w);
        Vec2d r = tf_rel_pos(w, w->active), v = tf_rel_vel(w, w->active), up = v2d_norm(r);
        double R = v2d_len(r), gl = g / (R * R), vr = v2d_dot(v, up);
        Vec2d side = v2d_sub(v, v2d_scale(up, vr));
        double h = R - g_bodies[c->soi].radius - terrain_height(c->soi, atan2(r.y, r.x)) - 4.0;
        float acc = 0.0f;
        for (int i = 0; i < c->nparts; i++)
            if (g_parts[c->parts[i].def].kind == PK_ENGINE && (c->parts[i].state & PS_ACTIVE))
                acc += g_parts[c->parts[i].def].thrust;
        acc /= (float)c->mass;
        if (!crew_alive(w)) return -1.0;
        if (c->grounded) {
            c->throttle = 0.0f;
            c->rotInput = 0.0f;
            if (hit < 0.0) hit = last;   // the first touch: later ones are only the bounce
            if (++rest > 600) return hit;
        } else {
            double spare = (double)acc - gl, want;
            rest = 0;
            last = v2d_len(v);
            if (spare < 0.1) return -1.0;
            want = h > 4.0 ? -sqrt(0.5 * spare * (h - 4.0)) - 0.8 : -0.8;   // wanted climb rate (down)
            if (want < -60.0) want = -60.0;
            Vec2d a = v2d_add(v2d_scale(up, gl + 1.5 * (want - vr)), v2d_scale(side, -0.6));
            if (v2d_dot(a, up) < 0.2 * gl && v2d_len(side) < 2.0) a = v2d_scale(up, 0.2 * gl);
            point(w, h < 8.0 ? up : a);
            double off = cos(wrap_angle(atan2(-a.x, a.y) - c->rot));
            double t = v2d_len(a) / (double)acc;
            c->throttle = off < 0.9 && h > 8.0 ? 0.0f : (float)(t > 1.0 ? 1.0 : t);
        }
        step(w);
    }
    return -1.0;
}

// How far the ground 4 m either side of the craft lies off level (rise over run, the worse side).
static double ground_grade(const World *w) {
    Vec2d r = tf_rel_pos((World *)w, w->active);
    int soi = w->crafts[w->active].soi;
    double a = atan2(r.y, r.x), da = 4.0 / g_bodies[soi].radius, h = terrain_height(soi, a);
    double l = fabs(terrain_height(soi, a - da) - h), g = fabs(terrain_height(soi, a + da) - h);
    return (l > g ? l : g) / 4.0;
}

// Pad to the Moon, down on the legs at many places, up into Moon orbit again. The test pilot comes
// down blind, so only landings on gentle ground must stay upright.
TEST(starter_lander_flies_the_moon) {
    static World w, orbit, down;
    static Craft bp;
    float dv[16], twr[16], left;
    int n, legs = 0, gentle = 0, upright = 0;
    CHECK(starter_build(2, &bp));
    tf_spawn(&w, &bp);
    CHECK(fly_to(&w, BODY_MOON, 3.0e6));
    printf("  lander: Moon orbit %.0f km up, %.0f m/s left\n", height(&w) / 1000.0,
           (double)total_dv(act(&w), dv, twr, &n));
    // down to the lander itself: its own engine lit, its legs out
    for (int g = 0; g < 8; g++) {
        legs = 0;
        for (int i = 0; i < act(&w)->nparts; i++)
            if (g_parts[act(&w)->parts[i].def].kind == PK_LEGS && (act(&w)->parts[i].state & PS_ACTIVE)) legs++;
        if (legs == 2) break;
        world_stage(&w);
        tf_run(&w, 2.0);
    }
    CHECK_MSG(legs == 2 && tf_find(act(&w), P_ENG_WREN) >= 0, "%d legs out", legs);
    CHECK(tf_find(act(&w), P_ENG_LUMEN) < 0);
    int before = act(&w)->nparts;
    orbit = w;
    for (int k = 0; k < 12; k++) {
        w = orbit;
        tf_run(&w, 150.0 * k);
        double hit = set_down(&w);
        if (hit < 0.0) continue;   // a mountain side
        double grade = ground_grade(&w);
        Vec2d up = v2d_norm(tf_rel_pos(&w, w.active));
        double lean = fabs(wrap_angle(act(&w)->rot - (atan2(up.y, up.x) - SKY_PI * 0.5)));
        left = total_dv(act(&w), dv, twr, &n);
        printf("  lander: touchdown %.1f m/s, ground %.2f, leaning %.2f rad, %.0f m/s left\n", hit, grade, lean, (double)left);
        if (grade > 0.10) continue;
        gentle++;
        if (hit < 5.0 && crew_alive(&w) && act(&w)->nparts == before && lean < 0.35 && left > 650.0f) {
            upright++;
            down = w;
        }
    }
    CHECK_MSG(gentle >= 4 && upright == gentle, "%d of %d gentle landings upright", upright, gentle);
    if (!upright) return;
    w = down;
    // It lifts off again on the autopilot. That then stops for want of the fuel to brake into an Earth
    // orbit (a returning pod lets the air do that), so what counts is the orbit and the fuel it has.
    fly_to(&w, BODY_EARTH, 3.0e6);
    left = total_dv(act(&w), dv, twr, &n);
    double pe = act(&w)->orbit.rp - g_bodies[BODY_MOON].radius;
    printf("  lander: back in Moon orbit, periapsis %.1f km, %.0f m/s left\n", pe / 1000.0, (double)left);
    CHECK(act(&w)->soi == BODY_MOON && act(&w)->orbit.e < 1.0 && pe > 2000.0);
    CHECK_MSG(left > 250.0f && crew_alive(&w), "%.0f m/s left for the way home", (double)left);
}
