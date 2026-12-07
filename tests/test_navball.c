// test_navball.c - the attitude ball maths, the velocity arrow placement and smoothing, and the
// two settings that switch them (NAVBALL, VELOCITY ARROW).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "t.h"
#include "core/navball_logic.h"
#include "core/settings_text.h"
#include "core/velarrow_logic.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   // float values go straight into CHECK_MSG
#define PI_F 3.14159265f
#define CX 200.0f
#define CY 120.0f

static void place(float ang, float *x, float *y) {
    velarrow_place(ang, CX, CY, VELARROW_L, VELARROW_T, VELARROW_R, VELARROW_B, x, y);
}

// ---- ball --------------------------------------------------------------------------------------

TEST(navball_wrap_range) {
    CHECK_NEAR(nb_wrap(0.0f), 0.0, 1e-6);
    CHECK_NEAR(nb_wrap(3.0f * PI_F), PI_F, 1e-4);
    CHECK_NEAR(nb_wrap(-PI_F), PI_F, 1e-4);          // (-pi, pi]: -pi is pi
    CHECK_NEAR(nb_wrap(2.0f * PI_F + 0.5f), 0.5, 1e-4);
    CHECK_NEAR(nb_wrap(-2.0f * PI_F - 0.5f), -0.5, 1e-4);
    CHECK(nb_wrap(NAN) == 0.0f);
}

TEST(navball_marker_is_relative_to_the_nose) {
    // nose 30 degrees left of up (rot = +30), prograde straight up (0): the marker is 30 degrees
    // to the RIGHT of the nose = ball angle -30 degrees
    float rot = 30.0f * PI_F / 180.0f;
    CHECK_NEAR(nb_ball_angle(0.0f, rot), -rot, 1e-5);
    CHECK_NEAR(nb_ball_angle(rot, rot), 0.0, 1e-6);                 // flying nose first: at the top
    CHECK_NEAR(fabsf(nb_ball_angle(rot + PI_F, rot)), PI_F, 1e-4);  // retrograde: at the bottom
    // and the dial's own convention: ball angle +90 degrees = the left of the screen
    float x, y;
    nb_point(100.0f, 100.0f, PI_F * 0.5f, 10.0f, &x, &y);
    CHECK_NEAR(x, 90.0, 1e-3);
    CHECK_NEAR(y, 100.0, 1e-3);
    nb_point(100.0f, 100.0f, 0.0f, 10.0f, &x, &y);
    CHECK_NEAR(x, 100.0, 1e-3);
    CHECK_NEAR(y, 90.0, 1e-3);                                      // 0 = top (y down)
}

TEST(navball_vec_angle_matches_the_world_convention) {
    CHECK_NEAR(nb_vec_angle(0.0, 5.0), 0.0, 1e-6);                  // +y = angle 0
    CHECK_NEAR(nb_vec_angle(-5.0, 0.0), PI_F * 0.5, 1e-5);          // -x = +90 (CCW from +y)
    CHECK_NEAR(nb_vec_angle(5.0, 0.0), -PI_F * 0.5, 1e-5);
}

TEST(navball_pitch_degrees) {
    float up = 0.7f;                                               // some local up
    CHECK_NEAR(nb_pitch_deg(up, up), 90.0, 1e-3);                   // nose up
    CHECK_NEAR(nb_pitch_deg(up + PI_F * 0.5f, up), 0.0, 1e-3);      // level (to the left)
    CHECK_NEAR(nb_pitch_deg(up - PI_F * 0.5f, up), 0.0, 1e-3);      // level (to the right)
    CHECK_NEAR(nb_pitch_deg(up + PI_F, up), -90.0, 1e-3);           // nose down
    CHECK_NEAR(nb_pitch_deg(up + PI_F * 0.25f, up), 45.0, 1e-3);
    CHECK_NEAR(nb_pitch_deg(up - PI_F * 0.75f, up), -45.0, 1e-3);
}

TEST(navball_sky_sits_on_the_up_side) {
    // nose 90 left of up: up is 90 to the RIGHT of the nose (-pi/2); the ground half starts a
    // quarter turn from there, at 0, and runs round by pi (the half that holds the bottom, +pi)
    float rot = PI_F * 0.5f, upBall = nb_ball_angle(0.0f, rot);
    CHECK_NEAR(upBall, -PI_F * 0.5f, 1e-5);
    CHECK_NEAR(nb_ground_start(upBall), 0.0, 1e-5);
}

// ---- arrow placement --------------------------------------------------------------------------

TEST(velarrow_rising_straight_up_is_top_centre) {
    float x, y;
    place(0.0f, &x, &y);
    CHECK_NEAR(x, CX, 1e-3);
    CHECK_NEAR(y, VELARROW_T, 1e-3);
}

TEST(velarrow_falling_is_at_the_bottom) {
    float x, y;
    place(PI_F, &x, &y);
    CHECK_NEAR(x, CX, 1e-2);
    CHECK_NEAR(y, VELARROW_B, 1e-3);
}

TEST(velarrow_sideways_is_on_that_side) {
    float x, y;
    place(PI_F * 0.5f, &x, &y);        // moving to the screen's left
    CHECK_NEAR(x, VELARROW_L, 1e-3);
    CHECK_NEAR(y, CY, 1e-2);
    place(-PI_F * 0.5f, &x, &y);
    CHECK_NEAR(x, VELARROW_R, 1e-3);
    CHECK_NEAR(y, CY, 1e-2);
}

TEST(velarrow_always_on_the_track_and_never_jumps) {
    float px = 0.0f, py = 0.0f, worst = 0.0f;
    int i;
    for (i = 0; i <= 360; i++) {
        float x, y, a = (float)i * PI_F / 180.0f;
        place(a, &x, &y);
        CHECK_MSG(x >= VELARROW_L - 0.01f && x <= VELARROW_R + 0.01f && y >= VELARROW_T - 0.01f &&
                      y <= VELARROW_B + 0.01f,
                  "%d deg: %.1f %.1f off the track", i, x, y);
        // on the border of the track, not inside it
        CHECK_MSG(fabsf(x - VELARROW_L) < 0.02f || fabsf(x - VELARROW_R) < 0.02f || fabsf(y - VELARROW_T) < 0.02f ||
                      fabsf(y - VELARROW_B) < 0.02f,
                  "%d deg: %.1f %.1f inside", i, x, y);
        if (i > 0) {
            float d = hypotf(x - px, y - py);
            if (d > worst) worst = d;
        }
        px = x;
        py = y;
    }
    CHECK_MSG(worst < 4.0f, "largest step per degree: %.2f px", worst);
    // a full turn comes back to where it started
    {
        float x0, y0, x1, y1;
        place(0.0f, &x0, &y0);
        place(2.0f * PI_F, &x1, &y1);
        CHECK_NEAR(x0, x1, 0.01);
        CHECK_NEAR(y0, y1, 0.01);
    }
}

TEST(velarrow_falling_slides_down_the_side_it_leans_to) {
    // from straight up, turning left through 90 to straight down: it travels down the LEFT side
    float x, y, lastY = 0.0f;
    int i;
    place(PI_F * 0.5f, &x, &y);
    lastY = y;
    for (i = 90; i <= 180; i += 5) {
        place((float)i * PI_F / 180.0f, &x, &y);
        CHECK_MSG(y >= lastY - 0.01f, "%d deg: y %.1f went back up from %.1f", i, y, lastY);
        CHECK(x <= CX + 0.01f);
        lastY = y;
    }
}

TEST(velarrow_screen_angle_says_which_side) {
    // camera not turned: world +x lands to the RIGHT of straight up (negative = right)
    CHECK_NEAR(velarrow_screen_angle(5.0, 0.0, 0.0f), -PI_F * 0.5, 1e-5);
    CHECK_NEAR(velarrow_screen_angle(0.0, 5.0, 0.0f), 0.0, 1e-6);
    CHECK_NEAR(fabsf(velarrow_screen_angle(0.0, -5.0, 0.0f)), PI_F, 1e-5);
    // camera turned a quarter turn (its up is world -x): velocity along -x is straight up
    CHECK_NEAR(velarrow_screen_angle(-5.0, 0.0, PI_F * 0.5f), 0.0, 1e-5);
    {   // so a velocity to the right on the screen puts the arrow at the right edge
        float x, y;
        place(velarrow_screen_angle(5.0, 0.0, 0.0f), &x, &y);
        CHECK(x > CX);
    }
}

// ---- arrow smoothing --------------------------------------------------------------------------

TEST(velarrow_hidden_when_slow_or_landed_with_a_margin) {
    VelArrow s;
    memset(&s, 0, sizeof s);
    CHECK(velarrow_step(&s, 0.0, 0.5, 0.0f, 0, 1, 1.0f / 60.0f) == 0);   // 0.5 m/s: too slow to show
    CHECK(velarrow_step(&s, 0.0, 5.0, 0.0f, 1, 1, 1.0f / 60.0f) == 0);   // landed
    CHECK(velarrow_step(&s, 0.0, 5.0, 0.0f, 0, 1, 1.0f / 60.0f) == 1);
    CHECK(velarrow_step(&s, 0.0, 0.85, 0.0f, 0, 1, 1.0f / 60.0f) == 1);  // between the two limits: stays
    CHECK(velarrow_step(&s, 0.0, 0.6, 0.0f, 0, 1, 1.0f / 60.0f) == 0);
    CHECK(velarrow_step(&s, 0.0, 0.85, 0.0f, 0, 1, 1.0f / 60.0f) == 0);  // and does not flicker back on
    CHECK(velarrow_step(&s, 0.0, 1.5, 0.0f, 0, 1, 1.0f / 60.0f) == 1);
    CHECK(velarrow_step(&s, (double)NAN, 1.5, 0.0f, 0, 1, 1.0f / 60.0f) == 0);
}

TEST(velarrow_first_frame_snaps_then_follows) {
    VelArrow s;
    int i;
    memset(&s, 0, sizeof s);
    CHECK(velarrow_step(&s, -10.0, 0.0, 0.0f, 0, 7, 1.0f / 60.0f));   // moving left: +90
    CHECK_NEAR(s.ang, PI_F * 0.5, 1e-5);                              // snapped at once
    for (i = 0; i < 6; i++) velarrow_step(&s, 0.0, 10.0, 0.0f, 0, 7, 1.0f / 60.0f);   // now straight up
    CHECK_MSG(s.ang > 0.2f && s.ang < PI_F * 0.5f, "after 6 frames %.3f: not eased", s.ang);
    for (i = 0; i < 120; i++) velarrow_step(&s, 0.0, 10.0, 0.0f, 0, 7, 1.0f / 60.0f);
    CHECK_NEAR(s.ang, 0.0, 0.01);
    velarrow_step(&s, -10.0, 0.0, 0.0f, 0, 8, 1.0f / 60.0f);          // another craft: snaps
    CHECK_NEAR(s.ang, PI_F * 0.5, 1e-5);
}

TEST(velarrow_smoothing_takes_the_short_way_over_plus_minus_180) {
    VelArrow s;
    int i;
    memset(&s, 0, sizeof s);
    velarrow_step(&s, 1.0, -10.0, 0.0f, 0, 1, 1.0f / 60.0f);          // down and a little right: -170ish
    {
        float start = s.ang;
        CHECK(start < -2.5f);
        for (i = 0; i < 4; i++) {
            float prev = s.ang;
            velarrow_step(&s, -1.0, -10.0, 0.0f, 0, 1, 1.0f / 60.0f);  // now down and a little left: +170ish
            // it crosses the bottom (+-180), not the top: it never passes through |ang| < 2
            CHECK_MSG(fabsf(s.ang) > 2.5f, "frame %d: %.3f swept through the top", i, s.ang);
            (void)prev;
        }
    }
}

TEST(velarrow_smoothing_is_the_same_at_30_and_60_fps) {
    VelArrow a, b;
    int i;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    velarrow_step(&a, -10.0, 0.0, 0.0f, 0, 1, 1.0f / 60.0f);
    velarrow_step(&b, -10.0, 0.0, 0.0f, 0, 1, 1.0f / 30.0f);
    for (i = 0; i < 30; i++) velarrow_step(&a, 0.0, 10.0, 0.0f, 0, 1, 1.0f / 60.0f);   // half a second
    for (i = 0; i < 15; i++) velarrow_step(&b, 0.0, 10.0, 0.0f, 0, 1, 1.0f / 30.0f);
    CHECK_MSG(fabsf(a.ang - b.ang) < 0.002f, "60 fps %.4f, 30 fps %.4f", a.ang, b.ang);
}

// ---- settings ---------------------------------------------------------------------------------

TEST(navball_settings_old_file_keeps_both_on) {
    Settings s;
    memset(&s, 0, sizeof s);   // game_init: zeros, then the file
    settings_parse("showFps 1\nfpsMode 30\ninvertRotate 0\ndebugMenu 1\nsoundVol 3\nmusicVol 9\nnoShake 0\n", &s);
    CHECK(s.noNavball == 0 && s.noVelArrow == 0);   // zero = shown: both stay ON
    CHECK(s.showFps == 1 && s.fpsMode == 30 && s.soundVol == 3 && s.musicVol == 9);
}

TEST(navball_settings_round_trip_and_keys) {
    int mask;
    for (mask = 0; mask < 4; mask++) {
        Settings a, b;
        char buf[320];
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        a.fpsMode = 60; a.soundVol = 7; a.musicVol = 2; a.leftHand = 1; a.dimPanels = 1;
        a.noNavball = mask & 1;
        a.noVelArrow = (mask >> 1) & 1;
        CHECK(settings_format(&a, buf, (int)sizeof buf) > 0);
        settings_parse(buf, &b);
        CHECK_MSG(memcmp(&a, &b, sizeof a) == 0, "mask %d: %s", mask, buf);
        CHECK_MSG(b.noNavball == (mask & 1) && b.noVelArrow == ((mask >> 1) & 1), "mask %d", mask);
        CHECK(strstr(buf, "noNavball ") != NULL && strstr(buf, "noVelArrow ") != NULL);
    }
    {   // the two new switches are independent of each other and of the old ones
        Settings s;
        memset(&s, 0, sizeof s);
        settings_parse("noVelArrow 1\n", &s);
        CHECK(s.noVelArrow == 1 && s.noNavball == 0 && s.noShake == 0 && s.dimPanels == 0);
        settings_parse("noNavball 5\n", &s);   // a damaged value is still just "off"
        CHECK(s.noNavball == 1 && s.noVelArrow == 1);
    }
}

TEST(navball_settings_text_fits_the_save_buffer) {
    // game_settings_save writes into a 256 byte buffer: every field at its widest must still fit
    Settings s;
    char buf[256];
    memset(&s, 0, sizeof s);
    s.showFps = s.invertRotate = s.debugMenu = s.noShake = s.leftHand = s.bigText = s.dimPanels = 1;
    s.noNavball = s.noVelArrow = 1;
    s.fpsMode = 60; s.soundVol = 10; s.musicVol = 10;
    CHECK(settings_format(&s, buf, (int)sizeof buf) > 0);
}
