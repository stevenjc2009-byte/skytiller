// test_audit_auui3.c - UI audit checks (agent -auui3): the HUD resource gauge choice, text fitting (dock list reasons,
// launch-site names), the debug menu teleport mode, "any button", the map's pan / nearest-node / hulk rules and
// the CONTINUE save order. All helpers are header-only (source/game is not host-compiled).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "../source/core/siteui.h"
#include "../source/game/continue_pick.h"
#include "../source/game/debugmenu_sel.h"
#include "../source/game/hud_resgauge.h"
#include "../source/game/input_act.h"
#include "../source/game/mapview_rules.h"
#include "../source/game/mapview_touch.h"
#include "../source/game/ui_fit.h"
#include "../source/sim/bodies.h"
#include "../source/sim/craft.h"

// ---------- HUD gauge: GAS or ORE ----------

TEST(auui3_hud_one_resource_is_shown_as_before) {
    CHECK(hrg_pick(1, 0, 0, 0) == HRG_GAS);
    CHECK(hrg_pick(1, 0, 1, 1) == HRG_GAS);
    CHECK(hrg_pick(0, 1, 0, 0) == HRG_ORE);
    CHECK(hrg_pick(0, 1, 1, 1) == HRG_ORE);
    CHECK(hrg_pick(0, 0, 1, 1) == HRG_NONE);
}

TEST(auui3_hud_both_follow_the_activity) {
    CHECK(hrg_pick(1, 1, 0, 0) == HRG_GAS);   // both idle: the flight resource
    CHECK(hrg_pick(1, 1, 1, 0) == HRG_GAS);   // ion burning
    CHECK(hrg_pick(1, 1, 0, 1) == HRG_ORE);   // drill running or just stopped
    CHECK(hrg_pick(1, 1, 1, 1) == HRG_GAS);   // burning while drilling: never hide the thing that drains
}

TEST(auui3_hud_drill_hold_time) {
    CHECK(!hrg_recent(1000, -1, HRG_HOLD_FRAMES));
    CHECK(!hrg_recent(5, -1, HRG_HOLD_FRAMES));      // never run, early in the flight: not recent either
    CHECK(hrg_recent(1000, 1000, HRG_HOLD_FRAMES));
    CHECK(hrg_recent(1000 + HRG_HOLD_FRAMES - 1, 1000, HRG_HOLD_FRAMES));
    CHECK(!hrg_recent(1000 + HRG_HOLD_FRAMES, 1000, HRG_HOLD_FRAMES));
    CHECK(!hrg_recent(10, 1000, HRG_HOLD_FRAMES));   // the frame counter restarted (new flight): not recent
    CHECK(hrg_recent(1029, 1000, HRG_BURN_FRAMES) && !hrg_recent(1030, 1000, HRG_BURN_FRAMES));
}

// ---------- text fitting ----------

TEST(auui3_fit_clip_whole_words) {
    char b[40];
    CHECK(uif_clip(b, sizeof b, "THIS IS THE FLYING CRAFT", 22) == 18 && strcmp(b, "THIS IS THE FLYING") == 0);
    CHECK(uif_clip(b, sizeof b, "NO FUEL", 22) == 7 && strcmp(b, "NO FUEL") == 0);
    CHECK(uif_clip(b, sizeof b, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 10) == 10 && strcmp(b, "ABCDEFGHIJ") == 0);   // one long word
    CHECK(uif_clip(b, sizeof b, "AB   CDEFGH", 4) == 2 && strcmp(b, "AB") == 0);                      // no trailing spaces
    CHECK(uif_clip(b, sizeof b, "HELLO WORLD", 5) == 5 && strcmp(b, "HELLO") == 0);                   // cut exactly at a space
    CHECK(uif_clip(b, sizeof b, "HELLO", 0) == 0 && b[0] == 0);
    CHECK(uif_clip(b, 4, "ABCDEFG", 99) == 3 && strcmp(b, "ABC") == 0);                               // never past cap
    CHECK(uif_clip(b, 0, "ABC", 5) == 0);
}

// Every reason string dockap_qual.c can return must fit a dock list row (text at x+4, scroll bar at x+141 = 137 px).
TEST(auui3_fit_dock_reasons_fit_the_row) {
    FILE *f = fopen("source/sim/dockap_qual.c", "r");
    char line[512], out[64];
    int found = 0, over = 0, budget = uif_letters(137.0f);
    CHECK(budget == 22);
    CHECK(f != NULL);
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while ((p = strstr(p, "return \"")) != NULL) {
            char *q, *e;
            p += 8;
            q = p;
            e = strchr(q, '"');
            if (!e) break;
            if (e - q > 0 && e - q < 60) {
                char s[64];
                memcpy(s, q, (size_t)(e - q));
                s[e - q] = 0;
                found++;
                if ((int)strlen(s) > budget) over++;
                uif_clip(out, sizeof out, s, budget);
                CHECK_MSG((int)strlen(out) <= budget && out[0] != 0, "reason '%s' clips to '%s'", s, out);
                CHECK_MSG(strncmp(s, out, strlen(out)) == 0, "clip of '%s' is not a prefix: '%s'", s, out);
            }
            p = e + 1;
        }
    }
    fclose(f);
    CHECK_MSG(found >= 10, "only %d reason strings found: the scan lost them", found);
    CHECK_MSG(over >= 1, "no reason is over %d letters: the clip is not needed any more (found %d)", budget, found);
}

// Launch-site names: neighbouring berths alternate rows, a name may be 2 pitches wide less 2 px.
TEST(auui3_fit_site_names_never_overlap) {
    static const float heights[] = { 0.0f, 20.0f, 60.0f, 95.0f, 150.0f, 250.0f, 400.0f, 1000.0f };
    size_t h;
    for (h = 0; h < sizeof heights / sizeof heights[0]; h++) {
        SiteStrip s;
        int a, b;
        float pitch;
        siteui_strip(heights[h], &s);
        pitch = s.x[1] - s.x[0];
        for (a = 0; a < SU_BERTHS; a++)
            for (b = a + 1; b < SU_BERTHS; b++) {
                float wa = (float)(uif_name_letters(pitch) * UIF_LETTER_PX), wb = wa;
                float la = s.x[a] - wa * 0.5f, ra = s.x[a] + wa * 0.5f, lb = s.x[b] - wb * 0.5f, rb = s.x[b] + wb * 0.5f;
                int overlapX = !(ra <= lb || rb <= la);
                int sameRow = uif_stagger_row(a) == uif_stagger_row(b);
                CHECK_MSG(!(overlapX && sameRow), "h %.0f berths %d,%d: names collide (pitch %.1f, %d letters)",
                          (double)heights[h], a, b, (double)pitch, uif_name_letters(pitch));
            }
    }
    CHECK(UIF_STAGGER_PX >= 8.0f);   // FONT_SMALL_H: two rows do not touch
    CHECK(uif_name_letters(80.0f) >= 12);
}

// ---------- debug menu: teleport mode ----------

TEST(auui3_debugmenu_mode_never_rests_on_a_greyed_land) {
    int m;
    for (m = 0; m < DBGS_MODES; m++) {
        CHECK(dbgs_fix_mode(m, 1) == m);
        CHECK(dbgs_fix_mode(m, 0) == (m == DBGS_LAND ? DBGS_ORBIT : m));
    }
    CHECK(dbgs_fix_mode(-1, 1) == DBGS_ORBIT);
    CHECK(dbgs_fix_mode(DBGS_MODES, 1) == DBGS_ORBIT);
}

TEST(auui3_debugmenu_step_skips_land_without_a_surface) {
    CHECK(dbgs_step_mode(DBGS_ORBIT, 1, 1) == DBGS_LAND);
    CHECK(dbgs_step_mode(DBGS_ORBIT, 1, 0) == DBGS_VIEW);
    CHECK(dbgs_step_mode(DBGS_VIEW, -1, 0) == DBGS_ORBIT);
    CHECK(dbgs_step_mode(DBGS_VIEW, 1, 0) == DBGS_ORBIT);
    CHECK(dbgs_step_mode(DBGS_ORBIT, -1, 0) == DBGS_VIEW);
    CHECK(dbgs_step_mode(DBGS_ORBIT, -1, 1) == DBGS_VIEW);
}

TEST(auui3_debugmenu_row_look) {
    CHECK(dbgs_row_look(0, 0) == 0);
    CHECK(dbgs_row_look(0, 1) == 1);
    CHECK(dbgs_row_look(1, 0) == 2);
    CHECK(dbgs_row_look(1, 1) == 2);
}

// ---------- any button ----------

TEST(auui3_input_any_button_is_the_14_physical_buttons) {
    const unsigned keyTouch = 1u << 20;
    int b, n = 0;
    for (b = 0; b < 32; b++) {
        unsigned bit = 1u << b;
        int phys = b <= 11 || b == 14 || b == 15;
        CHECK_MSG(ia_button_down(bit) == phys, "bit %d: %d, want %d", b, ia_button_down(bit), phys);
        if (ia_button_down(bit)) n++;
        if (b >= 24) CHECK_MSG(!ia_button_down(bit), "stick bit %d counted as a button", b);
        if (b >= 24) CHECK((bit & ~keyTouch) != 0);   // the old test (~KEY_TOUCH) did count it
    }
    CHECK(n == 14);
    CHECK(!ia_button_down(keyTouch));
    CHECK(!ia_button_down(0));
    CHECK(ia_button_down(0xF0000000u | 1u));
}

// ---------- map rules ----------

TEST(auui3_map_hulk_is_debris_or_wreck) {
    static Craft c;
    memset(&c, 0, sizeof c);
    c.kind = CRAFT_ROCKET;
    CHECK(!mvr_is_hulk(&c));
    c.destroyedFlag = 1;
    CHECK(mvr_is_hulk(&c));
    c.destroyedFlag = 0;
    c.kind = CRAFT_DEBRIS;
    CHECK(mvr_is_hulk(&c));
    c.kind = CRAFT_ASTRONAUT;
    CHECK(!mvr_is_hulk(&c));
}

TEST(auui3_map_pan_limit_covers_the_system) {
    double lim = mvr_pan_limit(), far = 0.0;
    int i;
    for (i = 1; i < BODY_COUNT; i++) {
        double r = g_bodies[i].orbitRadius;
        int p = g_bodies[i].parent;
        while (p > 0) { r += g_bodies[p].orbitRadius; p = g_bodies[p].parent; }
        if (r > far) far = r;
    }
    CHECK_NEAR(mvr_system_radius(), far, 1.0);       // moons (Titan round Saturn) included
    CHECK(far > 7e10);   // Saturn (7.2e10 m) + Titan
    CHECK_MSG(lim >= far * 1.4 && lim <= far * 1.6, "limit %g for a system of %g", lim, far);
    CHECK_MSG(lim > 1e11 && lim < 1e12, "limit %g", lim);
}

TEST(auui3_map_pan_clamp) {
    double lim = 1000.0;
    Vec2d c;
    c = mvr_clamp_centre(v2d(300.0, -400.0), lim);       // inside: untouched
    CHECK(c.x == 300.0 && c.y == -400.0);
    c = mvr_clamp_centre(v2d(1000.0, 0.0), lim);         // exactly on the limit: untouched
    CHECK(c.x == 1000.0 && c.y == 0.0);
    c = mvr_clamp_centre(v2d(6000.0, -8000.0), lim);     // outside: on the limit, same direction
    CHECK_NEAR(c.x, 600.0, 1e-9);
    CHECK_NEAR(c.y, -800.0, 1e-9);
    c = mvr_clamp_centre(c, lim);                        // idempotent
    CHECK_NEAR(c.x, 600.0, 1e-9);
    c = mvr_clamp_centre(v2d(NAN, 5.0), lim);            // not a number: the Sun
    CHECK(c.x == 0.0 && c.y == 0.0);
    c = mvr_clamp_centre(v2d(INFINITY, 5.0), lim);
    CHECK(c.x == 0.0 && c.y == 0.0);
    c = mvr_clamp_centre(v2d(0.0, 0.0), lim);
    CHECK(c.x == 0.0 && c.y == 0.0);
}

TEST(auui3_map_scale_clamp_nan) {
    CHECK(mv_scale_clamp(NAN) == MV_SCALE_MIN);
    CHECK(mv_scale_clamp(-NAN) == MV_SCALE_MIN);
    CHECK(mv_scale_clamp(INFINITY) == MV_SCALE_TOP);
    CHECK(mv_scale_clamp(-INFINITY) == MV_SCALE_MIN);
    CHECK(mv_scale_clamp(1e-3) == 1e-3 || mv_scale_clamp(1e-3) == MV_SCALE_MIN);
}

TEST(auui3_map_nearest_node) {
    double d[4];
    d[0] = 11.0; d[1] = 5.0; d[2] = 8.0; d[3] = INFINITY;
    CHECK(mvr_nearest(d, 4, 12.0) == 1);                 // the old loop took 0
    d[1] = 12.0;
    CHECK(mvr_nearest(d, 4, 12.0) == 2);                 // 12.0 is not under the reach
    d[0] = d[1] = d[2] = 9.0;
    CHECK(mvr_nearest(d, 4, 12.0) == 0);                 // tie: the earlier one, every time
    d[0] = d[1] = d[2] = 13.0;
    CHECK(mvr_nearest(d, 4, 12.0) == -1);
    d[0] = NAN; d[1] = 7.0;
    CHECK(mvr_nearest(d, 2, 12.0) == 1);                 // NaN is never nearest
    CHECK(mvr_nearest(d, 0, 12.0) == -1);
}

// ---------- CONTINUE: which save first ----------

static int all_slots_once(const int *o, int n) {
    int seen[CP_SLOTS] = { 0 }, i;
    if (n != CP_SLOTS) return 0;
    for (i = 0; i < n; i++) {
        if (o[i] < 0 || o[i] >= CP_SLOTS || seen[o[i]]) return 0;
        seen[o[i]] = 1;
    }
    return 1;
}

TEST(auui3_continue_order_lists_every_slot_once) {
    int out[CP_SLOTS], mru[3] = { 4, 9, 4 };
    int n = cp_order(NULL, 0, out);
    CHECK(all_slots_once(out, n));
    CHECK(out[0] == CP_AUTO && out[1] == CP_QUICK && out[2] == 0 && out[10] == 8);   // no list: AUTO, QUICK, 0..8
    n = cp_order(mru, 3, out);
    CHECK(all_slots_once(out, n));
    CHECK(out[0] == 4 && out[1] == 9);                   // the list first, the repeat dropped
    {
        int bad[5] = { -1, 99, 10, 10, 2 };
        n = cp_order(bad, 5, out);
        CHECK(all_slots_once(out, n));
        CHECK(out[0] == 10 && out[1] == 2);
    }
}

TEST(auui3_continue_touch_moves_to_front) {
    int mru[CP_SLOTS] = { 4, 9, 1 }, n = 3;
    n = cp_touch(mru, n, 9);
    CHECK(n == 3 && mru[0] == 9 && mru[1] == 4 && mru[2] == 1);
    n = cp_touch(mru, n, 7);
    CHECK(n == 4 && mru[0] == 7 && mru[1] == 9 && mru[3] == 1);
    n = cp_touch(mru, n, 99);                            // not a slot: no change
    CHECK(n == 4 && mru[0] == 7);
    n = cp_touch(mru, n, -1);
    CHECK(n == 4 && mru[0] == 7);
    {
        int full[CP_SLOTS], i, k = CP_SLOTS;
        for (i = 0; i < CP_SLOTS; i++) full[i] = i;
        k = cp_touch(full, k, 5);
        CHECK(k == CP_SLOTS && full[0] == 5 && all_slots_once(full, k));
    }
}

TEST(auui3_continue_text_round_trip_and_garbage) {
    int mru[CP_SLOTS], back[CP_SLOTS], n;
    char t[64];
    mru[0] = 9; mru[1] = 2; mru[2] = 0;
    CHECK(cp_format(mru, 3, t, sizeof t) > 0);
    CHECK(strcmp(t, "SKYR1 9 2 0\n") == 0);
    n = cp_parse(t, back);
    CHECK(n == 3 && back[0] == 9 && back[1] == 2 && back[2] == 0);
    CHECK(cp_parse("", back) == 0);
    CHECK(cp_parse(NULL, back) == 0);
    CHECK(cp_parse("SKYR2 1 2", back) == 0);             // another version: ignored, the default order applies
    CHECK(cp_parse("garbage 1 2", back) == 0);
    n = cp_parse("SKYR1 3 3 99 x 4", back);              // repeat and out-of-range dropped, stops at the first non-number
    CHECK(n == 1 && back[0] == 3);
    n = cp_parse("SKYR1 1 2 3 4 5 6 7 8 9 10 0 1 2 3", back);   // never more than CP_SLOTS
    CHECK(n == CP_SLOTS && all_slots_once(back, n));
    CHECK(cp_parse("SKYR1 999999999999999", back) == 0);
    CHECK(cp_format(mru, 3, t, 4) == 0);                 // buffer too small: nothing
    CHECK(cp_format(mru, 3, t, 10) == 0 || strlen(t) < 10);
}

TEST(auui3_continue_merge_run_saves_lead) {
    int run[2] = { 5, 9 }, file[4] = { 9, 2, 5, 0 }, out[CP_SLOTS], n;
    n = cp_merge(run, 2, file, 4, out);
    CHECK(n == 4 && out[0] == 5 && out[1] == 9 && out[2] == 2 && out[3] == 0);
    n = cp_merge(NULL, 0, file, 4, out);
    CHECK(n == 4 && out[0] == 9 && out[3] == 0);
    n = cp_merge(run, 2, NULL, 0, out);
    CHECK(n == 2 && out[0] == 5);
    {
        int junk[3] = { -4, 77, 5 };
        n = cp_merge(junk, 3, junk, 3, out);
        CHECK(n == 1 && out[0] == 5);
    }
}
