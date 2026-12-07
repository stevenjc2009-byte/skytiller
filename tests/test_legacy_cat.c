// test_legacy_cat.c - lane-b2 (2026-12-07): the LEGACY and FLAME builder categories.
// LEGACY (shell half, solar drum) is listed only while the debug menu is on, but the parts stay
// real: same id, still buildable, found by sprite name, round-trip through a design file.
// FLAME holds exactly the five heat shields.
#include <stdio.h>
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

TEST(legacycat_hidden_unless_debug_menu) {
    int ids[P_COUNT];
    bl_set_legacy(0);
    CHECK(!bl_legacy_on() && !bl_cat_visible(CAT_LEGACY) && bl_cat_visible(CAT_FLAME) && bl_cat_visible(CAT_COMMAND));
    CHECK(bl_cat_parts(CAT_LEGACY, ids, P_COUNT) == 0);
    CHECK(!in_list(CAT_LEGACY, P_FAIRING_SHELL) && !in_list(CAT_LEGACY, P_SOLAR_DRUM));
    for (int tx = 0; tx < BL_LEFT_W; tx += 2)          // 2026-12-07 (cat2): no tap anywhere in the tab rows reaches LEGACY
        for (int ty = 0; ty < BL_GRID_Y; ty += 2) CHECK(bl_tab_hit((float)tx, (float)ty) != CAT_LEGACY);
    bl_set_legacy(1);                                  // the cache must not leak the old answer either way
    CHECK(bl_legacy_on() && bl_cat_visible(CAT_LEGACY));
    CHECK(bl_cat_parts(CAT_LEGACY, ids, P_COUNT) == 6);   // + the four flare adapters (2026-12-07, cat2)
    CHECK(in_list(CAT_LEGACY, P_FAIRING_SHELL) && in_list(CAT_LEGACY, P_SOLAR_DRUM) && in_list(CAT_LEGACY, P_FLARE_12));
    CHECK(bl_tab_hit(99.0f, 33.0f) == CAT_LEGACY);        // 6 columns of 22 px with 11 tabs: the 5th column of row 2
    bl_set_legacy(0);
    CHECK(bl_cat_parts(CAT_LEGACY, ids, P_COUNT) == 0);
    CHECK(!in_list(CAT_UTILITY, P_SOLAR_DRUM) && !in_list(CAT_POWER, P_SOLAR_DRUM));   // not left in a normal tab
}

TEST(legacycat_parts_stay_real_parts) {
    static const int legacy[2] = { P_FAIRING_SHELL, P_SOLAR_DRUM };
    int i;
    CHECK(CAT_LEGACY != CAT_NONE && CAT_LEGACY < CAT_COUNT);
    CHECK(P_FAIRING_SHELL == 71 && P_SOLAR_DRUM == 38);
    for (i = 0; i < 2; i++) {
        const PartDef *d = &g_parts[legacy[i]];
        CHECK_MSG(d->cat == CAT_LEGACY, "%s cat %d", d->name, d->cat);
        CHECK_MSG(part_buildable(legacy[i]), "%s not buildable", d->name);   // loadable, QR-able, flyable
        CHECK(strlen(d->desc) <= 40);
    }
    // a design that holds a drum still saves and loads through the sprite name
    {
        static Craft bp, got;
        const char *path = "build/legacy_cat_test.craft";
        int pod = (blueprint_clear(&bp), blueprint_place_root(&bp, P_PROBE));
        CHECK(blueprint_attach(&bp, P_SOLAR_DRUM, pod, ATT_BOTTOM, 0.0f, 0) >= 0);
        CHECK(blueprint_save(&bp, path) == 0);
        blueprint_clear(&got);
        CHECK(blueprint_load(&got, path) == 0);
        remove(path);
        CHECK(got.nparts == 2 && got.parts[1].def == P_SOLAR_DRUM);
    }
}

TEST(flamecat_holds_exactly_the_heat_shields_and_the_radiator) {
    static const int shields[5] = { P_HEATSHIELD_0, P_HEATSHIELD_1, P_HEATSHIELD_1L, P_HEATSHIELD_2, P_HEATSHIELD_3 };
    int ids[P_COUNT], i, n, k;
    bl_set_legacy(1);
    n = bl_cat_parts(CAT_FLAME, ids, P_COUNT);
    CHECK(n == 6);   // 5 shields + the radiator (2026-12-07)
    CHECK(g_parts[P_RADIATOR].cat == CAT_FLAME && in_list(CAT_FLAME, P_RADIATOR) && !in_list(CAT_UTILITY, P_RADIATOR));
    for (i = 0; i < 5; i++) {
        CHECK(g_parts[shields[i]].cat == CAT_FLAME && in_list(CAT_FLAME, shields[i]));
        CHECK(!in_list(CAT_UTILITY, shields[i]));
    }
    for (k = 0; k < n; k++)   // nothing else rode along
        CHECK(g_parts[ids[k]].kind == g_parts[P_HEATSHIELD_2].kind || ids[k] == P_RADIATOR);
    CHECK(strcmp(part_cat_name(CAT_FLAME), "FLAME") == 0 && strcmp(part_cat_name(CAT_LEGACY), "LEGACY") == 0);
    bl_set_legacy(0);
}

// Every tab is a hit target in both layouts; the hidden LEGACY one is not.
TEST(flamecat_all_tabs_hit_in_both_layouts) {
    int left, c, vis;
    for (left = 0; left < 2; left++) {
        float off = left ? 188.0f : 0.0f;
        uiopt_set(left, 0, 0);
        for (vis = 0; vis < 2; vis++) {
            bl_set_legacy(vis);
            for (c = 0; c < CAT_COUNT; c++) {
                float x, y, w, h;
                bl_tab_rect(c, &x, &y, &w, &h);
                CHECK_MSG(x >= off && x + w <= off + (float)BL_LEFT_W, "tab %d left %d", c, left);
                CHECK_MSG(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == (bl_cat_visible(c) ? c : -1),
                          "tab %d left %d legacy %d", c, left, vis);
            }
        }
    }
    uiopt_set(0, 0, 0);
    bl_set_legacy(0);
}
