// test_capsule.c - FLY-1: a lone capsule turns its shield into the wind with SAS off, from
// every start angle; every other craft's air forces are exactly what they were.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/aero.h"
#include "sim/aero_pod.h"
#include "sim/bodies.h"

static World s_w;

static const struct { int pod, shield; } k_caps[] = {
    { P_POD1, P_HEATSHIELD_2 }, { P_POD3, P_HEATSHIELD_2 }, { P_POD_THIMBLE, P_HEATSHIELD_1L },
    { P_POD_DUET, P_HEATSHIELD_2 }, { P_POD_CITADEL, P_HEATSHIELD_3 }, { P_POD1, P_HEATSHIELD_1 },
};
#define NCAPS ((int)(sizeof k_caps / sizeof k_caps[0]))

static void capsule(Craft *bp, int k, int chute) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, k_caps[k].pod);
    if (chute) blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    blueprint_attach(bp, k_caps[k].shield, pod, ATT_BOTTOM, 0.0f, 0);
}

// Angle between the shield side (craft -y) and the direction of flight (rad, 0 = shield first).
static double off_shield(int ci) {
    const Craft *c = &s_w.crafts[ci];
    Vec2d v = v2d_norm(tf_rel_vel(&s_w, ci)), s = v2d(sin(c->rot), -cos(c->rot));
    return fabs(atan2(v2d_cross(s, v), v2d_dot(s, v)));
}

TEST(capsule_turns_shield_first_from_any_angle) {
    int k, ch, a, bad = 0;
    double worstEnd = 0.0, worstT = 0.0;
    for (k = 0; k < NCAPS; k++)
        for (ch = 0; ch < 2; ch++)
            for (a = 0; a < 24; a++) {
                Craft bp;
                int ci, i;
                double t = -1.0, end = 0.0;
                capsule(&bp, k, ch);
                ci = tf_spawn(&s_w, &bp);
                tf_place(&s_w, ci, BODY_EARTH, 0.9, 14000.0, 1, -120.0, 900.0);   // a returning capsule
                s_w.crafts[ci].sas = 0;
                s_w.crafts[ci].rot = wrap_angle((double)a * SKY_PI / 12.0 + 0.003);
                for (i = 0; i < 25 * 60; i++) {
                    double o;
                    world_step(&s_w, TF_DT);
                    s_w.nevents = 0;
                    o = off_shield(ci);
                    if (o > 0.35) t = -1.0;
                    else if (t < 0.0) t = (double)i * TF_DT;
                    if (i > 20 * 60 && o > end) end = o;
                }
                if (t < 0.0) bad++;
                if (t > worstT) worstT = t;
                if (end > worstEnd) worstEnd = end;
                CHECK_MSG(t >= 0.0 && t < 15.0 && end < 0.2, "pod %d chute %d start %d deg: in at %.1f s, last 5 s up to %.2f rad off",
                          k_caps[k].pod, ch, a * 15, t, end);
            }
    printf("  %d capsules x 24 start angles: slowest settles in %.1f s, largest angle in the last 5 s %.3f rad, %d never\n",
           NCAPS * 2, worstT, worstEnd, bad);
}

// The whole pull is one way: at every angle except the two dead ends the torque brings the
// shield nearer to the wind.
TEST(capsule_torque_points_to_the_shield) {
    int k, a;
    for (k = 0; k < NCAPS; k++) {
        Craft bp, c;
        capsule(&bp, k, 1);
        blueprint_spawn(&bp, &c, 0.0, 0, 0);
        c.rot = 0.0;
        for (a = -175; a <= 175; a += 5) {
            AeroOut o;
            double th;
            if (a == 0) continue;
            // flying along angle a (deg) away from -y, CCW +: the craft must turn CCW to follow
            th = -0.5 * SKY_PI + (double)a * SKY_PI / 180.0;
            aero_compute(&c, v2d(400.0 * cos(th), 400.0 * sin(th)), 0.3, &o);
            CHECK_MSG(o.torque * (double)a > 0.0, "pod %d, %d deg: torque %.0f the wrong way", k_caps[k].pod, a, o.torque);
        }
    }
}

TEST(capsule_other_crafts_are_untouched) {
    Craft bp, c;
    double damp = 3.0;
    int pod, t;
    tf_ref2(&bp);
    CHECK(aero_pod_shield(&bp) < 0);
    CHECK(aero_pod_torque(&bp, 1.0, 0.0, 5000.0, 0.5, 100.0, &damp) == 0.0 && damp == 3.0);
    blueprint_clear(&bp);                          // a pod alone: no shield to turn
    blueprint_place_root(&bp, P_POD1);
    CHECK(aero_pod_shield(&bp) < 0);
    blueprint_clear(&bp);                          // a probe with a shield is no capsule
    pod = blueprint_place_root(&bp, P_PROBE);
    blueprint_attach(&bp, P_HEATSHIELD_1, pod, ATT_BOTTOM, 0.0f, 0);
    CHECK(aero_pod_shield(&bp) < 0);
    capsule(&bp, 0, 1);                            // the capsule itself: yes
    CHECK(aero_pod_shield(&bp) >= 0);
    c = bp;                                        // plus a tank: no
    t = blueprint_attach(&c, P_TANK_2x2, tf_find(&c, P_HEATSHIELD_2), ATT_BOTTOM, 0.0f, 0);
    CHECK(t >= 0 && aero_pod_shield(&c) < 0);
    c = bp;                                        // plus fins: no
    t = blueprint_attach(&c, P_FIN, 0, ATT_SIDE_R, 0.0f, 1);
    if (t >= 0) CHECK(aero_pod_shield(&c) < 0);
    c = bp;                                        // shield lost: no
    c.parts[tf_find(&c, P_HEATSHIELD_2)].state |= PS_DESTROYED;
    CHECK(aero_pod_shield(&c) < 0);
}
