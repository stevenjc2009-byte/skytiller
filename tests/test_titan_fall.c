// test_titan_fall.c - a capsule that falls on Titan without a parachute breaks (ASK-A5);
// parachute landings there and pod landings on every other body are as before.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/aero_pod.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

static World s_w;
static const int PODS[] = {P_POD_THIMBLE, P_POD1, P_POD_DUET, P_POD3, P_POD_CITADEL};
#define NPODS ((int)(sizeof PODS / sizeof PODS[0]))

// Pod, shield, and (chute != 0) a parachute on top. -1 when they do not fit together.
static int capsule(int pod, int shield, int chute) {
    Craft bp;
    int p;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, pod);
    if (chute && blueprint_attach(&bp, P_CHUTE, p, ATT_TOP, 0.0f, 0) < 0) return -1;
    if (blueprint_attach(&bp, shield, p, ATT_BOTTOM, 0.0f, 0) < 0) return -1;
    blueprint_autostage(&bp);
    return tf_spawn(&s_w, &bp);
}

static int pod_alive(int ci) {
    const Craft *c = &s_w.crafts[ci];
    int i;
    for (i = 0; c->alive && i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_POD && !(c->parts[i].state & PS_DESTROYED)) return 1;
    return 0;
}

// How far the com is above the bottom of the craft (m).
static double foot(int ci) {
    const Craft *c = &s_w.crafts[ci];
    double low = 1e9;
    int i;
    for (i = 0; i < c->nparts; i++) {
        float cx, cy, w, h;
        part_rect(&c->parts[i], &cx, &cy, &w, &h);
        if ((double)(cy - 0.5f * h) < low) low = (double)(cy - 0.5f * h);
    }
    return (double)c->com.y - low;
}

// Let go with the bottom h m up at v m/s down; runs until it has lain on the ground for 3 s.
// arm: the parachute is armed from the start. Returns the speed of the last step in the air.
static double drop(int ci, int body, double h, double v, int arm, double secs) {
    double last = v, down = 0.0;
    int i, ch;
    tf_place(&s_w, ci, body, 0.4, foot(ci) + h, 1, -v, 0.0);
    ch = tf_find(&s_w.crafts[ci], P_CHUTE);
    if (arm && ch >= 0) s_w.crafts[ci].parts[ch].state |= PS_ARMED;
    for (i = 0; i < (int)(secs * 60.0) && down < 3.0; i++) {
        const Craft *c = &s_w.crafts[ci];
        if (!c->alive) break;
        if (!c->grounded) last = v2d_len(tf_rel_vel(&s_w, ci));
        else down += TF_DT;
        tf_run(&s_w, TF_DT);
        s_w.nevents = 0;
    }
    return last;
}

TEST(titan_fall_every_pod_and_shield) {
    int p, def, chute, tried = 0;
    for (p = 0; p < NPODS; p++)
        for (def = 0; def < P_COUNT; def++) {
            if (g_parts[def].kind != PK_HEATSHIELD) continue;
            for (chute = 0; chute < 2; chute++) {   // none, or packed and never armed
                int ci = capsule(PODS[p], def, chute);
                double hit;
                if (ci < 0) continue;
                tried++;
                hit = drop(ci, BODY_TITAN, 200.0, 12.0, 0, 600.0);
                CHECK_MSG(!pod_alive(ci), "%s + %s, chute packed %d: alive after %.1f m/s", g_parts[PODS[p]].name,
                          g_parts[def].name, chute, hit);
            }
        }
    CHECK(tried >= 40);
}

TEST(titan_fall_parachute_landing_is_safe) {
    int p, def, tried = 0;
    for (p = 0; p < NPODS; p++)
        for (def = 0; def < P_COUNT; def++) {
            int ci, n;
            double hit;
            if (g_parts[def].kind != PK_HEATSHIELD) continue;
            ci = capsule(PODS[p], def, 1);
            if (ci < 0) continue;
            tried++;
            n = s_w.crafts[ci].nparts;
            hit = drop(ci, BODY_TITAN, 600.0, 12.0, 1, 2000.0);
            CHECK_MSG(pod_alive(ci) && s_w.crafts[ci].nparts == n && hit < TITAN_FALL_V,
                      "%s + %s: parts %d of %d, hit %.2f m/s", g_parts[PODS[p]].name, g_parts[def].name,
                      s_w.crafts[ci].alive ? s_w.crafts[ci].nparts : 0, n, hit);
        }
    CHECK(tried >= 20);
}

// A gentle set-down without a parachute is fine on Titan; the same short fall of 4 m/s breaks the
// pod there and on no other body (their crash limits are as before).
TEST(titan_fall_only_titan_and_only_a_fall) {
    int body, ci, others = 0;
    ci = capsule(P_POD1, P_HEATSHIELD_1, 0);
    drop(ci, BODY_TITAN, 0.5, 1.0, 0, 30.0);
    CHECK_MSG(pod_alive(ci) && s_w.crafts[ci].grounded, "Titan, 1 m/s from 0.5 m: pod gone");
    ci = capsule(P_POD1, P_HEATSHIELD_1, 0);
    drop(ci, BODY_TITAN, 0.5, 4.0, 0, 30.0);
    CHECK_MSG(!pod_alive(ci), "Titan, 4 m/s: pod alive");
    ci = capsule(P_POD1, P_HEATSHIELD_1, 1);   // a parachute opened late: the usual crash limits
    drop(ci, BODY_TITAN, 0.5, 4.0, 1, 30.0);
    CHECK_MSG(pod_alive(ci), "Titan, 4 m/s with the parachute just out: pod gone");
    for (body = 0; body < BODY_COUNT; body++) {
        double slope;
        if (body == BODY_TITAN || !g_bodies[body].hasSurface || terrain_sea_at(body, 0.4)) continue;
        terrain_height_slope(body, 0.4, &slope);
        if (g_bodies[body].gm / (g_bodies[body].radius * g_bodies[body].radius) < 0.05) continue;
        ci = capsule(P_POD1, P_HEATSHIELD_1, 0);
        drop(ci, body, 0.5, 4.0, 0, 8.0);
        others++;
        CHECK_MSG(pod_alive(ci), "%s, 4 m/s: pod gone", g_bodies[body].name);
    }
    CHECK_MSG(others >= 6, "%d other bodies", others);
}
