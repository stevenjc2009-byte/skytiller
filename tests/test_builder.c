// test_builder.c - host tests for the builder's pure logic (source/game/builder_logic.c).
// test.sh only compiles core/sim/tests, so the module is included directly.
#include <stdio.h>
#include "t.h"
#include "../source/game/builder_logic.c"
#include "../source/sim/blueprint.h"
#include "../source/sim/resources.h"

TEST(builder_cat_parts) {
    int ids[P_COUNT], total = 0, nleg = 0;
    bl_set_legacy(1);                    // LEGACY is hidden unless the debug menu is on (lane-b2 2026-12-07)
    for (int c = 0; c < CAT_COUNT; c++) {
        int n = bl_cat_parts(c, ids, P_COUNT);
        CHECK(n > 0);
        for (int k = 0; k < n; k++) CHECK((int)g_parts[ids[k]].cat == c);
        total += n;
    }
    int nbuild = 0;
    for (int i = 0; i < P_COUNT; i++) nbuild += part_buildable(i);
    CHECK(total == nbuild);              // every buildable part once, astronaut never
    CHECK(!part_buildable(P_ASTRONAUT));
    CHECK(bl_cat_parts(CAT_COMMAND, ids, 2) == 2);  // respects max
    nleg = bl_cat_parts(CAT_LEGACY, ids, P_COUNT);
    bl_set_legacy(0);                    // debug menu off: the legacy parts vanish from the list only
    CHECK(bl_cat_parts(CAT_LEGACY, ids, P_COUNT) == 0);
    total = 0;
    for (int c = 0; c < CAT_COUNT; c++) total += bl_cat_parts(c, ids, P_COUNT);
    CHECK(total == nbuild - nleg);
}

TEST(builder_grid_hit) {
    float x, y, w, h;
    // centre of every cell maps back to itself
    for (int i = 0; i < 7; i++) {
        bl_grid_cell(i, 0.0f, &x, &y, &w, &h);
        CHECK(bl_grid_hit(x + w * 0.5f, y + h * 0.5f, 0.0f, 7) == i);
    }
    bl_grid_cell(4, 0.0f, &x, &y, &w, &h);    // row 1, col 1
    CHECK_NEAR(x, BL_CELL_W, 0.01);
    CHECK_NEAR(y, BL_GRID_Y + BL_CELL_H, 0.01);
    CHECK(bl_grid_hit(1.0f, BL_GRID_Y + 1.0f, 0.0f, 7) == 0);
    CHECK(bl_grid_hit(BL_GRID_W - 1.0f, BL_GRID_Y + 1.0f, 0.0f, 7) == 2);
    CHECK(bl_grid_hit(BL_GRID_W + 2.0f, BL_GRID_Y + 10.0f, 0.0f, 7) == -1); // in the view
    CHECK(bl_grid_hit(10.0f, BL_GRID_Y - 2.0f, 0.0f, 7) == -1);              // on the tabs
    CHECK(bl_grid_hit(BL_CELL_W * 1.5f, BL_GRID_Y + BL_CELL_H * 2.5f, 0.0f, 7) == -1); // empty
    CHECK(bl_grid_hit(BL_CELL_W * 0.5f, BL_GRID_Y + BL_CELL_H * 2.5f, 0.0f, 7) == 6);
    // scrolled by one row: the top-left cell is now index 3
    CHECK(bl_grid_hit(5.0f, BL_GRID_Y + 5.0f, (float)BL_CELL_H, 12) == 3);
}

TEST(builder_grid_scroll) {
    CHECK_NEAR(bl_grid_max_scroll(7), 0.0, 1e-6);            // 3 rows fit
    int rows = (20 + BL_GRID_COLS - 1) / BL_GRID_COLS;
    CHECK_NEAR(bl_grid_max_scroll(20), rows * BL_CELL_H - BL_GRID_H, 1e-4);
    CHECK_NEAR(bl_grid_clamp_scroll(-30.0f, 20), 0.0, 1e-6);
    CHECK_NEAR(bl_grid_clamp_scroll(9999.0f, 20), bl_grid_max_scroll(20), 1e-4);
    CHECK_NEAR(bl_grid_clamp_scroll(40.0f, 7), 0.0, 1e-6);
}

TEST(builder_snap_matches_attach) {
    static Craft bp;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_POD1) == 0);
    int par, att, flip;
    float off, x, y;
    // tank under the pod
    CHECK(blueprint_find_attach(&bp, P_TANK_2x4, 0.0f, -3.0f, 3.0f, &par, &att, &off));
    CHECK(att == ATT_BOTTOM);
    CHECK(bl_snap_pos(&bp, P_TANK_2x4, par, att, off, &x, &y, &flip));
    int t = blueprint_attach(&bp, P_TANK_2x4, par, att, off, 0);
    CHECK(t == 1);
    CHECK_NEAR(x, bp.parts[t].x, 1e-4);
    CHECK_NEAR(y, bp.parts[t].y, 1e-4);
    // fin on the left side of the tank: flipped, same place as attach puts it
    CHECK(blueprint_find_attach(&bp, P_FIN, -2.0f, bp.parts[t].y, 2.0f, &par, &att, &off));
    CHECK(att == ATT_SIDE_L);
    CHECK(bl_snap_pos(&bp, P_FIN, par, att, off, &x, &y, &flip));
    CHECK(flip == 1);
    int f = blueprint_attach(&bp, P_FIN, par, att, off, 0);
    CHECK(f >= 0);
    CHECK_NEAR(x, bp.parts[f].x, 1e-4);
    CHECK_NEAR(y, bp.parts[f].y, 1e-4);
    CHECK(flip == bp.parts[f].flip);
    CHECK(!bl_snap_pos(&bp, P_FIN, 7, ATT_TOP, 0.0f, &x, &y, &flip));  // bad parent
}

TEST(builder_fit) {
    float cx, cy, s;
    bl_fit(-1.0f, -10.0f, 1.0f, 10.0f, 200.0f, 200.0f, 0.0f, 1.0f, 100.0f, &cx, &cy, &s);
    CHECK_NEAR(s, 10.0, 1e-4);          // height limits: 200 px / 20 m
    CHECK_NEAR(cx, 0.0, 1e-6);
    CHECK_NEAR(cy, 0.0, 1e-6);
    bl_fit(0.0f, 0.0f, 1.0f, 1.0f, 200.0f, 100.0f, 0.5f, 1.0f, 30.0f, &cx, &cy, &s);
    CHECK_NEAR(s, 30.0, 1e-4);          // tiny craft: capped at maxScale
    CHECK_NEAR(cx, 0.5, 1e-6);
    bl_fit(0.0f, 0.0f, 400.0f, 1.0f, 200.0f, 100.0f, 0.0f, 2.0f, 30.0f, &cx, &cy, &s);
    CHECK_NEAR(s, 2.0, 1e-4);           // huge craft: floored at minScale
    bl_fit(0.0f, 0.0f, 40.0f, 2.0f, 200.0f, 100.0f, 0.0f, 1.0f, 30.0f, &cx, &cy, &s);
    CHECK_NEAR(s, 5.0, 1e-4);           // width limits
}

TEST(builder_find_part) {
    CHECK(bl_find_part("Tank 2x4") == P_TANK_2x4);
    CHECK(bl_find_part("tank_2x4") == P_TANK_2x4);
    CHECK(bl_find_part("TANK2X4") == P_TANK_2x4);
    CHECK(bl_find_part("acorn pod") == P_POD1);
    CHECK(bl_find_part("kestrel") == P_ENG_KESTREL);
    CHECK(bl_find_part("srb") == -1);    // one-piece boosters were removed
    CHECK(bl_find_part("0") == 0);
    CHECK(bl_find_part("12") == 12);
    char num[8];
    snprintf(num, sizeof num, "%d", (int)P_ASTRONAUT);
    CHECK(bl_find_part(num) == -1);      // astronaut is not buildable
    CHECK(bl_find_part("astronaut") == -1);
    CHECK(bl_find_part("nope") == -1);
    CHECK(bl_find_part("") == -1);
}

TEST(builder_compact_stages) {
    static Craft bp;
    blueprint_clear(&bp);
    bp.nparts = 5;
    int st[5] = { -1, 4, 1, 4, 7 };
    for (int i = 0; i < 5; i++) bp.parts[i].stage = (int8_t)st[i];
    bl_compact_stages(&bp);
    CHECK(bp.parts[0].stage == -1);
    CHECK(bp.parts[1].stage == 1);
    CHECK(bp.parts[2].stage == 0);
    CHECK(bp.parts[3].stage == 1);
    CHECK(bp.parts[4].stage == 2);
    int ids[4];
    CHECK(bl_stage_parts(&bp, 1, ids, 4) == 2);
    CHECK(ids[0] == 1 && ids[1] == 3);
    CHECK(bl_stage_parts(&bp, 5, ids, 4) == 0);
}

TEST(builder_fuel_grid_scrolls) {
    int ids[P_COUNT];
    int n = bl_cat_parts(CAT_FUEL, ids, P_COUNT);
    CHECK(n >= 10);
    CHECK(bl_grid_max_scroll(n) > 0.0f);      // fuel tab needs the scroll
    float m = bl_grid_max_scroll(n), x, y, w, h;
    bl_grid_cell(n - 1, m, &x, &y, &w, &h);   // scrolled to the end: last cell fully visible
    CHECK(y >= BL_GRID_Y - 0.01f);
    CHECK(y + h <= BL_GRID_Y + BL_GRID_H + 0.01f);
    CHECK(bl_grid_hit(x + 2.0f, y + 2.0f, m, n) == n - 1);
}

// The builder's own flow (find_attach at a cursor + snap + attach with symmetry)
// can build mirrored side boosters: clamp on a core tank, then tank / cone / engine.
TEST(builder_side_boosters_flow) {
    static Craft bp;
    int par, att, flip;
    float off, x, y;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_POD1) == 0);
    CHECK(blueprint_find_attach(&bp, P_TANK_2x8, 0.0f, -5.0f, 4.0f, &par, &att, &off));
    int core = blueprint_attach(&bp, P_TANK_2x8, par, att, off, 1);
    CHECK(core == 1 && bp.nparts == 2);         // centre part: no twin
    float cy = bp.parts[core].y;
    // side clamp on the right of the core, symmetry -> twin on the left
    CHECK(blueprint_find_attach(&bp, P_SIDESEP, 1.3f, cy, 2.0f, &par, &att, &off));
    CHECK(par == core && att == ATT_SIDE_R);
    int sep = blueprint_attach(&bp, P_SIDESEP, par, att, off, 1);
    CHECK(sep >= 0 && bp.nparts == 4);
    // booster tank on the clamp's outer face
    float sx = bp.parts[sep].x;
    CHECK(blueprint_find_attach(&bp, P_TANK_1x4, sx + 0.8f, cy, 2.5f, &par, &att, &off));
    CHECK(par == sep);
    CHECK(bl_snap_pos(&bp, P_TANK_1x4, par, att, off, &x, &y, &flip));
    int bt = blueprint_attach(&bp, P_TANK_1x4, par, att, off, 1);
    CHECK(bt >= 0 && bp.nparts == 6);
    CHECK_NEAR(bp.parts[bt].x, x, 1e-4);
    // nose on top and engine under the booster tank, both mirrored
    float bx = bp.parts[bt].x, by = bp.parts[bt].y;
    CHECK(blueprint_find_attach(&bp, P_NOSE_1, bx, by + 2.6f, 2.0f, &par, &att, &off));
    CHECK(par == bt && att == ATT_TOP);
    CHECK(blueprint_attach(&bp, P_NOSE_1, par, att, off, 1) >= 0);
    CHECK(blueprint_find_attach(&bp, P_ENG_KESTREL, bx, by - 2.5f, 2.0f, &par, &att, &off));
    CHECK(par == bt && att == ATT_BOTTOM);
    CHECK(blueprint_attach(&bp, P_ENG_KESTREL, par, att, off, 1) >= 0);
    CHECK(bp.nparts == 10);
    int left = 0, right = 0;
    for (int i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_ENG_KESTREL) { if (bp.parts[i].x < 0) left++; else right++; }
    CHECK(left == 1 && right == 1);
}

TEST(builder_ghost_follows_taper) {
    static Craft bp;
    int flip, fin;
    float x = 0.0f, y = 0.0f;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    CHECK(bl_snap_pos(&bp, P_FIN, pod, ATT_SIDE_R, 0.6f, &x, &y, &flip));
    fin = blueprint_attach(&bp, P_FIN, pod, ATT_SIDE_R, 0.6f, 0);
    CHECK(fin == 1);
    CHECK_NEAR(x, bp.parts[fin].x, 1e-6);                 // ghost == placed fin
    CHECK_NEAR(x - g_parts[P_FIN].w * 0.5f, blueprint_side_hw(P_POD1, 0.6f, g_parts[P_FIN].h), 1e-6);   // root on the surface
}

TEST(builder_tabs_two_rows) {
    float x, y, w, h;
    // 2026-12-07 (cat2): 11 categories. Debug menu off = 10 visible tabs in 5 columns of 26 px; on = 11 tabs in
    // 6 columns of 22 px. Two rows both ways (the exact positions are pinned in test_cat_tabs.c).
    bl_set_legacy(1);
    CHECK(bl_tab_cols() * BL_TAB_ROWS >= CAT_COUNT);        // every category gets a tab
    CHECK(bl_tab_cols() == 6 && BL_TAB_ROWS == 2 && bl_tab_w() == 22);   // 6 columns of 22 px, 2 rows
    for (int c = 0; c < CAT_COUNT; c++) {
        bl_tab_rect(c, &x, &y, &w, &h);
        CHECK(w >= 22.0f && h >= 20.0f);                    // big enough to tap
        CHECK(x + w <= BL_LEFT_W && y + h <= BL_GRID_Y);    // inside the picker, above the grid
        CHECK(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == c);
    }
    CHECK(bl_tab_hit(11.0f, 11.0f) == CAT_COMMAND);
    CHECK(bl_tab_hit(99.0f, 11.0f) == CAT_AERO);            // 5th column of row 1
    CHECK(bl_tab_hit(121.0f, 11.0f) == CAT_UTILITY);        // 6th column
    CHECK(bl_tab_hit(11.0f, 33.0f) == CAT_POWER);           // row 2 starts with POWER
    CHECK(bl_tab_hit(33.0f, 33.0f) == CAT_MINING);
    CHECK(bl_tab_hit(55.0f, 33.0f) == CAT_FLAME);
    CHECK(bl_tab_hit(99.0f, 33.0f) == CAT_LEGACY);
    bl_set_legacy(0);
    CHECK(bl_tab_cols() == 5 && bl_tab_w() == 26);          // the hidden LEGACY tab frees the sixth column
    CHECK(bl_tab_hit(13.0f, 11.0f) == CAT_COMMAND);
    CHECK(bl_tab_hit(117.0f, 11.0f) == CAT_AERO);           // 5th column of row 1 (AERO was at x=16, y=33 with 4 columns)
    CHECK(bl_tab_hit(13.0f, 33.0f) == CAT_UTILITY);
    CHECK(bl_tab_hit(65.0f, 33.0f) == CAT_MINING);          // 3rd column of row 2 (was x=115 with 4 columns)
    CHECK(bl_tab_hit(91.0f, 33.0f) == CAT_FLAME);
    CHECK(bl_tab_hit(117.0f, 33.0f) == CAT_ROVER);          // last visible tab; the hidden LEGACY one is not tappable
    CHECK(bl_tab_hit(16.0f, BL_GRID_Y + 2.0f) == -1);       // grid, not a tab
    CHECK(bl_tab_hit(BL_VIEW_X + 4.0f, 11.0f) == -1);       // placement view
    CHECK(bl_grid_hit(16.0f, 33.0f, 0.0f, 5) == -1);        // a tab is not a cell
    CHECK(BL_GRID_Y + BL_GRID_H <= BL_BAR_Y);               // grid stops above the bar
    CHECK(BL_GRID_H == 4 * BL_CELL_H);                      // whole rows
}

TEST(builder_every_part_reachable) {
    int ids[P_COUNT];
    bl_set_legacy(1);                   // include the debug-only LEGACY tab
    for (int c = 0; c < CAT_COUNT; c++) {
        int n = bl_cat_parts(c, ids, P_COUNT);
        float m = bl_grid_max_scroll(n);
        for (int i = 0; i < n; i++) {   // some whole-row scroll shows cell i fully, and a tap hits it
            int row = i / BL_GRID_COLS, ok = 0;
            for (float s = 0.0f; s <= m + 0.01f && !ok; s += (float)BL_CELL_H) {
                float x, y, w, h;
                bl_grid_cell(i, s, &x, &y, &w, &h);
                if (y >= BL_GRID_Y - 0.01f && y + h <= BL_GRID_Y + BL_GRID_H + 0.01f)
                    ok = bl_grid_hit(x + w * 0.5f, y + h * 0.5f, s, n) == i;
            }
            CHECK_MSG(ok, "cat %d part %d (row %d) not reachable", c, ids[i], row);
        }
    }
    CHECK_NEAR(bl_grid_snap_scroll(30.0f, 14), BL_CELL_H, 1e-4);    // 14 parts: 5 rows, 1 hidden
    CHECK_NEAR(bl_grid_snap_scroll(15.0f, 14), 0.0, 1e-4);
    CHECK_NEAR(bl_grid_snap_scroll(500.0f, 14), bl_grid_max_scroll(14), 1e-4);
    CHECK_NEAR(bl_grid_snap_scroll(30.0f, 6), 0.0, 1e-4);           // fits: never scrolls
    bl_set_legacy(0);
}

TEST(builder_res_stats) {
    // bl_res_stats = the sim's res_build_stats (so builder and flight agree) + part counts
    static Craft bp;
    BlRes r;
    ResBuildStats s;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_PROBE) == 0);
    bl_res_stats(&bp, &r);
    res_build_stats(&bp, &s);
    CHECK(r.nProbe == 1 && r.nSource == 0 && r.noPower == 1);   // probe with no power source
    CHECK_NEAR(r.ecMax, s.ecMax, 1e-4);
    CHECK(r.ecMax > 0.0f);
    CHECK_NEAR(r.ecUse, s.ecUseMax, 1e-4);
    CHECK(r.ecUse > 0.0f);
    bp.nparts = 6;   // stats read only the defs
    for (int i = 1; i < 6; i++) bp.parts[i] = bp.parts[0];
    bp.parts[1].def = P_SOLAR_WING;
    bp.parts[2].def = P_RTG;
    bp.parts[3].def = P_BATT_1;
    bp.parts[4].def = P_DRILL_S;
    bp.parts[5].def = P_FUELCELL;
    bl_res_stats(&bp, &r);
    res_build_stats(&bp, &s);
    CHECK(r.noPower == 0 && r.nSource == 3);
    CHECK_NEAR(r.ecSun, s.ecSun, 1e-4);
    CHECK_NEAR(r.ecShade, s.ecShade, 1e-4);
    CHECK_NEAR(r.ecCell, s.ecCell, 1e-4);
    CHECK_NEAR(r.ecMax, s.ecMax, 1e-4);
    CHECK_NEAR(r.ecUse, s.ecUseMax, 1e-4);
    CHECK(r.ecSun > 0.0f && r.ecShade > 0.0f && r.ecCell > 0.0f);
    CHECK(r.ecShade < r.ecSun);                                  // solar only in sunlight
    bp.parts[1].def = P_MONO_1;
    bp.parts[2].def = P_ORE_2;
    bp.parts[3].def = P_RCS_QUAD;
    bl_res_stats(&bp, &r);
    res_build_stats(&bp, &s);
    CHECK_NEAR(r.monoMax, s.monoMax, 1e-4);
    CHECK_NEAR(r.oreMax, s.oreMax, 1e-4);
    CHECK(r.monoMax > 0.0f && r.oreMax > 0.0f);
    CHECK(r.nRcs == 1);
}

TEST(builder_wrap) {
    const char *rest;
    CHECK(bl_wrap("Short", 10, &rest) == 5 && *rest == 0);
    CHECK(bl_wrap("Digs ore from the ground, uses power", 28, &rest) == 25);   // "...ground,"
    CHECK(rest[0] == 'u');
    CHECK(bl_wrap("abcdefghij", 4, &rest) == 4 && rest[0] == 'e');             // hard cut
}

// The last line is never one word alone: the word before it moves down too (two when that one is a number).
TEST(builder_wrap_no_orphan_word) {
    const char *rest;
    CHECK(bl_wrap("aaaa bbbb cccc dd", 14, &rest) == 9 && strcmp(rest, "cccc dd") == 0);
    CHECK(bl_wrap("Size 0 battery (80 EC)", 19, &rest) == 14 && strcmp(rest, "(80 EC)") == 0);
    CHECK(bl_wrap("Holds a small 400 EC", 18, &rest) == 7 && strcmp(rest, "small 400 EC") == 0);
    CHECK(bl_wrap("aaaa bbbb cccc dd ee", 14, &rest) == 14 && strcmp(rest, "dd ee") == 0);   // two words: no change
    CHECK(bl_wrap("aaaaaaaaaaaa dd", 14, &rest) == 12 && strcmp(rest, "dd") == 0);   // nothing to move
}

// Flight messages and the autopilot chip wrap by pixel width: same no-orphan rule through a width callback.
static float wf6(const char *t, int n) { (void)t; return 6.0f * (float)n; }

TEST(builder_wrap_fn_no_orphan_word) {
    const char *rest;
    int n;
    // "SPLASHED DOWN ON EARTH" in a 16-char (96 px) line: EARTH must not stand alone
    n = bl_wrap_fn("SPLASHED DOWN ON EARTH", 96.0f, wf6, &rest);
    CHECK(n == 13 && strcmp(rest, "ON EARTH") == 0);
    n = bl_wrap_fn("SOLAR PANEL BROKE OFF", 96.0f, wf6, &rest);
    CHECK(n == 11 && strcmp(rest, "BROKE OFF") == 0);
    // a time keeps its unit: "COASTING TO MARS 41D 16H" never ends with "16H" alone
    n = bl_wrap_fn("COASTING TO MARS 41D 16H", 126.0f, wf6, &rest);
    CHECK(strchr(rest, ' ') != NULL);
    // fits: one line
    n = bl_wrap_fn("SHORT TEXT", 96.0f, wf6, &rest);
    CHECK(n == 10 && *rest == 0);
    // one long word: hard cut at the width
    n = bl_wrap_fn("ABCDEFGHIJKLMNOPQRSTUVWXYZ", 60.0f, wf6, &rest);
    CHECK(n == 10 && rest[0] == 'K');
    // two words left over: unchanged
    n = bl_wrap_fn("AAAA BBBB CCCC DD EE", 84.0f, wf6, &rest);
    CHECK(n == 14 && strcmp(rest, "DD EE") == 0);
}
