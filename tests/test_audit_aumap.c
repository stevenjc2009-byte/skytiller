// test_audit_aumap.c - map view logic audit checks (agent -aumap): the CRAFTS list scroll (game/mapview_act.h),
// and the already header-only pick / format / path helpers the map relies on.
// Compile with -DMVA_OLD_GATE to model the OLD call site (scroll upkeep only while a finger is on the list).
#include <math.h>
#include <string.h>
#include "t.h"
#include "../source/game/mapview_act.h"
#include "../source/game/mapview_fmt.h"
#include "../source/game/mapview_geom.h"
#include "../source/game/mapview_pick.h"
#include "../source/game/mapview_touch.h"
#include "../source/sim/bodies.h"

#define ROWS 6
#define RH 14.0f
#define ROW0 110.0f

// One frame of mapview_list.c crafts_update(): touch step, then the scroll upkeep. Returns the picked position.
static int frame(MvaList *s, int n, int sel, int selPos, int own, int down, int held, int ty) {
    int pos = mva_touch(s, n, ROWS, RH, ROW0, own, down && ty >= (int)ROW0 && ty < (int)(ROW0 + RH * ROWS), down, held, ty);
#ifdef MVA_OLD_GATE
    if (!own) return pos;
#endif
    if (pos >= 0) { sel = pos; selPos = pos; }   // the pick selects that craft (list order = craft order here)
    mva_keep(s, n, ROWS, selPos, sel);
    return pos;
}

static int rows_drawn(const MvaList *s, int n) {   // crafts_draw: rows r with top + r < n
    int r, k = 0;
    for (r = 0; r < ROWS && s->top + r < n; r++) k++;
    return k;
}

// The list was scrolled to the bottom of 24 crafts, then most were cleared: a finger-less frame must pull it back.
TEST(aumap_list_shrink_without_touch_still_shows_rows) {
    MvaList s = { 18, 20, 0, 0, 0, 0 };
    frame(&s, 3, 1, 1, 0, 0, 0, 0);
    CHECK_MSG(s.top == 0, "top %d after the list shrank to 3", s.top);
    CHECK_MSG(rows_drawn(&s, 3) == 3, "rows drawn %d of 3", rows_drawn(&s, 3));
}

TEST(aumap_list_clamp_for_0_1_24_rows) {
    int n;
    for (n = 0; n <= 24; n += (n == 1 ? 23 : 1)) {   // 0, 1, 24 and the ones between are cheap; keep all
        int t;
        for (t = -5; t < 40; t++) {
            int c = mva_clamp_top(t, n, ROWS);
            CHECK(c >= 0);
            CHECK(c <= (n > ROWS ? n - ROWS : 0));
        }
    }
    CHECK(mva_clamp_top(7, 0, ROWS) == 0);
    CHECK(mva_clamp_top(7, 1, ROWS) == 0);
    CHECK(mva_clamp_top(99, 24, ROWS) == 18);
}

// The list opens with the selected craft (position 10 of 12) below the six rows, scroll still at 0 from last time.
// What the user sees on the first drawn frame is what a tap must pick.
TEST(aumap_list_open_scrolls_to_selection_before_the_first_tap) {
    MvaList s = { 0, -1, 0, 0, 0, 0 };
    int shown, pos, y;
    frame(&s, 12, 100, 10, 0, 0, 0, 0);               // first frame after opening, no finger
    shown = s.top;                                    // the rows the user now sees
    CHECK_MSG(shown == 5, "top %d, selection 10 must be the last row (top 5)", shown);
    y = (int)(ROW0 + RH * 2.0f + 5.0f);               // aim at the third row on screen
    frame(&s, 12, 100, 10, 1, 1, 1, y);               // touch-down
    frame(&s, 12, 100, 10, 1, 0, 1, y);               // held
    pos = frame(&s, 12, 100, 10, 1, 0, 0, y);         // lift
    CHECK_MSG(pos == shown + 2, "tap picked position %d, the row drawn under the finger was %d", pos, shown + 2);
}

// Dragging down past the top, then back up: the first row of reverse motion scrolls at once (no dead zone).
TEST(aumap_list_drag_past_the_end_reverses_at_once) {
    MvaList s = { 0, 0, 0, 0, 0, 0 };
    int y = 150;
    frame(&s, 12, 1, 0, 1, 1, 1, y);                  // down
    y += 60;                                          // drag far down: wants to go above row 0
    frame(&s, 12, 1, 0, 1, 0, 1, y);
    CHECK(s.top == 0);
    y -= (int)RH + 4;                                 // a row back up (the anchor lags the finger by up to 13 px)
    frame(&s, 12, 1, 0, 1, 0, 1, y);
    CHECK_MSG(s.top == 1, "reversed one row but top is %d", s.top);
}

// A lift that moved the list never picks.
TEST(aumap_list_drag_lift_picks_nothing) {
    MvaList s = { 0, 0, 0, 0, 0, 0 };
    int y = 150, p;
    frame(&s, 12, 1, 0, 1, 1, 1, y);
    frame(&s, 12, 1, 0, 1, 0, 1, y - 40);
    p = frame(&s, 12, 1, 0, 1, 0, 0, y - 40);
    CHECK(p == -1);
}

// A lift below the last row (finger slid off the list) picks nothing; above the list within one row picks the
// row it started from, never a row that is not shown.
TEST(aumap_list_lift_outside_rows) {
    MvaList s = { 0, 0, 0, 0, 0, 0 };
    int p;
    frame(&s, 3, 1, 0, 1, 1, 1, (int)ROW0 + 2 * (int)RH + 3);   // row 2 of 3
    frame(&s, 3, 1, 0, 1, 0, 1, (int)ROW0 + 3 * (int)RH + 3);   // slid down onto the empty row 3
    p = frame(&s, 3, 1, 0, 1, 0, 0, 0);
    CHECK(p == -1);
    frame(&s, 12, 1, 0, 1, 1, 1, (int)ROW0 + 1);
    frame(&s, 12, 1, 0, 1, 0, 1, (int)ROW0 - 5);
    p = frame(&s, 12, 1, 0, 1, 0, 0, 0);
    CHECK(p == 0);
}

// ---------- the header-only helpers the map already has ----------

TEST(aumap_pick_deterministic_and_in_reach) {
    double d[4] = { 20.0, 30.0, 10.0, 12.0 };
    CHECK(mvp_pick(d, 4, MVP_REACH) == 2);            // nearest within reach
    d[0] = 12.0;                                      // an earlier line within MVP_TIE of the nearest wins
    CHECK(mvp_pick(d, 4, MVP_REACH) == 0);
    d[0] = d[1] = d[2] = d[3] = 18.5;                 // all just out of reach
    CHECK(mvp_pick(d, 4, MVP_REACH) == -1);
    d[0] = NAN; d[1] = INFINITY; d[2] = 17.0; d[3] = 17.0;
    CHECK(mvp_pick(d, 4, MVP_REACH) == 2);            // equal distance: the earlier index, every time
    CHECK(mvp_pick(d, 0, MVP_REACH) == -1);           // no lines at all
}

TEST(aumap_fmt_dist_fits_the_map_buffers) {
    char b[24];
    static const double v[] = { 0.0, -0.3, 999.4, 99949.0, -99949.0, -999499e3, 999499e3, 1e12, -1e15, 1e301, NAN, INFINITY };
    size_t i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        mv_fmt_dist(b, (int)sizeof b, v[i]);
        CHECK_MSG(strlen(b) <= 12, "'%s' is %d chars", b, (int)strlen(b));
        mv_fmt_dist(b, 12, v[i]);                     // mapview_info.c has 20 / 32 byte buffers: 11 incl. NUL is the worst here
        CHECK(strlen(b) < 12);
    }
}

TEST(aumap_zoom_clamp_and_keep_ground_have_no_nan) {
    Vec2d r;
    CHECK(mv_scale_clamp(0.0) == MV_SCALE_MIN);
    CHECK(mv_scale_clamp(1e30) == MV_SCALE_TOP);
    CHECK(mv_scale_clamp(-3.0) == MV_SCALE_MIN);
    r = mvg_keep_ground(v2d(0.0, 0.0), 6.371e6, 1e-3, v2d(0.0, 0.0));   // centre of the body, nothing to aim at
    CHECK(isfinite(r.x) && isfinite(r.y));
    r = mvg_keep_ground(v2d(0.0, 0.0), 0.0, 1e-3, v2d(0.0, 0.0));       // zero-size body
    CHECK(isfinite(r.x) && isfinite(r.y));
    r = mvg_keep_ground(v2d(0.0, 0.0), 6.371e6, MV_SCALE_MIN, v2d(1.0, 0.0));
    CHECK(isfinite(r.x) && isfinite(r.y));
}

// Escape and parabolic orbits: the drawn path is the part inside the limit, with finite points and the full sample count.
TEST(aumap_orbit_path_finite_for_escape_and_parabolic) {
    static Vec2d buf[129];
    MvPath p;
    Orbit o;
    double gm = g_bodies[BODY_EARTH].gm, R = g_bodies[BODY_EARTH].radius, r = 1.2 * R, vesc = sqrt(2.0 * gm / r);
    static const double k[] = { 1.0, 1.0000001, 1.001, 1.5, 4.0 };   // 1.0 = exactly parabolic
    size_t i;
    int j;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        double v = vesc * k[i];
        int n;
        CHECK(orbit_from_state(&o, BODY_EARTH, gm, v2d(r, 0.0), v2d(0.0, v), 0.0) == 0);
        n = mvg_path_full(&p, &o, g_bodies[BODY_EARTH].soi, buf, 129);
        CHECK_MSG(n == 129, "k=%g gave %d samples", k[i], n);
        for (j = 0; j < n; j++) CHECK_MSG(isfinite(buf[j].x) && isfinite(buf[j].y), "k=%g sample %d not finite", k[i], j);
    }
}
