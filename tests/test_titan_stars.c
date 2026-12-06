// test_titan_stars.c - no stars under Titan's thick haze (ASK-A4); other skies unchanged.
#include "t.h"
#include "render/planetdraw_int.h"
#include "sim/atmo.h"

TEST(titan_stars_hidden_by_haze) {
    int i;
    for (i = 0; i <= 10; i++) {
        float night = 0.1f * (float)i;
        // on the ground and low in the air: none, day or night
        CHECK_MSG(pd_star_alpha(BODY_TITAN, 0.0f, night) == 0.0f, "ground, night %.1f", (double)night);
        CHECK(pd_star_alpha(BODY_TITAN, 0.5f, night) == 0.0f);
        CHECK(pd_star_alpha(BODY_TITAN, 0.75f, night) == 0.0f);
        // above the air: the same as anywhere else
        CHECK(pd_star_alpha(BODY_TITAN, 1.0f, night) == pd_star_alpha(BODY_MOON, 1.0f, night));
    }
    // fades in going up, never back down
    for (i = 1; i <= 100; i++)
        CHECK(pd_star_alpha(BODY_TITAN, 0.01f * (float)i, 1.0f) >= pd_star_alpha(BODY_TITAN, 0.01f * (float)(i - 1), 1.0f));
    // a real night on the ground at Titan, from the air model: still none
    CHECK(pd_star_alpha(BODY_TITAN, atmo_sky_t(BODY_TITAN, 100.0), 1.0f) == 0.0f);
}

TEST(titan_stars_other_skies_unchanged) {
    // Earth and Mars at night on the ground still show stars; Earth's blue day sky does not
    CHECK(pd_star_alpha(BODY_EARTH, 0.0f, 1.0f) > 0.9f);
    CHECK(pd_star_alpha(BODY_MARS, 0.1f, 1.0f) > 0.9f);
    CHECK(pd_star_alpha(BODY_EARTH, 0.0f, 0.0f) == 0.0f);
    CHECK(pd_star_alpha(BODY_EARTH, 1.0f, 0.0f) == 1.0f);   // space
}
