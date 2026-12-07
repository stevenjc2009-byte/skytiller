// test_mapview.c - pure helpers of the orbital map (source/game/mapview_fmt.h).
#include <math.h>
#include <string.h>
#include "t.h"
#include "../source/game/mapview_fmt.h"
#include "../source/game/mapview_touch.h"
#include "../source/game/mapview_keep.h"

static const char *D(double m) { static char b[32]; mv_fmt_dist(b, sizeof b, m); return b; }
static const char *T(double s) { static char b[32]; mv_fmt_time(b, sizeof b, s); return b; }

TEST(mapview_fmt_dist_no_negative_zero) {
    char b[32];
    mv_fmt_dist(b, sizeof b, -0.3);
    CHECK_MSG(strcmp(b, "0 m") == 0, "got '%s'", b);
    mv_fmt_dist(b, sizeof b, -0.5);
    CHECK_MSG(strcmp(b, "0 m") == 0, "got '%s'", b);
    mv_fmt_dist(b, sizeof b, -2.0);
    CHECK(strcmp(b, "-2 m") == 0);
}

TEST(mapview_fmt_dist_units) {
    CHECK(strcmp(D(0.0), "0 m") == 0);
    CHECK(strcmp(D(999.0), "999 m") == 0);
    CHECK(strcmp(D(1000.0), "1.0 km") == 0);
    CHECK(strcmp(D(12345.0), "12.3 km") == 0);
    CHECK(strcmp(D(250000.0), "250 km") == 0);
    CHECK(strcmp(D(4.0e6), "4000 km") == 0);        // no "Mm": same units as the flight HUD
    CHECK(strcmp(D(1.922e7), "19220 km") == 0);
    CHECK(strcmp(D(1.0e9), "1.00 Gm") == 0);
    CHECK(strcmp(D(3.9e10), "39.00 Gm") == 0);
    CHECK(strcmp(D(-12000.0), "-12.0 km") == 0);
}

TEST(mapview_fmt_dist_rounding_boundaries) {
    CHECK(strcmp(D(999.6), "1.0 km") == 0);          // never "1000 m"
    CHECK(strcmp(D(99960.0), "100 km") == 0);        // never "100.0 km"
    CHECK(strcmp(D(INFINITY), "---") == 0);
    CHECK(strcmp(D(NAN), "---") == 0);
}

TEST(mapview_fmt_time_units) {
    CHECK(strcmp(T(0.0), "0s") == 0);
    CHECK(strcmp(T(45.0), "45s") == 0);
    CHECK(strcmp(T(307.0), "5m 07s") == 0);
    CHECK(strcmp(T(3600.0), "1h 00m") == 0);
    CHECK(strcmp(T(12000.0), "3h 20m") == 0);
    CHECK(strcmp(T(2.0 * 86400.0 + 3.0 * 3600.0 + 100.0), "2d 3h") == 0);
    CHECK(strcmp(T(-1.0), "---") == 0);
    CHECK(strcmp(T(INFINITY), "---") == 0);
}

TEST(mapview_nice_step) {
    CHECK_NEAR(mv_nice_step(1.0), 1.0, 1e-12);
    CHECK_NEAR(mv_nice_step(70.0), 50.0, 1e-9);
    CHECK_NEAR(mv_nice_step(199.0), 100.0, 1e-9);
    CHECK_NEAR(mv_nice_step(200.0), 200.0, 1e-9);
    CHECK_NEAR(mv_nice_step(0.07), 0.05, 1e-12);
    CHECK_NEAR(mv_nice_step(0.0), 0.0, 0.0);
}

TEST(mapview_scale_limits) {
    bodies_init();
    // fitting Earth with its Moon system puts the Moon's orbit inside ~110 px
    {
        double fit = mv_fit_radius(BODY_EARTH);
        CHECK(fit >= g_bodies[BODY_MOON].orbitRadius + g_bodies[BODY_MOON].soi);
        CHECK(mv_fit_radius(BODY_MOON) >= 6.0 * g_bodies[BODY_MOON].radius);
        CHECK(110.0 / fit >= MV_SCALE_MIN);
    }
}

TEST(mapview_cycle_list) {
    int l[BODY_COUNT], n;
    bodies_init();
    n = mv_cycle_list(BODY_EARTH, l);
    CHECK(n == 11);   // Earth, Moon, Sun, 5 more planets and the 3 asteroids
    CHECK(l[0] == BODY_EARTH);
    CHECK(l[1] == BODY_MOON);
    CHECK(l[2] == BODY_SUN);
    n = mv_cycle_list(BODY_MARS, l);
    CHECK(l[0] == BODY_MARS && l[1] == BODY_PHOBOS && l[2] == BODY_DEIMOS && l[3] == BODY_SUN);
    n = mv_cycle_list(BODY_SUN, l);
    CHECK(l[0] == BODY_SUN && n == 10);
    n = mv_cycle_list(BODY_MOON, l);
    CHECK(l[0] == BODY_MOON && l[1] == BODY_EARTH && l[2] == BODY_SUN);
    {   // no duplicates ever
        int home, i, j;
        for (home = 0; home < BODY_COUNT; home++) {
            n = mv_cycle_list(home, l);
            for (i = 0; i < n; i++) for (j = i + 1; j < n; j++) CHECK(l[i] != l[j]);
        }
    }
}

// A planned burn has one name: what the map shows is what the autopilot says, also when the
// first burn of two has been flown and one is left.
TEST(mapview_node_one_name) {
    int done, count, k;
    char b[24], ap[24];
    for (done = 0; done < 4; done++)
        for (count = 1; count <= 4; count++)
            for (k = 0; k < count; k++) {
                int no = mv_node_no(count, done, k);
                if (no > 0) snprintf(ap, sizeof ap, "NODE %d", no);   // autopilot_node.c
                else snprintf(ap, sizeof ap, "NODE");
                mv_fmt_node(b, (int)sizeof b, no);
                CHECK_MSG(strcmp(b, ap) == 0, "map '%s' autopilot '%s'", b, ap);
                CHECK(no == (count + done == 1 ? 0 : done + k + 1));
            }
    mv_fmt_node(b, (int)sizeof b, mv_node_no(1, 1, 0));
    CHECK_MSG(strcmp(b, "NODE 2") == 0, "one of two left: '%s'", b);
    mv_fmt_node(b, (int)sizeof b, mv_node_no(1, 0, 0));
    CHECK_MSG(strcmp(b, "NODE") == 0, "only one: '%s'", b);
}

// What the map keeps on close: the craft held, the zoom and the offset, for the same world only.
static World s_kw;
TEST(mapview_keep_same_craft_same_zoom) {
    MvKeep k;
    Vec2d pan = { 120.0, -40.0 }, none = { 0.0, 0.0 };
    int a, b;
    memset(&s_kw, 0, sizeof s_kw);
    world_init(&s_kw);
    a = 2; b = 5;
    s_kw.crafts[a].alive = 1; s_kw.crafts[a].uid = 7;
    s_kw.crafts[b].alive = 1; s_kw.crafts[b].uid = 9;
    memset(&k, 0, sizeof k);
    CHECK(mvk_follow(&k, &s_kw) == -1);                       // nothing kept yet
    mvk_save(&k, &s_kw, 9, 7, 0.0125f, pan);
    CHECK(mvk_follow(&k, &s_kw) == b);                        // the same craft, found by uid
    CHECK(mvk_find(&s_kw, k.selUid) == a);
    CHECK(k.scale == 0.0125f && k.pan.x == 120.0 && k.pan.y == -40.0);
    mvk_save(&k, &s_kw, 0, 0, 1.0f, none);                    // closed while not holding a craft
    CHECK(mvk_follow(&k, &s_kw) == -1);
    mvk_save(&k, &s_kw, 9, 0, 0.5f, none);
    s_kw.crafts[b].alive = 0;                                 // the craft is gone
    CHECK(mvk_follow(&k, &s_kw) == -1);
    s_kw.crafts[b].alive = 1;
    s_kw.crafts[a].uid = 9;                                   // uid moved to another slot: still found by uid
    s_kw.crafts[b].uid = 3;
    CHECK(mvk_follow(&k, &s_kw) == a);
    mvk_clear(&k);
    CHECK(mvk_follow(&k, &s_kw) == -1);
}

TEST(mapview_keep_not_across_worlds) {
    MvKeep k;
    Vec2d none = { 0.0, 0.0 };
    memset(&s_kw, 0, sizeof s_kw);
    world_init(&s_kw);
    s_kw.crafts[0].alive = 1; s_kw.crafts[0].uid = 1;
    mvk_save(&k, &s_kw, 1, 0, 0.2f, none);
    CHECK(mvk_follow(&k, &s_kw) == 0);
    world_init(&s_kw);                                        // a new game: uids start at 1 again
    s_kw.crafts[0].alive = 1; s_kw.crafts[0].uid = 1;
    CHECK_MSG(mvk_follow(&k, &s_kw) == -1, "a craft of another world was picked up");
}
