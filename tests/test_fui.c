// test_fui.c - bottom-screen flight HUD helpers in source/game/flight_fmt.c (SAS mode
// names / cycling, RCS deadzone, L/R rotation, gauge formats).
// flight_fmt.c itself is compiled into the test binary by test_flight_hud.c.
#include <math.h>
#include <string.h>
#include "t.h"
#include "game/flight_fmt.h"
#include "sim/resources.h"

TEST(fui_sas_names) {
    CHECK(strcmp(flight_sas_name(SAS_HOLD, 0), "HOLD") == 0);
    CHECK(strcmp(flight_sas_name(SAS_PROGRADE, 0), "PROGRADE") == 0);
    CHECK(strcmp(flight_sas_name(SAS_RETROGRADE, 1), "RETRO") == 0);
    CHECK(strcmp(flight_sas_name(SAS_RADIAL_IN, 1), "R-IN") == 0);
    CHECK(strcmp(flight_sas_name(SAS_RADIAL_OUT, 0), "RADIAL OUT") == 0);
    CHECK(strcmp(flight_sas_name(SAS_SURFACE_UP, 1), "UP") == 0);
    CHECK(strcmp(flight_sas_name(99, 0), "HOLD") == 0);
    CHECK(strcmp(flight_sas_name(-1, 1), "HOLD") == 0);
    for (int m = 0; m < SAS_MODE_COUNT; m++) CHECK(strlen(flight_sas_name(m, 1)) <= 5);
}

TEST(fui_sas_cycle) {
    CHECK(flight_sas_cycle(SAS_HOLD, 1) == SAS_PROGRADE);
    CHECK(flight_sas_cycle(SAS_SURFACE_UP, 1) == SAS_HOLD);
    CHECK(flight_sas_cycle(SAS_HOLD, -1) == SAS_SURFACE_UP);
    CHECK(flight_sas_cycle(SAS_RETROGRADE, -1) == SAS_PROGRADE);
    CHECK(flight_sas_cycle(42, 1) == SAS_PROGRADE);   // junk reads as HOLD
}

TEST(fui_rcs_axis) {
    CHECK(flight_rcs_axis(0.0f) == 0.0f);
    CHECK(flight_rcs_axis(0.15f) == 0.0f);
    CHECK(flight_rcs_axis(-0.1f) == 0.0f);
    CHECK_NEAR(flight_rcs_axis(1.0f), 1.0, 1e-6);
    CHECK_NEAR(flight_rcs_axis(-1.0f), -1.0, 1e-6);
    CHECK_NEAR(flight_rcs_axis(1.4f), 1.0, 1e-6);   // pad slightly over 1: still 1
    CHECK(flight_rcs_axis(0.5f) > 0.0f && flight_rcs_axis(0.5f) < 0.5f);
    CHECK(flight_rcs_axis(-0.5f) < 0.0f);
}

TEST(fui_lr_rot) {
    CHECK(flight_lr_rot(0, 0, 0) == 0.0f);
    CHECK(flight_lr_rot(1, 0, 0) == 1.0f);    // L: nose left = CCW = positive
    CHECK(flight_lr_rot(0, 1, 0) == -1.0f);
    CHECK(flight_lr_rot(1, 1, 0) == 0.0f);
    CHECK(flight_lr_rot(1, 0, 1) == -1.0f);   // invert setting flips it like the circle pad
    // same sense as the circle pad: pad left (-1) turns the nose left too
    CHECK(flight_lr_rot(1, 0, 0) == flight_rot_input(-1.0f, 0));
}

TEST(fui_gauge_formats) {
    char b[16];
    ffmt_mass(b, sizeof b, 850.2);
    CHECK(strcmp(b, "850kg") == 0);
    ffmt_mass(b, sizeof b, 12400.0);
    CHECK(strcmp(b, "12.4t") == 0);
    ffmt_mass(b, sizeof b, 120000.0);
    CHECK(strcmp(b, "120t") == 0);
    ffmt_mass(b, sizeof b, -3.0);
    CHECK(strcmp(b, "0kg") == 0);
    ffmt_mass(b, sizeof b, NAN);
    CHECK(strcmp(b, "0kg") == 0);
    ffmt_ec_rate(b, sizeof b, 1.6);
    CHECK(strcmp(b, "+1.6/s") == 0);
    ffmt_ec_rate(b, sizeof b, -10.0);
    CHECK(strcmp(b, "-10/s") == 0);
    ffmt_ec_rate(b, sizeof b, 0.01);
    CHECK(strcmp(b, "0/s") == 0);
    ffmt_ec_rate(b, sizeof b, -0.04);
    CHECK(strcmp(b, "0/s") == 0);
}
