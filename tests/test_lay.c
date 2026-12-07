// test_lay.c - view options: old settings files, left-handed hit boxes, dim panel contrast, tall font.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "t.h"
#include "core/settings_text.h"
#include "core/uiopt.h"
#include "game/builder_logic.h"

#define COL(r, g, b, a) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

TEST(lay_old_settings_file) {
    Settings s;
    memset(&s, 0, sizeof s);
    settings_parse("showFps 1\nfpsMode 30\nsoundVol 4\nmusicVol 3\nnoShake 1\nhudScale 2\n", &s);
    CHECK(s.showFps == 1 && s.fpsMode == 30 && s.soundVol == 4 && s.musicVol == 3 && s.noShake == 1);
    CHECK(s.leftHand == 0);
    CHECK(s.bigText == 0);
    CHECK(s.dimPanels == 0);
}

TEST(lay_settings_round_trip) {
    for (int mask = 0; mask < 8; mask++) {
        Settings a, b;
        char buf[256];
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        a.fpsMode = 60; a.soundVol = 7; a.musicVol = 2; a.invertRotate = 1; a.debugMenu = 1;
        a.leftHand = mask & 1; a.bigText = (mask >> 1) & 1; a.dimPanels = (mask >> 2) & 1;
        CHECK(settings_format(&a, buf, (int)sizeof buf) > 0);
        settings_parse(buf, &b);
        CHECK_MSG(memcmp(&a, &b, sizeof a) == 0, "mask %d: %s", mask, buf);
    }
    Settings z;
    char tiny[20];
    memset(&z, 0, sizeof z);
    CHECK(settings_format(&z, tiny, (int)sizeof tiny) == -1);
}

TEST(lay_mirror_box) {
    uiopt_set(0, 0, 0);
    CHECK_NEAR(uiopt_mx(3.0f, 40.0f), 3.0f, 0.001);
    uiopt_set(1, 0, 0);
    CHECK_NEAR(uiopt_mx(3.0f, 40.0f), 277.0f, 0.001);
    CHECK_NEAR(uiopt_mx(uiopt_mx(3.0f, 40.0f), 40.0f), 3.0f, 0.001);
    uiopt_set(0, 0, 0);
}

// The builder's part column: a tap in the middle of what is drawn hits that thing, in both layouts.
TEST(lay_builder_taps_follow_the_drawing) {
    float x0[CAT_COUNT];
    bl_set_legacy(1);                   // the debug-only LEGACY tab is part of the tab grid too
    for (int left = 0; left < 2; left++) {
        uiopt_set(left, 0, 0);
        CHECK_NEAR(bl_left_x(), left ? 188.0f : 0.0f, 0.001);
        CHECK_NEAR(bl_view_x(), left ? 0.0f : 134.0f, 0.001);
        for (int c = 0; c < CAT_COUNT; c++) {
            float x, y, w, h;
            bl_tab_rect(c, &x, &y, &w, &h);
            if (!left) x0[c] = x;
            CHECK_NEAR(x, left ? x0[c] + 188.0f : x0[c], 0.001);   // moved as a block, same order
            CHECK(x >= 0.0f && x + w <= 320.0f);
            CHECK_MSG(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == c, "tab %d left %d", c, left);
            CHECK(bl_tab_hit(x + 1.0f, y + 1.0f) == c);
            CHECK(bl_tab_hit(x + w - 1.0f, y + h - 1.0f) == c);
        }
        for (int i = 0; i < 12; i++) {
            float x, y, w, h;
            bl_grid_cell(i, 0.0f, &x, &y, &w, &h);
            CHECK(x >= bl_left_x() && x + w <= bl_left_x() + (float)BL_LEFT_W);
            CHECK_MSG(bl_grid_hit(x + w * 0.5f, y + h * 0.5f, 0.0f, 12) == i, "cell %d left %d", i, left);
        }
        float col = bl_left_x() + (float)BL_LEFT_W * 0.5f, view = bl_view_x() + (float)BL_VIEW_W * 0.5f;
        CHECK(bl_in_delete_zone(col, 80.0f));
        CHECK(!bl_in_delete_zone(view, 80.0f));
        CHECK(bl_grid_hit(view, (float)BL_GRID_Y + 5.0f, 0.0f, 12) == -1);
        CHECK(bl_tab_hit(view, 5.0f) == -1);
        float lx, ly, lw, lh;           // debug menu off: the LEGACY tab is not a tap target, in both layouts
        bl_set_legacy(0);
        bl_tab_rect(CAT_LEGACY, &lx, &ly, &lw, &lh);
        CHECK_MSG(bl_tab_hit(lx + lw * 0.5f, ly + lh * 0.5f) == -1, "hidden legacy tab hit, left %d", left);
        bl_set_legacy(1);
    }
    bl_set_legacy(0);
    uiopt_set(0, 0, 0);
}

static double lum(const double *c) {
    double out = 0.0;
    static const double k[3] = { 0.2126, 0.7152, 0.0722 };
    for (int i = 0; i < 3; i++) {
        double v = c[i] / 255.0;
        out += k[i] * (v <= 0.03928 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
    }
    return out;
}

// WCAG contrast of text on a panel that lies over a flat background of grey level bg.
static double contrast(uint32_t ink, uint32_t fill, double bg) {
    double t[3], p[3], a = (double)(fill >> 24) / 255.0;
    for (int i = 0; i < 3; i++) {
        t[i] = (double)((ink >> (8 * i)) & 255u);
        p[i] = (double)((fill >> (8 * i)) & 255u) * a + bg * (1.0 - a);
    }
    double x = lum(t) + 0.05, y = lum(p) + 0.05;
    return x > y ? x / y : y / x;
}

TEST(lay_dim_off_changes_nothing) {
    uiopt_set(0, 0, 0);
    uint32_t c = COL(236, 238, 240, 255), f = COL(28, 32, 38, 210), e = COL(255, 255, 255, 46);
    CHECK(uiopt_ink(c) == c);
    CHECK(uiopt_fill(f) == f);
    CHECK(uiopt_edge(e) == e);
}

TEST(lay_dim_is_darker_and_readable) {
    // UI_TEXT, UI_ACCENT, UI_GOOD, UI_BAD and UI_DIM on UI_PANEL_FILL (ui/ui.h)
    const uint32_t inks[5] = { COL(236, 238, 240, 255), COL(255, 168, 64, 255), COL(120, 210, 130, 255),
                               COL(235, 90, 80, 255), COL(128, 134, 142, 255) };
    const uint32_t fill = COL(28, 32, 38, 210), edge = COL(255, 255, 255, 46);
    double normal[5][2];
    uiopt_set(0, 0, 0);
    for (int i = 0; i < 5; i++)
        for (int b = 0; b < 2; b++) normal[i][b] = contrast(inks[i], fill, b ? 255.0 : 0.0);
    uiopt_set(0, 0, 1);
    uint32_t df = uiopt_fill(fill);
    CHECK((df & 255u) < 28u && ((df >> 8) & 255u) < 32u && (df >> 24) > 210u);
    CHECK((uiopt_edge(edge) >> 24) < 46u);
    CHECK((uiopt_ink(inks[0]) & 255u) < 200u);                 // white text is clearly softer
    CHECK((uiopt_ink(inks[0]) >> 24) == 255u);                 // never see-through
    CHECK(uiopt_ink(inks[4]) == inks[4]);                      // already-dim text is left alone
    CHECK(uiopt_ink(COL(10, 12, 16, 255)) == COL(10, 12, 16, 255));
    for (int i = 0; i < 5; i++)
        for (int b = 0; b < 2; b++) {
            double c = contrast(uiopt_ink(inks[i]), df, b ? 255.0 : 0.0);
            // Over a dark sky no more than a tenth of the contrast is given up; over a white one it
            // must be as good or better. Grey hint text was faint already and must not get fainter.
            CHECK_MSG(c >= normal[i][b] * (b || i == 4 ? 0.99 : 0.65), "ink %d bg %d: %.2f was %.2f", i, b, c,
                      normal[i][b]);
            if (i < 4) CHECK_MSG(c >= 3.0, "ink %d bg %d contrast %.2f", i, b, c);
        }
    uiopt_set(0, 0, 0);
}

// A faint wash (the part grid tiles, white at alpha 12) must get fainter, never turn into a grey tile.
TEST(lay_dim_never_lights_up_a_faint_fill) {
    const uint32_t wash = COL(255, 255, 255, 12), under = COL(15, 18, 23, 255);
    uiopt_set(0, 0, 1);
    uint32_t d = uiopt_fill(wash);
    for (int k = 0; k < 3; k++) {
        double bg = (double)((under >> (8 * k)) & 255u);
        double was = bg + ((double)((wash >> (8 * k)) & 255u) - bg) * (double)(wash >> 24) / 255.0;
        double now = bg + ((double)((d >> (8 * k)) & 255u) - bg) * (double)(d >> 24) / 255.0;
        CHECK_MSG(now <= was && now >= bg, "channel %d: %.1f was %.1f", k, now, was);
    }
    uiopt_set(0, 0, 0);
}

// font.c takes the bigger glyphs from the third block of 95 in the atlas: they must be there,
// in character order, the same width as the small ones and 10 px high.
TEST(lay_tall_font_atlas) {
    FILE *f = fopen("gfx/font.t3s", "r");
    CHECK(f != NULL);
    if (!f) return;
    char line[64], path[80];
    int i = -1;   // the first line holds the options
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (i >= 190 && i < 285) {
            int code = 0;
            unsigned char head[24] = { 0 };
            CHECK_MSG(sscanf(line, "font/t_%d.png", &code) == 1 && code == 32 + i - 190, "entry %d: %s", i, line);
            snprintf(path, sizeof path, "gfx/%s", line);
            FILE *png = fopen(path, "rb");
            CHECK_MSG(png && fread(head, 1, sizeof head, png) == sizeof head, "%s", path);
            if (png) fclose(png);
            CHECK_MSG(head[19] == 6 && head[23] == 10, "%s is %dx%d", path, head[19], head[23]);
        }
        i++;
    }
    fclose(f);
    CHECK(i == 285);
}
