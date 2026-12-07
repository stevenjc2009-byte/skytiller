// test_flight_hud.c - flight scene pure logic (source/game/flight_fmt.c): HUD number
// formatting, warp refusal messages, control mapping, zoom smoothing, event messages, demo craft builds.
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "game/flight_fmt.c"
#include "game/demo.c"

TEST(flighthud_dist_format) {
    char b[32];
    ffmt_dist(b, sizeof b, 850.4);
    CHECK(strcmp(b, "850 m") == 0);
    ffmt_dist(b, sizeof b, 9999.0);
    CHECK(strcmp(b, "9999 m") == 0);
    ffmt_dist(b, sizeof b, 12400.0);
    CHECK(strcmp(b, "12.4 km") == 0);
    ffmt_dist(b, sizeof b, 1840000.0);
    CHECK(strcmp(b, "1840 km") == 0);
    ffmt_dist(b, sizeof b, 4.21e9);
    CHECK(strcmp(b, "4.21 Gm") == 0);
    ffmt_dist(b, sizeof b, -318000.0);
    CHECK(strcmp(b, "-318.0 km") == 0);
}

TEST(flighthud_speed_format) {
    char b[32];
    ffmt_speed(b, sizeof b, 85.2, 0);
    CHECK(strcmp(b, "85 m/s") == 0);
    ffmt_speed(b, sizeof b, 12.0, 1);
    CHECK(strcmp(b, "+12 m/s") == 0);
    ffmt_speed(b, sizeof b, -12.0, 1);
    CHECK(strcmp(b, "-12 m/s") == 0);
    ffmt_speed(b, sizeof b, 1720.0, 0);
    CHECK(strcmp(b, "1.72 km/s") == 0);
    ffmt_speed(b, sizeof b, -1720.0, 1);
    CHECK(strcmp(b, "-1.72 km/s") == 0);
}

TEST(flighthud_speed_no_negative_zero) {
    char b[32];
    ffmt_speed(b, sizeof b, -0.3, 0);
    CHECK_MSG(strcmp(b, "0 m/s") == 0, "got '%s'", b);
    ffmt_speed(b, sizeof b, -0.3, 1);
    CHECK_MSG(strcmp(b, "+0 m/s") == 0, "got '%s'", b);
    ffmt_speed(b, sizeof b, -0.6, 0);
    CHECK_MSG(strcmp(b, "-1 m/s") == 0, "got '%s'", b);
    ffmt_speed(b, sizeof b, 999.7, 0);
    CHECK_MSG(strcmp(b, "1.00 km/s") == 0, "got '%s'", b);
    ffmt_dist(b, sizeof b, -0.2);
    CHECK_MSG(strcmp(b, "0 m") == 0, "got '%s'", b);
}

TEST(flighthud_cam_jump_and_ease) {
    Vec2d p0 = v2d(1.0e6, 7.0e6), v = v2d(2000.0, -500.0), j;
    double dtw = 1.0 / 60.0, t;
    Vec2d p1 = v2d_add(p0, v2d_scale(v, dtw));
    Vec2d off;
    int i;
    j = flight_cam_jump(p0, v, p1, v, dtw);   // steady 2 km/s flight: no jump at all
    CHECK_MSG(v2d_len(j) < flight_cam_jump_min(dtw), "steady jump %.4f m", v2d_len(j));
    p1 = v2d_add(p1, v2d(0.0, 6.0));          // staging moves the centre of mass 6 m
    j = flight_cam_jump(p0, v, p1, v, dtw);
    CHECK_MSG(fabs(v2d_len(j) - 6.0) < 0.01 && v2d_len(j) > flight_cam_jump_min(dtw),
              "jump %.4f m", v2d_len(j));
    off = v2d_scale(j, -1.0);                 // camera keeps the old spot ...
    CHECK(v2d_len(off) > 5.9);
    for (i = 0, t = 0.0; i < 60 && v2d_len(off) > 0.0; i++, t += dtw)   // ... then eases
        off = flight_cam_ease(off, (float)dtw);
    CHECK_MSG(t > 0.2 && t < 0.6, "ease took %.2f s", t);
    CHECK(v2d_len(off) == 0.0);
}

// Another ship far away comes into focus: straight there, no second of empty sky.
TEST(flighthud_cam_goes_straight_to_a_far_craft) {
    Vec2d off = flight_cam_ease(v2d(700000.0, 0.0), 1.0f / 60.0f);
    CHECK_MSG(v2d_len(off) == 0.0, "still %.0f m away", v2d_len(off));
    off = flight_cam_ease(v2d(2000.0, 0.0), 1.0f / 60.0f);   // a near one is still eased to
    CHECK(v2d_len(off) > 1000.0 && v2d_len(off) < 2000.0);
}

TEST(flighthud_board_reach_matches_world_board) {
    static World w, cp;
    Craft bp;
    int rocket, astro, k, h, mism = 0, yes = 0, no = 0, oldMism = 0;
    tf_ref2(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    for (k = 0; k < 12; k++) {
        for (h = -3; h <= 3; h++) {
            const Craft *c = &w.crafts[rocket];
            Vec2d loc = v2d(2.0 + (double)k * 0.8, (double)h * 5.0);   // 2 .. 10.8 m off the axis
            w.crafts[astro].pos = v2d_add(c->pos, v2d_rot(loc, c->rot));
            cp = w;
            if (flight_board_reach(&w) != world_board(&cp)) mism++;
            // the old button test: distance from the centre of mass < halfExtent + 4
            if ((v2d_len(v2d_sub(w.crafts[astro].pos, c->pos)) < (double)c->halfExtent + 4.0) !=
                flight_board_reach(&w)) oldMism++;
            if (flight_board_reach(&w)) yes++; else no++;
        }
    }
    CHECK_MSG(mism == 0, "%d spots where the BOARD button and world_board disagree", mism);
    CHECK_MSG(oldMism > 0, "old COM-distance test never disagreed: the check no longer proves anything");
    CHECK_MSG(yes >= 1 && no > 5, "test covers both answers (yes %d no %d)", yes, no);
}

TEST(flighthud_warp_label) {
    char b[32];
    ffmt_warp(b, sizeof b, 0);
    CHECK(b[0] == 0);
    ffmt_warp(b, sizeof b, 5);
    CHECK_MSG(strcmp(b, "WARP 50x") == 0, "got '%s'", b);
    ffmt_warp(b, sizeof b, 99);
    CHECK(b[0] == 0);
}

TEST(flighthud_controls) {
    CHECK(flight_rot_input(-1.0f, 0) > 0.9f);   // pad left => CCW (nose left)
    CHECK(flight_rot_input(1.0f, 0) < -0.9f);
    CHECK(flight_rot_input(-1.0f, 1) < -0.9f);  // inverted
    CHECK(flight_rot_input(0.0f, 0) == 0.0f);
    CHECK_NEAR(flight_throttle_step(0.5f, 1, 0, 0, 0.1f), 0.6f, 1e-5);
    CHECK_NEAR(flight_throttle_step(0.5f, 0, 1, 0, 0.1f), 0.4f, 1e-5);
    CHECK(flight_throttle_step(0.2f, 1, 0, 1, 0.016f) == 1.0f);
    CHECK(flight_throttle_step(0.8f, 0, 1, 1, 0.016f) == 0.0f);
    CHECK(flight_throttle_step(0.99f, 1, 0, 0, 0.5f) == 1.0f);
    CHECK(flight_throttle_step(0.01f, 0, 1, 0, 0.5f) == 0.0f);
    CHECK(flight_walk_dir(0.8f) == 1 && flight_walk_dir(-0.8f) == -1 && flight_walk_dir(0.1f) == 0);
}

TEST(flighthud_zoom) {
    float z = 4.0f;
    int i;
    for (i = 0; i < 120; i++) z = flight_zoom_step(z, 16.0f, 1.0f / 60.0f);
    CHECK_NEAR(z, 16.0f, 0.05f);
    z = flight_zoom_step(10.0f, 1000.0f, 10.0f);
    CHECK(z == FLIGHT_ZOOM_MAX);
    z = flight_zoom_step(10.0f, 0.01f, 10.0f);
    CHECK(z == FLIGHT_ZOOM_MIN);
    z = flight_zoom_step(8.0f, 16.0f, 1.0f / 60.0f);
    CHECK(z > 8.0f && z < 16.0f);
}

TEST(flighthud_warp_refusal) {
    static World w;
    Craft bp;
    const Body *e;
    double R;
    int ci;
    bodies_init();
    e = &g_bodies[BODY_EARTH];
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    CHECK(flight_warp_refusal(&w, 2) == NULL);  // physics warp always allowed
    CHECK_MSG(flight_warp_refusal(&w, 5) && strstr(flight_warp_refusal(&w, 5), "LANDED"),
              "pad: %s", flight_warp_refusal(&w, 5) ? flight_warp_refusal(&w, 5) : "NULL");
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 10000.0, 0, 0.0, 0.0);
    CHECK(flight_warp_refusal(&w, 5) && strstr(flight_warp_refusal(&w, 5), "IN ATMOSPHERE"));
    R = e->radius + 60000.0;
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 60000.0, 0, 0.0, sqrt(e->gm / R));
    CHECK_MSG(flight_warp_refusal(&w, 5) == NULL, "orbit: %s",
              flight_warp_refusal(&w, 5) ? flight_warp_refusal(&w, 5) : "NULL");
    w.crafts[ci].thrustNow = 1000.0f;
    CHECK(flight_warp_refusal(&w, 5) && strstr(flight_warp_refusal(&w, 5), "THRUSTING"));
}

TEST(flighthud_event_text) {
    static World w;
    Craft bp;
    WorldEvent ev;
    char b[48];
    int ci;
    bodies_init();
    tf_ref2(&bp);
    ci = tf_spawn(&w, &bp);
    memset(&ev, 0, sizeof ev);
    ev.craft = ci;
    ev.type = EV_SEPARATE;
    ev.part = P_DECOUPLER_2;
    CHECK(flight_event_text(&w, &ev, 1, b, sizeof b) == 0);   // ASK-2: no notice after staging
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
    ev.part = P_SIDESEP;
    CHECK(flight_event_text(&w, &ev, 1, b, sizeof b) == 0);
    ev.part = P_FAIRING_2;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "FAIRING JETTISONED") == 0);
    ev.type = EV_LANDED;
    w.crafts[ci].soi = BODY_MOON;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "LANDED ON MOON") == 0);
    ev.craft = ci + 1;  // someone else's landing: no message
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
    ev.craft = ci;
    ev.type = EV_SOI_CHANGE;
    ev.part = BODY_MOON;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "ENTERING MOON SOI") == 0);
    ev.type = EV_CHUTE_OPEN;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "CHUTES DEPLOYED") == 0);
    ev.type = EV_GOAL;   // first time above the air: plain words, not "SPACE EARTH"
    ev.part = BODY_EARTH;
    ev.size = (float)GOAL_ALT;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "GOAL: REACH SPACE") == 0);
    ev.size = (float)GOAL_ORBIT;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "GOAL: ORBIT EARTH") == 0);
    ev.type = EV_BURNUP;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "PART BURNED UP") == 0);
    ev.craft = ci + 1;  // a dropped tank burning up / its chute: not the player's warning
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
    ev.type = EV_CHUTE_OPEN;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
    ev.type = EV_CHUTE_RIP;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
}

static int count_def(const Craft *c, int def) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += c->parts[i].def == def;
    return n;
}

TEST(flighthud_demos_build) {
    Craft bp;
    float dv[8], twr[8];
    int i, ns, f;
    bodies_init();
    for (i = 0; i < demo_count(); i++)
        CHECK_MSG(demo_build(demo_name(i), &bp) == 0 && bp.nparts > 0, "demo %s", demo_name(i));
    CHECK(demo_build("nope", &bp) == -1);
    CHECK(demo_build("boosters", &bp) == 0);
    CHECK(count_def(&bp, P_TANK_1x4) == 2 && count_def(&bp, P_ENG_KESTREL) == 2 &&
          count_def(&bp, P_SIDESEP) == 2 && count_def(&bp, P_NOSE_1) == 2);
    CHECK(strcmp(bp.name, "BOOSTERS") == 0);
    CHECK(demo_build("fairing", &bp) == 0);
    f = tf_find(&bp, P_FAIRING_2);
    CHECK(f >= 0 && count_def(&bp, P_FAIRING_SHELL) == 2);   // base ring + two shell halves
    CHECK(bp.parts[tf_find(&bp, P_PROBE)].state & PS_SHIELDED);
    CHECK(demo_build("lander_top", &bp) == 0);
    CHECK(count_def(&bp, P_LEGS) == 2);
    ns = craft_stage_stats(&bp, (float)body_surface_g(BODY_MOON), dv, twr, 8);
    CHECK_MSG(ns >= 1 && dv[0] > 1800.0f && twr[0] > 2.0f, "lander dv %.0f twr %.1f",
              ns ? (double)dv[0] : 0.0, ns ? (double)twr[0] : 0.0);
    CHECK(demo_build("basic", &bp) == 0);
    CHECK(bp.parts[tf_find(&bp, P_ENG_HERON)].stage == 0);
    CHECK(bp.parts[tf_find(&bp, P_CHUTE)].stage == craft_max_stage(&bp));
}

TEST(flighthud_speed_number_and_choice) {
    char b[32];
    int surf = -1;
    double v;
    // one number in m/s, never km/s, capped at 99999
    ffmt_speed_big(b, sizeof b, 85.2);
    CHECK(strcmp(b, "85 m/s") == 0);
    ffmt_speed_big(b, sizeof b, 7800.0);
    CHECK(strcmp(b, "7800 m/s") == 0);
    ffmt_speed_big(b, sizeof b, 99999.0);
    CHECK(strcmp(b, "99999 m/s") == 0);
    ffmt_speed_big(b, sizeof b, 250000.0);
    CHECK(strcmp(b, "99999 m/s") == 0);
    ffmt_speed_big(b, sizeof b, -3.0);
    CHECK(strcmp(b, "3 m/s") == 0);
    ffmt_speed_big(b, sizeof b, 0.2);
    CHECK(strcmp(b, "0 m/s") == 0);
    // Earth (air to 30 km): surface speed up to 15 km, orbital speed above
    v = ffmt_hud_speed(310.0, 2000.0, 30000.0, 0, &surf);
    CHECK(surf == 1 && v == 310.0);
    v = ffmt_hud_speed(7700.0, 120000.0, 30000.0, 0, &surf);
    CHECK(surf == 0 && v == 7700.0);
    ffmt_hud_speed(1.0, 14000.0, 30000.0, 0, &surf);
    CHECK(surf == 1);
    ffmt_hud_speed(1.0, 16000.0, 30000.0, 0, &surf);
    CHECK(surf == 0);
    // landed: always surface, whatever the height
    ffmt_hud_speed(0.0, 90000.0, 30000.0, 1, &surf);
    CHECK(surf == 1);
    // airless Moon: surface below 5 km, orbital above
    ffmt_hud_speed(60.0, 800.0, 0.0, 0, &surf);
    CHECK(surf == 1);
    v = ffmt_hud_speed(1650.0, 60000.0, 0.0, 0, &surf);
    CHECK(surf == 0 && v == 1650.0);
    CHECK(ffmt_hud_speed(5.0, 10.0, 0.0, 0, NULL) == 5.0);   // NULL flag is allowed
}

// M9: every goal message fits the gap between the top panels: the real wrapper (bl_wrap_fn, as hud.c
// uses it) breaks it into at most two lines, each within HUD_MSG_W, measured with the font's cell width.
#include "game/hud_layout.h"
#include "game/builder_logic.h"
#include "gfx/font.h"
#include "sim/goals.h"
static float goalmsg_w(const char *t, int n) { (void)t; return (float)(n * FONT_SMALL_W); }
static int goalmsg_lines(const char *s, int *maxLineW) {
    int lines = 0;
    *maxLineW = 0;
    while (*s && lines < 8) {
        const char *rest;
        int cut = bl_wrap_fn(s, (float)HUD_MSG_W, goalmsg_w, &rest);
        if (cut * FONT_SMALL_W > *maxLineW) *maxLineW = cut * FONT_SMALL_W;
        lines++;
        s = rest;
    }
    return lines;
}
TEST(flighthud_goal_messages_one_line) {
    static World gw;
    char b[64];
    int tested = 0;
    bodies_init();
    for (int body = 0; body < BODY_COUNT; body++) {
        unsigned mask = goals_possible(body);
        for (int k = 0; k < GOAL_KINDS; k++) {
            WorldEvent ev;
            int lw, lines;
            if (!((mask >> k) & 1u)) continue;
            memset(&ev, 0, sizeof ev);
            ev.type = EV_GOAL;
            ev.part = body;
            ev.size = (float)k;
            CHECK(flight_event_text(&gw, &ev, -1, b, sizeof b) == 1);
            lines = goalmsg_lines(b, &lw);
            CHECK_MSG(lines >= 1 && lines <= 2 && lw <= HUD_MSG_W, "'%s' is %d lines, widest %d px, line is %d", b,
                      lines, lw, HUD_MSG_W);
            CHECK(strlen(b) < 40u);   // FlightMsg.text
            CHECK(strstr(b, "GOAL") != NULL);
            tested++;
        }
    }
    CHECK(tested > 30);
}

// Wording: the goal says what is asked, not just a body name after a verb. Every goal x body: the
// body's own name (upper case) is in the text, and the verb phrase is the one for that kind.
TEST(flighthud_goal_wording) {
    static const char *const verb[GOAL_KINDS] = { "ORBIT ", "LAND ", "FLAG ", "SEND FROM ", "HOME FROM ",
                                                  "SPLASH ", "DOCK NEAR ", "", "DRIVE ON " };
    static World gw;
    char b[64], up[32];
    int tested = 0;
    bodies_init();
    for (int body = 0; body < BODY_COUNT; body++) {
        unsigned mask = goals_possible(body);
        int i;
        for (i = 0; g_bodies[body].name[i] && i < 31; i++) {
            char ch = g_bodies[body].name[i];
            up[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
        }
        up[i] = 0;
        for (int k = 0; k < GOAL_KINDS; k++) {
            WorldEvent ev;
            char want[64];
            if (!((mask >> k) & 1u)) continue;
            memset(&ev, 0, sizeof ev);
            ev.type = EV_GOAL;
            ev.part = body;
            ev.size = (float)k;
            CHECK(flight_event_text(&gw, &ev, -1, b, sizeof b) == 1);
            if (k == GOAL_ALT) { CHECK(strcmp(b, "GOAL: REACH SPACE") == 0); tested++; continue; }
            snprintf(want, sizeof want, "GOAL: %s%s", verb[k], up);
            CHECK_MSG(strcmp(b, want) == 0, "goal %d on %s reads '%s', want '%s'", k, up, b, want);
            tested++;
        }
    }
    CHECK(tested > 30);
}
