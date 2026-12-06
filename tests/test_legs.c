// test_legs.c - landing legs on slopes: every foot ends on the ground (legs.c), all leg types.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/resources.h"

static World s_w;

static double slope_at(int body, double ang) {
    double s;
    terrain_height_slope(body, ang, &s);
    return atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
}

// Dry ground within 6 m of which the slope stays lo..hi degrees; -1 when there is none.
static double find_slope(int body, double lo, double hi) {
    double R = g_bodies[body].radius, step = R < 3000.0 ? 0.1 / R : 2.0 / R, a;
    for (a = 0.3; a < 6.2; a += step) {
        int k, ok = 1;
        for (k = -6; k <= 6 && ok; k += 2) {
            double b = a + k * 1.0 / R, d = fabs(slope_at(body, b)) * 180.0 / SKY_PI;
            ok = d >= lo && d <= hi && !terrain_sea_at(body, b);
        }
        if (ok) return a;
    }
    return -1.0;
}

static int lander(int leg) {
    Craft bp;
    int p, t, ci, j, big = leg == P_LEGS_XL, small = leg == P_LEGS_S || leg == P_LEGS;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, big ? P_POD_CITADEL : small ? P_POD1 : P_POD3);
    t = blueprint_attach(&bp, big ? P_TANK_3x4 : small ? P_TANK_2x2 : P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, leg, t, ATT_SIDE_R, blueprint_leg_off(leg, &bp.parts[t], -9.0f), 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    for (j = 0; j < s_w.crafts[ci].nparts; j++)
        if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            s_w.crafts[ci].parts[j].state |= PS_ACTIVE;
            s_w.crafts[ci].parts[j].anim = 1.0f;
        }
    craft_recompute(&s_w.crafts[ci]);
    return ci;
}

// Highest and lowest foot over the ground (m, along the ground normal).
static void feet(int ci, double *hi, double *lo) {
    const Craft *c = &s_w.crafts[ci];
    Vec2d r = tf_rel_pos(&s_w, ci);
    int j;
    *hi = -1e9;
    *lo = 1e9;
    for (j = 0; j < c->nparts; j++) {
        Vec2d q;
        Vec2f f;
        double ang, g;
        if (g_parts[c->parts[j].def].kind != PK_LEGS) continue;
        f = part_leg_foot(&c->parts[j]);
        q = v2d_add(r, v2d_rot(v2d((double)(f.x - c->com.x), (double)(f.y - c->com.y)), c->rot));
        ang = atan2(q.y, q.x);
        g = (v2d_len(q) - g_bodies[c->soi].radius - terrain_height(c->soi, ang)) * cos(slope_at(c->soi, ang));
        if (g > *hi) *hi = g;
        if (g < *lo) *lo = g;
    }
}

static double up_tilt(int ci) {
    Vec2d r = tf_rel_pos(&s_w, ci);
    return wrap_angle(s_w.crafts[ci].rot - atan2(-r.x, r.y));
}

static double feet_low(int ci) {   // lowest foot below the com
    const Craft *c = &s_w.crafts[ci];
    double m = 0.0;
    int j;
    for (j = 0; j < c->nparts; j++)
        if (g_parts[c->parts[j].def].kind == PK_LEGS) {
            double y = (double)(part_leg_foot(&c->parts[j]).y - c->com.y);
            if (y < m) m = y;
        }
    return m;
}

// Every foot within 5 cm of the ground at rest, on slopes up to 15 degrees, SAS off and holding upright.
// Before legs.c (2026-12-02) 108 of 897 such landings failed (a foot 0.05-2.2 m in the air).
TEST(legs_feet_meet_the_ground) {
    static const int legs[] = {P_LEGS_S, P_LEGS, P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_L, P_LEGS_XL};
    static const int bodies[] = {BODY_EARTH, BODY_MOON, BODY_MARS, BODY_IO, BODY_MERCURY, BODY_PHOBOS, BODY_DEIMOS};
    static const double slopes[] = {0.0, 6.0, 12.0, 15.0};
    int b, s, l, sas, n = 0;
    double worstHi = -1e9, worstLo = 1e9;
    for (b = 0; b < 7; b++)
        for (s = 0; s < 4; s++) {
            int body = bodies[b], tiny = body == BODY_PHOBOS || body == BODY_DEIMOS;
            double a = find_slope(body, slopes[s] - 1.0, slopes[s] + 1.0);
            if (a < 0.0) continue;
            for (l = 0; l < 6; l++)
                for (sas = 0; sas < 2; sas++) {
                    int ci = lander(legs[l]);
                    Craft *c = &s_w.crafts[ci];
                    double hi, lo;
                    tf_place(&s_w, ci, body, a, 1.5 - feet_low(ci), 1, -1.0, 0.0);
                    c->sas = sas;
                    c->sasMode = SAS_HOLD;
                    tf_run(&s_w, tiny ? 120.0 : 12.0);
                    feet(ci, &hi, &lo);
                    n++;
                    if (hi > worstHi) worstHi = hi;
                    if (lo < worstLo) worstLo = lo;
                    CHECK_MSG(hi < 0.05 && lo > -0.05 && fabs(up_tilt(ci)) < 0.35,
                              "%s slope %.1f %s sas %d: feet %.3f .. %.3f, tilt %.2f", g_bodies[body].name,
                              slope_at(body, a) * 180.0 / SKY_PI, g_parts[legs[l]].name, sas, lo, hi, up_tilt(ci));
                }
        }
    printf("  %d landings: feet %.3f .. %.3f m over the ground\n", n, worstLo, worstHi);
    CHECK(n > 150);
}

// SAS holding upright on a 12 degree slope: the legs take up part of it, so the craft ends less
// tilted than the ground, and in flight every leg is its normal length again.
TEST(legs_take_up_the_slope) {
    double a = find_slope(BODY_MOON, 11.0, 13.0), s = slope_at(BODY_MOON, a);
    int ci = lander(P_LEGS_TRUSS), j;
    float hi = -9.0f, lo = 9.0f;
    CHECK(a > 0.0);
    tf_place(&s_w, ci, BODY_MOON, a, 1.5 - feet_low(ci), 1, -1.0, 0.0);
    tf_run(&s_w, 15.0);
    for (j = 0; j < s_w.crafts[ci].nparts; j++)
        if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS) {
            float t = part_leg_trim(&s_w.crafts[ci].parts[j]);
            if (t > hi) hi = t;
            if (t < lo) lo = t;
        }
    printf("  slope %.1f deg: tilt %.1f deg, legs %+.2f and %+.2f\n", s * 180.0 / SKY_PI,
           up_tilt(ci) * 180.0 / SKY_PI, (double)lo, (double)hi);
    CHECK(hi > 0.1f);
    CHECK(lo < 0.02f);   // the uphill leg shortens (it stayed +0.05 without that)
    CHECK(fabs(up_tilt(ci)) < fabs(s) - 0.08);
    tf_place(&s_w, ci, BODY_MOON, a, 5000.0, 1, 0.0, 0.0);
    tf_run(&s_w, 2.0);
    for (j = 0; j < s_w.crafts[ci].nparts; j++)
        if (g_parts[s_w.crafts[ci].parts[j].def].kind == PK_LEGS)
            CHECK_NEAR(part_leg_trim(&s_w.crafts[ci].parts[j]), 0.0, 1e-6);
}

// Saves from before 2026-12-03 have the foot's reach in metres in Part.aux: not a length trim.
TEST(legs_old_save_aux_ignored) {
    int ci = lander(P_LEGS), j = tf_find(&s_w.crafts[ci], P_LEGS);
    Part *p = &s_w.crafts[ci].parts[j];
    Vec2f f;
    p->aux = 0.0f;
    f = part_leg_foot(p);
    p->aux = 0.95f;
    CHECK_NEAR(part_leg_foot(p).y, f.y, 1e-6);
    p->aux = 0.1f;
    CHECK(part_leg_foot(p).y < f.y - 0.05f);   // a longer leg reaches further down ...
    CHECK((part_leg_foot(p).x - f.x) * (p->flip ? -1.0f : 1.0f) > 0.0f);   // ... and further out
}

// A craft tilted onto one foot is not at rest, however slowly a tiny moon lets it fall back.
TEST(legs_one_foot_is_not_rest) {
    double a = find_slope(BODY_PHOBOS, 0.0, 1.0), hi, lo;
    int ci = lander(P_LEGS_TRUSS), k;
    Craft *c = &s_w.crafts[ci];
    tf_place(&s_w, ci, BODY_PHOBOS, a, 2.0 - feet_low(ci), 1, 0.0, 0.0);
    c->rot += 0.2;
    c->sas = 0;
    feet(ci, &hi, &lo);
    c->pos = v2d_sub(c->pos, v2d_scale(v2d_norm(tf_rel_pos(&s_w, ci)), lo - 0.01));   // one foot just off the ground
    for (k = 0; k < 8 && fabs(up_tilt(ci)) > 0.05; k++) tf_run(&s_w, 50.0);
    feet(ci, &hi, &lo);
    printf("  Phobos, 11 deg on one foot: ends at %.2f deg, feet %.3f .. %.3f\n",
           up_tilt(ci) * 180.0 / SKY_PI, lo, hi);
    CHECK(hi < 0.05);
    CHECK(fabs(up_tilt(ci)) < 0.1);   // the legs take up the rest
}

// Gentle landings on Phobos and Deimos (g under 0.02 m/s2) with SAS off: no leg type tips over, on any
// slope up to 15 degrees, with sideways drift either way. Before the feet held on 689 of 1050 tipped over.
TEST(legs_hold_on_tiny_moons) {
    static const int legs[] = {P_LEGS_S, P_LEGS, P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_L, P_LEGS_XL};
    static const int bodies[] = {BODY_PHOBOS, BODY_DEIMOS};
    static const double slopes[] = {0.0, 6.0, 12.0, 15.0}, vn[] = {0.3, 1.0, 2.0}, vt[] = {-0.4, 0.0, 0.4};
    int b, s, l, i, k, n = 0, tipped = 0, up = 0, broke = 0;
    for (b = 0; b < 2; b++)
        for (s = 0; s < 4; s++) {
            double a = find_slope(bodies[b], slopes[s] - 1.0, slopes[s] + 1.0);
            if (a < 0.0) continue;
            for (l = 0; l < 6; l++)
                for (i = 0; i < 3; i++)
                    for (k = 0; k < 3; k++) {
                        int ci = lander(legs[l]), parts = s_w.crafts[ci].nparts;
                        double hi, lo;
                        tf_place(&s_w, ci, bodies[b], a, 1.8 - feet_low(ci), 1, -vn[i], vt[k]);
                        s_w.crafts[ci].sas = 0;
                        s_w.crafts[ci].handTurn = 1;   // the player at the controls, not touching the stick
                        tf_run(&s_w, 120.0);
                        feet(ci, &hi, &lo);
                        n++;
                        if (fabs(up_tilt(ci)) > 0.6) tipped++;
                        if (hi > 0.1) up++;
                        if (s_w.crafts[ci].nparts != parts) broke++;
                    }
        }
    printf("  %d landings: %d tipped, %d with a foot off the ground, %d broke\n", n, tipped, up, broke);
    CHECK(n >= 270 && tipped == 0 && up == 0 && broke == 0);
}

// ... and to the player's own wheel input (ASK-A19): only that tips a landed ship there, either way.
// Left alone, an autopilot's input or a flat battery: it stays put.
TEST(legs_player_wheels_tip_on_tiny_moons) {
    static const int bodies[] = {BODY_PHOBOS, BODY_DEIMOS};
    static const int legs[] = {P_LEGS_S, P_LEGS_TRUSS, P_LEGS_XL};
    enum { RIGHT, LEFT, HANDS_OFF, AUTOPILOT, NO_POWER, ARMS };
    static const char *const names[ARMS] = {"stick +", "stick -", "left alone", "autopilot", "flat battery"};
    int b, l, arm, k, j;
    for (b = 0; b < 2; b++)
        for (l = 0; l < 3; l++)
            for (arm = 0; arm < ARMS; arm++) {
                double a = find_slope(bodies[b], 0.0, 3.0), t0, turned = 0.0;
                int ci = lander(legs[l]), parts = s_w.crafts[ci].nparts;
                Craft *c = &s_w.crafts[ci];
                tf_place(&s_w, ci, bodies[b], a, 0.3 - feet_low(ci), 1, -0.2, 0.0);
                c->sas = 0;
                tf_run(&s_w, 60.0);
                t0 = up_tilt(ci);
                CHECK_MSG(fabs(t0) < 0.2 && c->restFrames > 60, "set-up: tilt %.2f", t0);
                if (arm == NO_POWER) {
                    for (j = 0; j < c->nparts; j++)
                        if (part_content(c->parts[j].def) == PC_EC) c->parts[j].fuel = 0.0f;
                    c->resCarry[PC_EC] = 0.0;
                }
                c->handTurn = arm != AUTOPILOT;
                c->rotInput = arm == HANDS_OFF ? 0.0f : arm == LEFT ? -1.0f : 1.0f;
                for (k = 0; k < 600 && fabs(turned) < 0.8; k++) {   // up to 10 s of stick
                    tf_run(&s_w, TF_DT);
                    turned = wrap_angle(up_tilt(ci) - t0);
                }
                CHECK_MSG(c->tipping == (arm <= LEFT), "%s: feet let go %d", names[arm], c->tipping);
                if (arm <= LEFT)
                    CHECK_MSG(turned * (arm == LEFT ? -1.0 : 1.0) >= 0.8, "%s %s %s: turned %.2f rad",
                              g_bodies[bodies[b]].name, g_parts[legs[l]].name, names[arm], turned);
                else
                    CHECK_MSG(fabs(turned) < 0.05, "%s %s %s: turned %.2f rad", g_bodies[bodies[b]].name,
                              g_parts[legs[l]].name, names[arm], turned);
                CHECK(c->nparts == parts);
            }
}

// Elsewhere nothing changed: a ship on the Moon has no grip to let go of.
TEST(legs_tipping_is_only_for_tiny_moons) {
    int ci = lander(P_LEGS_L);
    tf_place(&s_w, ci, BODY_MOON, find_slope(BODY_MOON, 0.0, 3.0), 0.3 - feet_low(ci), 1, -0.2, 0.0);
    tf_run(&s_w, 20.0);
    s_w.crafts[ci].handTurn = 1;
    s_w.crafts[ci].rotInput = 1.0f;
    tf_run(&s_w, TF_DT);
    CHECK(s_w.crafts[ci].tipping == 0);
}

// ... and they let go at once when the pilot leaves: engine or RCS.
TEST(legs_do_not_hold_a_take_off) {
    int k;
    for (k = 0; k < 2; k++) {
        double a = find_slope(BODY_PHOBOS, 0.0, 3.0), h0;
        Craft bp, *c;
        int p, t, ci, j;
        blueprint_clear(&bp);
        p = blueprint_place_root(&bp, P_POD3);
        p = blueprint_attach(&bp, P_MONO_2, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(&bp, P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&bp, P_LEGS_TRUSS, t, ATT_SIDE_R, blueprint_leg_off(P_LEGS_TRUSS, &bp.parts[t], -9.0f), 1);
        blueprint_attach(&bp, P_RCS_QUAD, p, ATT_SIDE_R, 0.0f, 1);
        blueprint_attach(&bp, P_ENG_KESTREL, t, ATT_BOTTOM, 0.0f, 0);
        blueprint_autostage(&bp);
        ci = tf_spawn(&s_w, &bp);
        c = &s_w.crafts[ci];
        for (j = 0; j < c->nparts; j++) {
            c->parts[j].state |= PS_ACTIVE;
            c->parts[j].anim = 1.0f;
        }
        craft_recompute(c);
        tf_place(&s_w, ci, BODY_PHOBOS, a, 1.8 - feet_low(ci), 1, -0.5, 0.0);
        c->sas = 0;
        c->rcsOn = k;
        tf_run(&s_w, 20.0);
        h0 = v2d_len(tf_rel_pos(&s_w, ci));
        CHECK(fabs(up_tilt(ci)) < 0.35);
        if (k == 0) c->throttle = 0.02f;
        else c->rcsY = 0.1f;
        tf_run(&s_w, k ? 10.0 : 3.0);
        printf("  %s: up %.2f m\n", k ? "RCS" : "engine", v2d_len(tf_rel_pos(&s_w, ci)) - h0);
        CHECK(v2d_len(tf_rel_pos(&s_w, ci)) - h0 > 0.3);
    }
}
