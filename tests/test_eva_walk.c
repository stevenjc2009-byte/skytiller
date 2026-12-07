// test_eva_walk.c - an astronaut on the ground walks at a person's walking pace, one speed
// (2026-12-06: "moves far too fast"; it was 2.0 m/s, a brisk jog). Owner lane-e.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/eva.h"
#include "sim/simint.h"
#include "render/astro_geom.h"   // the leg phase, read from his real position (defined via test_eva_pose.c)

// Ground distance walked in `sec` s of steady walking (after one second to settle) on body b.
static double steady_walk(int body, double dir, double *speedMax) {
    static World w;
    Craft bp;
    int rocket, astro, i;
    double R = g_bodies[body].radius, a0, a1, v, vmax = 0.0;
    Vec2d r;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    if (body != BODY_EARTH) tf_place(&w, rocket, body, 0.7, 1.0, 1, 0.0, 0.0);
    tf_run(&w, 3.0);
    astro = world_eva(&w);
    if (astro < 0) return -1.0;
    tf_run(&w, 2.0);
    if (!w.crafts[astro].grounded) return -2.0;
    if (dir < 0.0) {   // he steps out beside the pod: go the other way first, then come back
        w.crafts[astro].evaWalkDir = 1;
        tf_run(&w, 6.0);
    }
    w.crafts[astro].evaWalkDir = (int)dir;
    tf_run(&w, 1.0);
    r = tf_rel_pos(&w, astro);
    a0 = atan2(r.y, r.x);
    for (i = 0; i < 180; i++) {   // 3 s
        world_step(&w, TF_DT);
        w.nevents = 0;
        v = fabs(v2d_dot(tf_rel_vel(&w, astro), v2d(-sin(a0), cos(a0))));
        if (v > vmax) vmax = v;
    }
    r = tf_rel_pos(&w, astro);
    a1 = atan2(r.y, r.x);
    if (speedMax) *speedMax = vmax;
    return fabs(a1 - a0) * R / 3.0;
}

// Walk right for 3 s (after settling) and log what the renderer reads each step: `grounded` (the
// walk cycle needs it all the time or he flickers to the floating pose), the altitude, the leg phase
// from his real position (must run forward when he walks forward), his speed along his own +x.
typedef struct { int steps, ungrounded; double minAlt, maxAlt, phase, vx, vxMin; } WalkLog;

static int walk_log(int body, WalkLog *o) {
    static World w;
    Craft bp;
    int rocket, astro, i;
    double ph0, ph, d, unwrapped = 0.0;
    Vec2d r;
    o->steps = o->ungrounded = 0; o->minAlt = 1e9; o->maxAlt = -1e9; o->vxMin = 1e9;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    if (body != BODY_EARTH) tf_place(&w, rocket, body, 0.7, 1.0, 1, 0.0, 0.0);
    tf_run(&w, 3.0);
    astro = world_eva(&w);
    if (astro < 0) return 0;
    tf_run(&w, 6.0);   // down on the ground (the Moon hops a while)
    w.crafts[astro].evaWalkDir = 1;
    tf_run(&w, 1.0);
    r = tf_rel_pos(&w, astro);
    ph0 = astro_phase(atan2(r.y, r.x), v2d_len(r));
    for (i = 0; i < 180; i++) {
        const Craft *a;
        world_step(&w, TF_DT);
        w.nevents = 0;
        a = &w.crafts[astro];
        o->steps++;
        if (!a->grounded) o->ungrounded++;
        r = tf_rel_pos(&w, astro);
        ph = astro_phase(atan2(r.y, r.x), v2d_len(r));
        d = ph - ph0;
        if (d < -SKY_PI) d += 2.0 * SKY_PI;
        if (d > SKY_PI) d -= 2.0 * SKY_PI;
        unwrapped += d;
        ph0 = ph;
        {
            double al = v2d_len(r) - g_bodies[body].radius - terrain_surface(body, atan2(r.y, r.x));
            double vx = v2d_dot(tf_rel_vel(&w, astro), v2d(cos(a->rot), sin(a->rot)));
            if (al < o->minAlt) o->minAlt = al;
            if (al > o->maxAlt) o->maxAlt = al;
            o->vx = vx;
            if (vx < o->vxMin) o->vxMin = vx;
        }
    }
    o->phase = unwrapped;
    return 1;
}

TEST(eva_walk_stays_grounded_so_the_cycle_never_flickers) {
    WalkLog l;
    static const int bodies[2] = { BODY_EARTH, BODY_MOON };
    int k, body;
    for (k = 0; k < 2; k++) {
        body = bodies[k];
        CHECK(walk_log(body, &l));
        printf("  EVA walk (%s): %d of %d steps not grounded, altitude %.2f..%.2f m\n", body == BODY_EARTH ? "Earth" : "Moon",
               l.ungrounded, l.steps, l.minAlt, l.maxAlt);
        CHECK_MSG(l.ungrounded == 0, "body %d: %d steps not grounded while walking", body, l.ungrounded);
        CHECK_MSG(l.maxAlt - l.minAlt < 0.3, "body %d: altitude moves %.2f m while walking", body, l.maxAlt - l.minAlt);
    }
}

// The right way round: walking forward (+x) runs the leg phase forward, by one cycle per stride.
TEST(eva_walk_phase_runs_forward_with_his_position) {
    WalkLog l;
    double want = 2.0 * SKY_PI * (double)EVA_WALK_V * 3.0 / (double)ASTRO_STRIDE;
    CHECK(walk_log(BODY_EARTH, &l));
    printf("  EVA walk: speed along +x %.2f m/s, leg phase advanced %.2f rad in 3 s (want about %.2f)\n", l.vx, l.phase, want);
    CHECK_MSG(l.vxMin > 1.0, "moves along his +x at only %.2f m/s", l.vxMin);
    CHECK_MSG(l.phase > 0.9 * want && l.phase < 1.1 * want, "phase advanced %.2f rad, want %.2f", l.phase, want);
}

TEST(eva_walk_speed_is_a_walking_pace) {
    double vmax = 0.0, v = steady_walk(BODY_EARTH, 1.0, &vmax);
    printf("  EVA walk on Earth: %.3f m/s steady (peak %.3f), constant %.2f\n", v, vmax, (double)EVA_WALK_V);
    CHECK_MSG(v > 1.2 && v < 1.6, "walks at %.3f m/s", v);   // a person walks about 1.4 m/s
    CHECK_MSG(vmax < 1.6, "peak %.3f m/s", vmax);
    CHECK(EVA_WALK_V > 1.2 && EVA_WALK_V < 1.6);
}

TEST(eva_walk_speed_same_both_ways_and_on_the_moon) {
    double l = steady_walk(BODY_EARTH, -1.0, NULL), m = steady_walk(BODY_MOON, 1.0, NULL);
    printf("  EVA walk left %.3f m/s, Moon %.3f m/s\n", l, m);
    CHECK_MSG(l > 1.2 && l < 1.6, "walking left %.3f m/s", l);
    CHECK_MSG(m > 1.2 && m < 1.6, "Moon %.3f m/s", m);
}
