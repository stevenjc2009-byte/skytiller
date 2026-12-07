// test_slope.c - a legged lander holds still on gentle slopes (static friction) and still
// slides down a slope steeper than the friction angle.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"

// Slope angle (deg) of the ground at ang.
static double slope_deg(int body, double ang) {
    double s;
    terrain_height_slope(body, ang, &s);
    return atan(fabs(s) / (g_bodies[body].radius + terrain_height(body, ang))) * 180.0 / SKY_PI;
}

// First angle (searching from `from`) where the ground slope stays within lo..hi deg over
// +-6 m, so the whole lander stands on the same slope, on dry land (Earth's sea, FEAT-7).
// -1 if none.
static double find_slope(int body, double lo, double hi, double from) {
    double R = g_bodies[body].radius, step = 1.0 / R, a;
    for (a = from; a < from + 6.0; a += step) {
        int k, ok = 1;
        for (k = -6; k <= 6 && ok; k += 2) {
            double d = slope_deg(body, a + k * step);
            ok = d >= lo && d <= hi && !terrain_sea_at(body, a + k * step);
        }
        if (ok) return a;
    }
    return -1.0;
}

// With fixed-length legs (0.4.0) the lander itself only stands to ~14 deg (the autopilot refuses
// ground over 11.3 deg). The friction-cone checks 30-60 deg are about the rest hold in physics.c,
// not about the legs, so they use a legless pod + tank block that sits flat on the slope.
static int s_block;
static void slope_lander(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    if (s_block) {
        blueprint_attach(bp, P_TANK_3x2, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_autostage(bp);
        return;
    }
    t = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, tf_find(bp, P_TANK_2x2), ATT_SIDE_R, 0.0f, 1);
    blueprint_autostage(bp);
}

// Drops the lander (legs out, tilted to the slope) onto the ground at ang, lets it
// settle `settle` s (with `stop`: until it has touched down for 10 steps, then stops it
// dead), then measures. Returns the drift along
// the ground (m) over the next `hold` s; *landed = an EV_LANDED event was seen, *rest =
// final restFrames. s_landT = seconds from the drop to the first EV_LANDED (-1 = none),
// s_endSpeed = speed over the ground at the end.
static double s_landT, s_endSpeed;
static double slope_drift(int body, double ang, double settle, int stop, double hold,
                          int *landed, int *rest, int *alive) {
    static World w;
    Craft bp;
    int ci, j, i, down = 0;
    double s;
    Vec2d r0, r1;
    slope_lander(&bp);
    ci = tf_spawn(&w, &bp);
    terrain_height_slope(body, ang, &s);
    s /= g_bodies[body].radius + terrain_height(body, ang);
    tf_place(&w, ci, body, ang, 2.6 + 6.0 * fabs(s), 1, -0.5, 0.0);   // clear of the uphill side
    w.crafts[ci].rot -= atan(s);
    for (j = 0; j < w.crafts[ci].nparts; j++)
        if (g_parts[w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            w.crafts[ci].parts[j].state |= PS_ACTIVE;
            w.crafts[ci].parts[j].anim = 1.0f;
        }
    *landed = 0;
    s_landT = -1.0;
    for (i = 0; i < (int)(settle / TF_DT); i++) {
        world_step(&w, TF_DT);
        *landed |= tf_events(&w, EV_LANDED, 1) > 0;
        if (*landed && s_landT < 0.0) s_landT = (i + 1) * TF_DT;
        down = w.crafts[ci].grounded ? down + 1 : 0;
        if (stop && down >= 10) break;
    }
    if (stop) {
        w.crafts[ci].vel = body_vel(body, w.time);
        w.crafts[ci].angv = 0.0;
        CHECK(w.crafts[ci].grounded);
    }
    r0 = tf_rel_pos(&w, ci);
    for (i = 0; i < (int)(hold / TF_DT); i++) {
        world_step(&w, TF_DT);
        *landed |= tf_events(&w, EV_LANDED, 1) > 0;
        if (*landed && s_landT < 0.0) s_landT = settle + (i + 1) * TF_DT;
    }
    r1 = tf_rel_pos(&w, ci);
    s_endSpeed = v2d_len(tf_rel_vel(&w, ci));
    *rest = w.crafts[ci].restFrames;
    *alive = w.crafts[ci].alive;
    return v2d_len(v2d_sub(r1, r0));
}

// Earth slopes of ~3 and ~10 deg: the lander comes to rest (EV_LANDED) and does not creep.
// Before static friction: ~0.06 m/s at 2.9 deg and ~0.3 m/s at 10 deg, restFrames 0.
TEST(slope_lander_holds_on_gentle_slopes) {
    s_block = 0;
    static const double target[2] = { 3.0, 10.0 };
    int k;
    for (k = 0; k < 2; k++) {
        double ang = find_slope(BODY_EARTH, target[k] - 0.8, target[k] + 0.8, 0.2), d;
        int landed, rest, alive;
        CHECK_MSG(ang >= 0.0, "no %.0f deg slope found", target[k]);
        if (ang < 0.0) continue;
        d = slope_drift(BODY_EARTH, ang, 10.0, 0, 30.0, &landed, &rest, &alive);
        printf("  Earth %.1f deg slope (ang %.5f): drift %.4f m in 30 s, LANDED %d, restFrames %d\n",
               slope_deg(BODY_EARTH, ang), ang, d, landed, rest);
        CHECK(alive);
        CHECK_MSG(d < 0.05, "%.0f deg: drift %.4f m in 30 s", target[k], d);
        CHECK_MSG(landed, "%.0f deg: no EV_LANDED", target[k]);
        CHECK_MSG(rest >= 30, "%.0f deg: restFrames %d", target[k], rest);
    }
}

// A Moon crater wall steeper than the friction angle (atan 0.8 = 38.7 deg): a lander
// stopped dead on it is not held there, it slides off again.
TEST(slope_lander_slides_on_steep_slope) {
    s_block = 0;
    double ang = find_slope(BODY_MOON, 44.0, 60.0, 0.0), d;
    int landed, rest, alive;
    CHECK_MSG(ang >= 0.0, "no steep Moon slope found");
    if (ang < 0.0) return;
    d = slope_drift(BODY_MOON, ang, 5.0, 1, 5.0, &landed, &rest, &alive);
    printf("  Moon %.1f deg slope (ang %.5f): moved %.2f m in 5 s, LANDED %d, restFrames %d\n",
           slope_deg(BODY_MOON, ang), ang, d, landed, rest);
    CHECK_MSG(d > 1.0, "steep slope: moved only %.3f m in 5 s", d);
    CHECK(!landed);
}

// First angle on `body` whose slope stays within deg +- 0.6 over the lander's width.
static double slope_at(int body, double deg) {
    double R = g_bodies[body].radius, step = 1.0 / R, a;
    for (a = 0.0; a < 6.3; a += step) {
        int k, ok = 1;
        for (k = -6; k <= 6 && ok; k += 2) {
            double d = slope_deg(body, a + k * step);
            ok = d >= deg - 0.6 && d <= deg + 0.6;
        }
        if (ok) return a;
    }
    return -1.0;
}

// Moon slopes of 30, 33, 35 and 38 deg are inside the friction cone (atan 0.8 = 38.7 deg):
// the lander settles, fires EV_LANDED within 25 s of the drop and then does not move. (At
// 38.5 deg the touchdown slide decelerates at only ~0.05 m/s^2, so it rests at ~16 s.)
// Before the fix the rest hold only worked below 30 deg (sin < 0.5): at 30-36 deg it crept
// 1.3-1.7 m per 30 s forever (restFrames 0, no EV_LANDED).
TEST(slope_lander_rests_inside_friction_cone) {
    s_block = 1;
    static const double deg[4] = { 30.0, 33.0, 35.0, 38.0 };
    int k;
    for (k = 0; k < 4; k++) {
        double ang = slope_at(BODY_MOON, deg[k]), d;
        int landed, rest, alive;
        CHECK_MSG(ang >= 0.0, "no %.0f deg Moon slope found", deg[k]);
        if (ang < 0.0) continue;
        d = slope_drift(BODY_MOON, ang, 25.0, 0, 30.0, &landed, &rest, &alive);
        printf("  Moon %.1f deg: drift %.4f m in 30 s, LANDED at %.2f s, restFrames %d\n",
               slope_deg(BODY_MOON, ang), d, s_landT, rest);
        CHECK(alive);
        CHECK_MSG(landed && s_landT > 0.0 && s_landT < 25.0, "%.0f deg: rest at %.2f s",
                  deg[k], s_landT);
        CHECK_MSG(d < 0.01, "%.0f deg: drift %.4f m in 30 s after settling", deg[k], d);
        CHECK_MSG(rest >= (int)(30.0 / TF_DT), "%.0f deg: restFrames %d (held whole 30 s?)",
                  deg[k], rest);
        CHECK_MSG(s_endSpeed < 1e-6, "%.0f deg: still moving %.5f m/s", deg[k], s_endSpeed);
    }
}

// Mercury (g 3.7) 33 deg: viscous friction settles at a steady 0.11 m/s creep, above REST_V;
// the rest hold must still catch it (before: 3.2 m per 30 s, never at rest).
TEST(slope_lander_rests_on_mercury_33) {
    s_block = 1;
    double ang = slope_at(BODY_MERCURY, 33.0), d;
    int landed, rest, alive;
    CHECK(ang >= 0.0);
    if (ang < 0.0) return;
    d = slope_drift(BODY_MERCURY, ang, 15.0, 0, 30.0, &landed, &rest, &alive);
    printf("  Mercury %.1f deg: drift %.4f m in 30 s, LANDED at %.2f s, restFrames %d\n",
           slope_deg(BODY_MERCURY, ang), d, s_landT, rest);
    CHECK(alive);
    CHECK_MSG(landed && s_landT < 15.0, "rest at %.2f s", s_landT);
    CHECK_MSG(d < 0.01, "drift %.4f m", d);
}

// Moon 40 deg is past the friction cone: stopped dead on it, the lander slides straight
// off and keeps speeding up (Coulomb: (sin - 0.8 cos) g = ~0.04-0.06 m/s^2 at 39.7 deg),
// is not reported LANDED while on the wall, and never stops.
TEST(slope_lander_slides_past_friction_cone_40) {
    s_block = 1;
    double ang = slope_at(BODY_MOON, 40.0), d, v3;
    int landed, rest, alive;
    CHECK(ang >= 0.0);
    if (ang < 0.0) return;
    d = slope_drift(BODY_MOON, ang, 5.0, 1, 3.0, &landed, &rest, &alive);
    v3 = s_endSpeed;
    CHECK(!landed);
    d = slope_drift(BODY_MOON, ang, 5.0, 1, 10.0, &landed, &rest, &alive);
    printf("  Moon %.1f deg: moved %.2f m in 10 s, speed %.2f m/s at 3 s, %.2f at 10 s, "
           "LANDED %d, restFrames %d\n", slope_deg(BODY_MOON, ang), d, v3, s_endSpeed, landed, rest);
    CHECK(alive);
    CHECK_MSG(d > 1.0, "40 deg: moved only %.3f m in 10 s", d);
    CHECK_MSG(s_endSpeed > 0.3 && s_endSpeed > 2.0 * v3, "40 deg: speed %.3f -> %.3f m/s",
              v3, s_endSpeed);
    CHECK(!landed);
    CHECK(rest == 0);
}

// Every slope 0-60 deg found on the Moon and Mercury ends 90 s after the drop either at
// rest (restFrames >= 30, not moving) or clearly sliding (> 0.5 m/s): never a slow creep.
// (Mercury 42 deg slides ~60 m to a 33 deg patch, then SAS holding the old tilt against the
// ground rocks it for ~30 s before it rests at ~62 s; with SAS off it rests at ~33 s.)
TEST(slope_lander_no_endless_creep_0_to_60) {
    s_block = 1;
    static const int bodies[2] = { BODY_MOON, BODY_MERCURY };
    int b, deg, tried = 0;
    for (b = 0; b < 2; b++)
        for (deg = 0; deg <= 60; deg += 3) {
            double ang = slope_at(bodies[b], (double)deg), d;
            int landed, rest, alive;
            if (ang < 0.0) continue;
            tried++;
            d = slope_drift(bodies[b], ang, 10.0, 0, 80.0, &landed, &rest, &alive);
            CHECK(alive);
            CHECK_MSG((rest >= 30 && s_endSpeed < 1e-6) || s_endSpeed > 0.5,
                      "body %d %d deg: creeping %.4f m/s, restFrames %d, drift %.3f m",
                      bodies[b], deg, s_endSpeed, rest, d);
        }
    CHECK_MSG(tried >= 25, "only %d slopes found", tried);
}
