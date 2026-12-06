// test_leg_reach.c - legs reach further down (ASK-A2), and ships saved with the shorter legs
// are lifted out of the ground instead of being flung out of it.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/design_info.h"
#include "sim/simint.h"
#include "../source/game/worldsave_fmt.h"

static World s_w, s_w2;
static Craft s_bp, s_bp2;

static double flat_angle(int body) {
    double R = g_bodies[body].radius, a, slope;
    for (a = 0.3; a < 6.2; a += 3.0 / R) {
        int k, ok = 1;
        for (k = -8; k <= 8 && ok; k += 2) {
            double b = a + k / R;
            terrain_height_slope(body, b, &slope);
            ok = fabs(slope / R) < 0.03 && !terrain_sea_at(body, b);
        }
        if (ok) return a;
    }
    return 0.3;
}

// Pod, 2x2 tank, engine, a pair of legs at mid height; legs out.
static int lander(int leg, int eng) {
    Craft bp;
    int p, t, j, ci;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, leg, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(&bp, eng, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    s_bp = bp;
    ci = tf_spawn(&s_w, &bp);
    for (j = 0; j < s_w.crafts[ci].nparts; j++)
        if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            s_w.crafts[ci].parts[j].state |= PS_ACTIVE;
            s_w.crafts[ci].parts[j].anim = 1.0f;
        }
    craft_recompute(&s_w.crafts[ci]);
    return ci;
}

// Lowest foot over the ground (m, radial).
static double foot_low(const World *w, int ci) {
    const Craft *c = &w->crafts[ci];
    Vec2d r = tf_rel_pos(w, ci);
    double low = 1e9;
    int j;
    for (j = 0; j < c->nparts; j++) {
        Vec2f f;
        Vec2d q;
        double g;
        if (g_parts[c->parts[j].def].kind != PK_LEGS) continue;
        f = part_leg_foot(&c->parts[j]);
        q = v2d_add(r, v2d_rot(v2d((double)(f.x - c->com.x), (double)(f.y - c->com.y)), c->rot));
        g = v2d_len(q) - g_bodies[c->soi].radius - terrain_height(c->soi, atan2(q.y, q.x));
        if (g < low) low = g;
    }
    return low;
}

TEST(leg_reach_longer_when_out) {
    int def, legs = 0;
    for (def = 0; def < P_COUNT; def++) {
        Part p;
        Vec2f h, f;
        float L;
        if (g_parts[def].kind != PK_LEGS) continue;
        legs++;
        memset(&p, 0, sizeof p);
        p.def = (uint8_t)def;
        L = g_parts[def].h * (1.0f - LEG_HINGE - LEG_TIP);
        h = part_leg_hinge(&p);
        f = part_leg_foot(&p);   // stowed: the same length as before
        CHECK_NEAR((double)(f.y - h.y), (double)L, 1e-4);
        p.anim = 1.0f;
        f = part_leg_foot(&p);   // out: a third longer
        CHECK_NEAR((double)(h.y - f.y), (double)(-cosf(LEG_SWING) * L * 1.35f), 1e-3);
    }
    CHECK(legs == 6);
    int ci = lander(P_LEGS_XL, P_ENG_WREN), j;
    const Craft *c = &s_w.crafts[ci];
    for (j = 0; j < c->nparts; j++)
        if (g_parts[c->parts[j].def].kind == PK_LEGS) {
            Vec2f f = part_leg_foot(&c->parts[j]);
            double d = hypot((double)(f.x - c->com.x), (double)(f.y - c->com.y));
            CHECK_MSG(d <= (double)c->halfExtent, "foot %.2f m out, craft size %.2f", d, (double)c->halfExtent);
        }
}

// These stood on their engine with the old legs (0.20 to 0.87 m short).
TEST(leg_reach_clears_long_engines) {
    static const int legs[] = {P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_L};
    static const int engs[] = {P_ENG_HERON, P_ENG_LUMEN};
    int l, e;
    for (l = 0; l < 3; l++)
        for (e = 0; e < 2; e++) {
            lander(legs[l], engs[e]);
            CHECK_MSG(design_leg_gap(&s_bp) == 0.0f, "%s / %s: engine %.2f m below the feet",
                      g_parts[legs[l]].name, g_parts[engs[e]].name, (double)design_leg_gap(&s_bp));
        }
}

// Stand the craft where the shorter legs held it, so the feet are now under the ground.
static void stand_as_before(int ci, int body, int parked) {
    Craft *c = &s_w.crafts[ci];
    int j = tf_find(c, P_LEGS_L);
    Part old = c->parts[j];
    Vec2f h = part_leg_hinge(&old);
    double footY = (double)h.y + cos((double)LEG_SWING) * (double)g_parts[old.def].h * (1.0 - (double)LEG_HINGE - (double)LEG_TIP);
    tf_place(&s_w, ci, body, flat_angle(body), (double)c->com.y - footY, 1, 0.0, 0.0);
    c->grounded = 1;
    if (parked) {
        c->parked = 1;
        c->parkRel = tf_rel_pos(&s_w, ci);
    }
}

// Runs the lander for 10 s and checks it stays put: nothing breaks, no leap, ends on its feet.
static void check_stays(int ci, int parts, const char *what) {
    double up = 0.0;
    int k;
    for (k = 0; k < 600; k++) {
        tf_run(&s_w, TF_DT);
        double v = v2d_dot(tf_rel_vel(&s_w, ci), v2d_norm(tf_rel_pos(&s_w, ci)));
        if (v > up) up = v;
    }
    CHECK_MSG(s_w.crafts[ci].alive && s_w.crafts[ci].nparts == parts, "%s: parts %d of %d", what,
              s_w.crafts[ci].nparts, parts);
    CHECK_MSG(up < 0.3, "%s: thrown up at %.2f m/s", what, up);
    CHECK_MSG(fabs(foot_low(&s_w, ci)) < 0.1, "%s: feet end %.2f m", what, foot_low(&s_w, ci));
}

TEST(leg_reach_old_save_is_lifted_out) {
    static const int bodies[] = {BODY_EARTH, BODY_MOON, BODY_DEIMOS};
    int b, parked;
    for (b = 0; b < 3; b++)
        for (parked = 0; parked < 2; parked++) {
            char what[40];
            int ci = lander(P_LEGS_L, P_ENG_WREN), parts = s_w.crafts[ci].nparts;
            snprintf(what, sizeof what, "%s parked=%d", g_bodies[bodies[b]].name, parked);
            stand_as_before(ci, bodies[b], parked);
            CHECK_MSG(foot_low(&s_w, ci) < -0.5, "%s: set-up, feet %.2f m", what, foot_low(&s_w, ci));
            size_t n = wsfmt_encoded_size(&s_w, &s_bp);
            unsigned char *buf = (unsigned char *)malloc(n);
            char name[WSFMT_NAME_LEN];
            CHECK(wsfmt_encode(&s_w, &s_bp, "OLD", buf, n) == n);
            CHECK(wsfmt_decode(buf, n, &s_w2, &s_bp2, name) == WSF_OK);
            free(buf);
            s_w = s_w2;
            CHECK_MSG(fabs(foot_low(&s_w, ci)) < 0.1, "%s: after loading, feet %.2f m", what,
                      foot_low(&s_w, ci));
            CHECK(s_w.crafts[ci].parked == parked);
            check_stays(ci, parts, what);
        }
}

// A ship parked by the other player's older game reaches this one without a load.
TEST(leg_reach_parked_ship_is_lifted_when_taken_over) {
    int ci = lander(P_LEGS_L, P_ENG_WREN), parts = s_w.crafts[ci].nparts;
    stand_as_before(ci, BODY_MOON, 1);
    s_w.active = -1;
    world_set_active(&s_w, ci);
    CHECK_MSG(fabs(foot_low(&s_w, ci)) < 0.1, "taken over: feet %.2f m", foot_low(&s_w, ci));
    check_stays(ci, parts, "taken over");
}

// Nothing in the ground: loading and taking over must not move the ship at all.
TEST(leg_reach_leaves_a_standing_ship_alone) {
    int ci = lander(P_LEGS_L, P_ENG_WREN);
    Craft *c = &s_w.crafts[ci];
    tf_place(&s_w, ci, BODY_MOON, flat_angle(BODY_MOON), 20.0, 1, 0.0, 0.0);
    c->parked = 1;
    c->parkRel = tf_rel_pos(&s_w, ci);
    Vec2d before = c->parkRel;
    s_w.active = -1;
    world_set_active(&s_w, ci);
    CHECK(v2d_len(v2d_sub(tf_rel_pos(&s_w, ci), before)) < 0.01);
}
