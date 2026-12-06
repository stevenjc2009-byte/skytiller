// test_plane_spawn.c - a plane starts standing on its wheels (ASK-A13): no settling after launch.
#include <math.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/wheel.h"
#include "sim/terrain.h"
#include "sim/bodies.h"

static World s_w;
static Craft s_bp;

TEST(plane_spawn_does_not_settle) {
    int k;
    for (k = 0; k < 2; k++) {
        int belly = k ? ATT_SIDE_L : ATT_SIDE_R, top = k ? ATT_SIDE_R : ATT_SIDE_L, pod, tank, tail, ci, f;
        double h0, low, high;
        blueprint_clear(&s_bp);
        pod = blueprint_place_root(&s_bp, P_POD1);
        tank = blueprint_attach(&s_bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
        tail = blueprint_attach(&s_bp, P_TANK_1x2, tank, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&s_bp, P_JET_S, tail, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&s_bp, P_WING_L, tank, top, -0.2f, 0);
        blueprint_attach(&s_bp, P_ELEVATOR, tail, ATT_SIDE_R, -0.3f, 1);
        blueprint_attach(&s_bp, P_WHEEL, tank, belly, 1.5f, 0);
        blueprint_attach(&s_bp, P_WHEEL, tank, belly, -1.75f, 0);
        blueprint_autostage(&s_bp);
        ci = tf_spawn(&s_w, &s_bp);
        CHECK(wheel_spawn_turn(&s_w.crafts[ci]) != 0.0);
        h0 = low = high = v2d_len(tf_rel_pos(&s_w, ci));
        for (f = 0; f < 120; f++) {
            double h;
            tf_run(&s_w, TF_DT);
            h = v2d_len(tf_rel_pos(&s_w, ci));
            if (h < low) low = h;
            if (h > high) high = h;
        }
        CHECK_MSG(h0 - low < 0.0015, "side %d: dropped %.4f m after launch", k, h0 - low);
        CHECK_MSG(high - h0 < 0.0015, "side %d: rose %.4f m after launch", k, high - h0);
    }
}

// Height (m) of the bottom of the tyre of wheel part p over the ground under it.
static double tyre_gap(int ci, const Part *p) {
    const Craft *c = &s_w.crafts[ci];
    Vec2f hub = wheel_hub(p);
    double dx = hub.x - c->com.x, dy = hub.y - c->com.y, co = cos(c->rot), si = sin(c->rot);
    Vec2d at = v2d(c->pos.x + co * dx - si * dy, c->pos.y + si * dx + co * dy);
    Vec2d r = v2d_sub(at, body_pos(BODY_EARTH, s_w.time));
    return v2d_len(r) - g_bodies[BODY_EARTH].radius - terrain_height(BODY_EARTH, atan2(r.y, r.x))
           - (double)wheel_radius(p);
}

// Wheels on parts of different widths (a 2 m tank and a 1 m one): still a plane, on both tyres,
// tipped just enough, with the wide part at the nose or at the tail and the belly on either side.
TEST(plane_spawn_wheels_on_two_widths) {
    int k;
    for (k = 0; k < 4; k++) {
        int belly = (k & 1) ? ATT_SIDE_L : ATT_SIDE_R, wideTail = k >> 1;
        int pod, a, b, wa, wb, ci, f, i, n = 0;
        double h0, rot0, drift = 0.0, turned = 0.0;
        blueprint_clear(&s_bp);
        pod = blueprint_place_root(&s_bp, P_POD1);
        a = blueprint_attach(&s_bp, wideTail ? P_TANK_1x4 : P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
        b = blueprint_attach(&s_bp, wideTail ? P_TANK_2x4 : P_TANK_1x4, a, ATT_BOTTOM, 0.0f, 0);
        CHECK(a >= 0 && b >= 0 && blueprint_attach(&s_bp, P_JET_S, b, ATT_BOTTOM, 0.0f, 0) >= 0);
        wa = blueprint_attach(&s_bp, P_WHEEL, a, belly, 1.0f, 0);
        wb = blueprint_attach(&s_bp, P_WHEEL, b, belly, -1.0f, 0);
        CHECK(wa >= 0 && wb >= 0);
        blueprint_autostage(&s_bp);
        ci = tf_spawn(&s_w, &s_bp);
        CHECK_MSG(wheel_spawn_turn(&s_w.crafts[ci]) != 0.0, "arm %d: not seen as a plane", k);
        for (i = 0; i < s_w.crafts[ci].nparts; i++) {
            const Part *p = &s_w.crafts[ci].parts[i];
            double gap;
            if (g_parts[p->def].kind != PK_WHEEL) continue;
            gap = tyre_gap(ci, p);
            n++;
            CHECK_MSG(fabs(gap) < 0.02, "arm %d: tyre %d is %.3f m off the ground", k, n, gap);
        }
        CHECK(n == 2);
        h0 = v2d_len(tf_rel_pos(&s_w, ci));
        rot0 = s_w.crafts[ci].rot;
        for (f = 0; f < 120; f++) {
            tf_run(&s_w, TF_DT);
            drift = fmax(drift, fabs(v2d_len(tf_rel_pos(&s_w, ci)) - h0));
            turned = fmax(turned, fabs(s_w.crafts[ci].rot - rot0));
        }
        CHECK_MSG(drift < 0.003, "arm %d: moved %.4f m after launch", k, drift);   // a heavy plane sinks 2 mm
        CHECK_MSG(turned < 0.001, "arm %d: turned %.5f rad after launch", k, turned);
    }
}
