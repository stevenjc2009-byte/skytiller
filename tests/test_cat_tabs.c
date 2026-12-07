// test_cat_tabs.c - cat2 (2026-12-07): the KSP-style part categories and the builder tab rows.
// 11 categories (CMD FUEL ENG CPL AERO UTIL PWR MINE FLAME ROVER + LEGACY); the four flare adapters are in
// LEGACY, the four real adapters in AERO, the wheels in ROVER; 10 visible tabs = 5 columns of 26 px, with
// the debug menu on (LEGACY shown) 11 tabs = 6 columns of 22 px; always two rows, never a third.
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "core/uiopt.h"
#include "game/builder_logic.h"

static int in_list(int cat, int def) {
    int ids[P_COUNT], n = bl_cat_parts(cat, ids, P_COUNT), k;
    for (k = 0; k < n; k++) if (ids[k] == def) return 1;
    return 0;
}

static int count_cat(int cat) {
    int ids[P_COUNT];
    return bl_cat_parts(cat, ids, P_COUNT);
}

TEST(cattabs_enum_order_and_names) {
    CHECK(CAT_COUNT == 11);
    CHECK(CAT_COMMAND == 0 && CAT_FUEL == 1 && CAT_ENGINE == 2 && CAT_COUPLING == 3 && CAT_AERO == 4);
    CHECK(CAT_UTILITY == 5 && CAT_POWER == 6 && CAT_MINING == 7 && CAT_FLAME == 8);
    CHECK(CAT_ROVER == 9 && CAT_LEGACY == 10);   // LEGACY must stay last (the debug-only tab)
    CHECK(strcmp(part_cat_name(CAT_ROVER), "ROVER") == 0);
    CHECK(strcmp(part_cat_name(CAT_COUPLING), "COUPLING") == 0 && strcmp(part_cat_name(CAT_LEGACY), "LEGACY") == 0);
}

TEST(cattabs_adapters_are_aero_flares_are_legacy) {
    static const int adapters[4] = { P_ADAPTER_10, P_ADAPTER_21, P_ADAPTER_32, P_ADAPTER_31 };
    static const int flares[4] = { P_FLARE_01, P_FLARE_12, P_FLARE_23, P_FLARE_13 };
    int i;
    bl_set_legacy(1);
    for (i = 0; i < 4; i++) {
        CHECK_MSG(g_parts[adapters[i]].cat == CAT_AERO && in_list(CAT_AERO, adapters[i]) && !in_list(CAT_COUPLING, adapters[i]),
                  "%s", g_parts[adapters[i]].name);
        CHECK_MSG(g_parts[flares[i]].cat == CAT_LEGACY && in_list(CAT_LEGACY, flares[i]) && !in_list(CAT_COUPLING, flares[i]),
                  "%s", g_parts[flares[i]].name);
        CHECK(part_buildable(flares[i]));   // moved, never deleted: still real, loadable parts
    }
    CHECK(P_FLARE_01 == 107 && P_FLARE_12 == 108 && P_FLARE_23 == 109 && P_FLARE_13 == 110);   // ids untouched
    CHECK(count_cat(CAT_LEGACY) == 6);      // shell half + solar drum + the four flares
    bl_set_legacy(0);
    CHECK(count_cat(CAT_LEGACY) == 0 && !in_list(CAT_AERO, P_FLARE_12));   // hidden with the debug menu off
}

TEST(cattabs_coupling_keeps_only_the_couplers) {
    int ids[P_COUNT], n, k;
    n = bl_cat_parts(CAT_COUPLING, ids, P_COUNT);
    CHECK(n == 8);
    for (k = 0; k < n; k++) {
        PartKind kind = g_parts[ids[k]].kind;
        CHECK_MSG(kind == PK_DECOUPLER || kind == PK_SIDESEP || kind == PK_DOCK, "%s in COUPLING", g_parts[ids[k]].name);
    }
    CHECK(count_cat(CAT_AERO) == 17);
}

TEST(cattabs_wheels_and_rover_bodies_are_rover) {
    int ids[P_COUNT], n, k;
    CHECK(g_parts[P_WHEEL].cat == CAT_ROVER && g_parts[P_ROVER_WHEEL].cat == CAT_ROVER);
    n = bl_cat_parts(CAT_ROVER, ids, P_COUNT);
    CHECK(n == 5);   // 2 wheels + rover frame, cab and light bar (2026-12-07)
    for (k = 0; k < n; k++) CHECK(g_parts[ids[k]].kind == PK_WHEEL || ids[k] >= P_ROVER_CHASSIS);
    CHECK(in_list(CAT_ROVER, P_ROVER_CHASSIS) && in_list(CAT_ROVER, P_ROVER_CAB) && in_list(CAT_ROVER, P_ROVER_LIGHTBAR));
    CHECK(!in_list(CAT_UTILITY, P_WHEEL) && !in_list(CAT_UTILITY, P_ROVER_WHEEL));
    CHECK(count_cat(CAT_UTILITY) == 19);
    CHECK(bl_cat_visible(CAT_ROVER));      // not debug-gated
}

TEST(cattabs_every_part_is_in_exactly_one_listed_category) {
    int i, seen[P_COUNT];
    bl_set_legacy(1);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < CAT_COUNT; i++) {
        int ids[P_COUNT], n = bl_cat_parts(i, ids, P_COUNT), k;
        for (k = 0; k < n; k++) seen[ids[k]]++;
    }
    for (i = 0; i < P_COUNT; i++)
        if (part_buildable(i)) CHECK_MSG(seen[i] == 1, "%s listed %d times", g_parts[i].name, seen[i]);
    bl_set_legacy(0);
}

// ---- tab rows ----

TEST(cattabs_debug_off_is_ten_tabs_in_five_columns) {
    float x, y, w, h;
    int c;
    bl_set_legacy(0);
    uiopt_set(0, 0, 0);
    CHECK(bl_tab_cols() == 5 && BL_TAB_ROWS == 2 && bl_tab_w() == 26);
    for (c = 0; c < CAT_COUNT; c++) {
        bl_tab_rect(c, &x, &y, &w, &h);
        CHECK_NEAR(w, 26.0, 0.001);
        if (!bl_cat_visible(c)) { CHECK(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == -1); continue; }
        CHECK(x + w <= (float)BL_LEFT_W && y + h <= (float)BL_GRID_Y && h >= 20.0f);
        CHECK_MSG(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == c, "tab %d", c);
    }
    CHECK(bl_tab_hit(13.0f, 11.0f) == CAT_COMMAND);
    CHECK(bl_tab_hit(117.0f, 11.0f) == CAT_AERO);       // 5th column of row 1
    CHECK(bl_tab_hit(13.0f, 33.0f) == CAT_UTILITY);     // row 2 starts with UTILITY
    CHECK(bl_tab_hit(91.0f, 33.0f) == CAT_FLAME);
    CHECK(bl_tab_hit(117.0f, 33.0f) == CAT_ROVER);      // the last visible tab; LEGACY has no place and is not a hit
    CHECK(bl_tab_hit(13.0f, (float)BL_GRID_Y + 2.0f) == -1);   // no third row of tabs
}

TEST(cattabs_debug_on_is_eleven_tabs_in_six_columns) {
    float x, y, w, h;
    int c;
    bl_set_legacy(1);
    uiopt_set(0, 0, 0);
    CHECK(bl_tab_cols() == 6 && BL_TAB_ROWS == 2 && bl_tab_w() == 22);
    CHECK(bl_tab_cols() * bl_tab_w() <= BL_LEFT_W);
    for (c = 0; c < CAT_COUNT; c++) {
        bl_tab_rect(c, &x, &y, &w, &h);
        CHECK_NEAR(w, 22.0, 0.001);
        CHECK_MSG(x + w <= (float)BL_LEFT_W && y + h <= (float)BL_GRID_Y && y >= 0.0f, "tab %d outside the tab rows", c);
        CHECK_MSG(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == c, "tab %d", c);
    }
    CHECK(bl_tab_hit(11.0f, 11.0f) == CAT_COMMAND);
    CHECK(bl_tab_hit(121.0f, 11.0f) == CAT_UTILITY);    // 6th column of row 1
    CHECK(bl_tab_hit(11.0f, 33.0f) == CAT_POWER);       // row 2 starts with POWER
    CHECK(bl_tab_hit(55.0f, 33.0f) == CAT_FLAME);
    CHECK(bl_tab_hit(77.0f, 33.0f) == CAT_ROVER);
    CHECK(bl_tab_hit(99.0f, 33.0f) == CAT_LEGACY);
    CHECK(bl_tab_hit(11.0f, (float)BL_GRID_Y + 2.0f) == -1);
    bl_set_legacy(0);
}

// No two tabs overlap, in both layouts, with the debug menu off and on.
TEST(cattabs_tabs_never_overlap_and_grid_stays_put) {
    int left, vis, a, b;
    for (left = 0; left < 2; left++) {
        uiopt_set(left, 0, 0);
        for (vis = 0; vis < 2; vis++) {
            float lx = bl_left_x();
            bl_set_legacy(vis);
            CHECK(BL_GRID_Y == 46 && BL_GRID_H == 4 * BL_CELL_H);   // the picker grid never moves with the tab count
            for (a = 0; a < CAT_COUNT; a++) {
                float ax, ay, aw, ah;
                if (!bl_cat_visible(a)) continue;
                bl_tab_rect(a, &ax, &ay, &aw, &ah);
                CHECK_MSG(ax >= lx && ax + aw <= lx + (float)BL_LEFT_W, "tab %d left %d vis %d", a, left, vis);
                for (b = a + 1; b < CAT_COUNT; b++) {
                    float bx, by, bw, bh;
                    if (!bl_cat_visible(b)) continue;
                    bl_tab_rect(b, &bx, &by, &bw, &bh);
                    CHECK_MSG(ax + aw <= bx || bx + bw <= ax || ay + ah <= by || by + bh <= ay, "tabs %d and %d overlap (left %d vis %d)",
                              a, b, left, vis);
                }
            }
        }
    }
    uiopt_set(0, 0, 0);
    bl_set_legacy(0);
}

// Switching the debug menu moves the tabs but a visible tab is still one a tap reaches.
TEST(cattabs_toggling_debug_keeps_every_visible_tab_tappable) {
    int vis, c;
    for (vis = 0; vis < 2; vis++) {
        bl_set_legacy(vis);
        for (c = 0; c < CAT_COUNT; c++) {
            float x, y, w, h;
            bl_tab_rect(c, &x, &y, &w, &h);
            CHECK_MSG(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == (bl_cat_visible(c) ? c : -1), "tab %d vis %d", c, vis);
        }
    }
    bl_set_legacy(0);
}

// A tap beside or under the tab block is no tab: right of the last column (the 2 px the 5-column row leaves,
// and the 3D view past the picker), left of it, above it, and below the second row. Both hands, both layouts.
// (sabotage: dropping the right-edge test in bl_tab_hit made x >= 130 / 132 land on the next row's tab)
TEST(cattabs_taps_beside_and_under_the_tab_block_hit_nothing) {
    int left, vis, k;
    for (left = 0; left < 2; left++)
        for (vis = 0; vis < 2; vis++) {
            float lx, right;
            uiopt_set(left, 0, 0);
            bl_set_legacy(vis);
            lx = bl_left_x();
            right = lx + (float)(bl_tab_cols() * bl_tab_w());
            for (k = 0; k < BL_TAB_ROWS; k++) {
                float y = (float)BL_TAB_Y + (float)k * (float)BL_TAB_H + 5.0f;
                CHECK_MSG(bl_tab_hit(right + 0.5f, y) == -1, "left %d vis %d row %d: just right of the tabs", left, vis, k);
                CHECK_MSG(bl_tab_hit(right + 30.0f, y) == -1, "left %d vis %d row %d: far right of the tabs", left, vis, k);
                CHECK_MSG(bl_tab_hit(lx - 0.5f, y) == -1, "left %d vis %d row %d: just left of the tabs", left, vis, k);
                if (k == 0) CHECK_MSG(bl_tab_hit(right - 0.5f, y) >= 0, "left %d vis %d: the last pixel of row 0 is still a tab", left, vis);
                CHECK_MSG(bl_tab_hit(lx + 0.5f, y) >= 0, "left %d vis %d row %d: the first pixel is a tab", left, vis, k);
            }
            CHECK(bl_tab_hit(lx + 10.0f, (float)BL_TAB_Y - 0.5f) == -1);                                  // above
            CHECK(bl_tab_hit(lx + 10.0f, (float)(BL_TAB_Y + BL_TAB_ROWS * BL_TAB_H)) == -1);              // the row line below the 2nd row
        }
    uiopt_set(0, 0, 0);
    bl_set_legacy(0);
}
