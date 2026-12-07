// test_mapbtns.c - the map's buttons (game/mapview_btns.h): the small ZOOM buttons sit on the screen and
// overlap no other map button, in either hand; hold-to-zoom steps.
#include "t.h"
#include "../source/game/mapview_btns.h"

#define SCR_W 320.0f
#define BAR_Y 218.0f   // MV_BAR_Y: the bar along the bottom

static int overlap(int a, int b) {
    return k_btn[a][0] < k_btn[b][0] + k_btn[b][2] && k_btn[b][0] < k_btn[a][0] + k_btn[a][2] &&
           k_btn[a][1] < k_btn[b][1] + k_btn[b][3] && k_btn[b][1] < k_btn[a][1] + k_btn[a][3];
}

TEST(mapbtns_zoom_on_screen) {
    int b;
    for (b = B_ZOUT; b <= B_ZIN; b++) {
        float x = k_btn[b][0], y = k_btn[b][1], w = k_btn[b][2], h = k_btn[b][3];
        CHECK(x >= 0.0f && x + w <= SCR_W && y >= 0.0f && y + h <= BAR_Y);
        CHECK(w >= 20.0f && w <= 24.0f && h >= 20.0f && h <= 24.0f);   // small, still a fingertip
        // LEFT-HANDED mirror: x -> 320 - x - w
        CHECK(SCR_W - x - w >= 0.0f && SCR_W - x >= w);
    }
    CHECK(k_btn[B_ZOUT][0] + k_btn[B_ZOUT][2] <= k_btn[B_ZIN][0]);   // side by side, not touching
}

TEST(mapbtns_zoom_overlaps_nothing) {
    int a, b;
    for (a = B_ZOUT; a <= B_ZIN; a++)
        for (b = 0; b < B_COUNT; b++) {
            if (a == b) continue;
            CHECK_MSG(!overlap(a, b), "zoom button %d overlaps button %d", a, b);
        }
    // under TEAM and MARK, in their column
    CHECK(k_btn[B_ZOUT][1] >= k_btn[B_MARK][1] + k_btn[B_MARK][3]);
    CHECK(k_btn[B_ZIN][0] + k_btn[B_ZIN][2] == k_btn[B_MARK][0] + k_btn[B_MARK][2]);
}

TEST(mapbtns_zoom_hold) {
    float dt = 1.0f / 60.0f, in1 = mvz_factor(1, dt, 1), out1 = mvz_factor(1, dt, -1);
    int f;
    CHECK(in1 > 1.1f && out1 < 0.9f);                       // a tap is a clear step
    CHECK_NEAR(in1 * out1, 1.0f, 1e-5);
    for (f = 2; f <= MVZ_DELAY; f++) CHECK(mvz_factor(f, dt, 1) == 1.0f && mvz_factor(f, dt, -1) == 1.0f);
    CHECK(mvz_factor(MVZ_DELAY + 1, dt, 1) > 1.0f && mvz_factor(MVZ_DELAY + 1, dt, -1) < 1.0f);
    CHECK_NEAR(mvz_factor(MVZ_DELAY + 1, dt, 1), expf(1.5f * dt), 1e-3);   // starts at the L / R keys' rate
    CHECK(mvz_factor(MVZ_DELAY + 60, dt, 1) > mvz_factor(MVZ_DELAY + 1, dt, 1));   // faster the longer held
    CHECK_NEAR(mvz_factor(500, dt, 1), expf(5.5f * dt), 1e-3);                     // capped, as the keys
    CHECK(mvz_factor(0, dt, 1) == 1.0f && mvz_factor(5, dt, 0) == 1.0f);
    {   // two seconds held: in and out end up opposite
        double zi = 1.0, zo = 1.0;
        for (f = 1; f <= 120; f++) { zi *= (double)mvz_factor(f, dt, 1); zo *= (double)mvz_factor(f, dt, -1); }
        CHECK(zi > 20.0);
        CHECK_NEAR(zi * zo, 1.0, 1e-3);
    }
}
