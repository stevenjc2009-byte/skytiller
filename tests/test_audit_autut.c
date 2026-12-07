// test_audit_autut.c - stale / wrong player-facing text audit (2026-12-07, tag -autut). Reads source text (cwd is the repo
// root: tools/test.sh cd's there). What it pins:
//   - no string literal in the UI sources names a thing that was removed or renamed (Sun Drum, the old pad cycler and
//     far pads at 600 / 1200 / 1800 m, UTILITY as the heat shield / wheel tab, the old part and category counts);
//   - the tutorial panel lines fit the panel (TUTOR_LINE_LEN - 1 letters, 6 px each, inside the 126 px panel);
//   - the settings help line fits its 300 px panel, and DEBUG MENU's help says it also shows the LEGACY parts tab;
//   - the builder menu labels fit the 150 px rows (28 px for the picture, 6 px per letter);
//   - tools/release.sh tells the truth about how many letters of a note the game shows (UPD_NOTE_LEN - 1);
//   - docs/art/parts-reference.md files the heat shield with the FLAME tab, not under Utility.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "../source/core/siteui.h"

#define AUT_GLYPH 6.0f   // small font cell (gfx/font.h)

static int aut_slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

// Next string literal at or after *p (not inside a // comment or a /* */ comment). Copies its text to out.
static const char *aut_next_lit(const char *p, char *out, size_t cap) {
    while (*p) {
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) p++; if (*p) p += 2; continue; }
        if (*p == '\'') { p++; if (*p == '\\') p++; if (*p) p++; if (*p == '\'') p++; continue; }
        if (*p == '"') {
            size_t n = 0;
            p++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) p++;
                if (n + 1 < cap) out[n++] = *p;
                p++;
            }
            out[n] = 0;
            return *p ? p + 1 : p;
        }
        p++;
    }
    return NULL;
}

static int aut_has_ci(const char *hay, const char *needle) {
    size_t n = strlen(needle), i, j;
    for (i = 0; hay[i]; i++) {
        for (j = 0; j < n && hay[i + j] && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j]); j++) {}
        if (j == n) return 1;
    }
    return 0;
}

// ---- no stale names in what the player reads ----

TEST(autut_no_removed_names_in_ui_strings) {
    static const char *const files[] = {
        "tutor_step", "tutorial", "goals_view", "flight_pause", "builder_bot", "builder_menu", "builder_stats",
        "builder_top", "builder_site", "builder_site_draw", "builder_legacy", "builder_io", "builder_starters",
        "builder_edit", "builder_paint", "builder_qr_draw", "debugmenu", "debugmenu_place", "settings_scene", "menu",
        "title", "mapview_info", "mapview_panel", "hud_bottom", "hud_systems", "netlobby_draw", "netteam_draw",
        "demo_show", "saves"
    };
    static const char *const stale[] = {
        "SUN DRUM", "FAR PAD", "PAD CYCLE", "CYCLE PAD", "NEXT PAD", "PAD 4", "PAD 5", "600 M PAD", "1200 M PAD",
        "1800 M PAD", "127 PARTS", "126 PARTS", "131 PARTS", "130 PARTS", "8 CATEGORIES", "EIGHT CATEGORIES",
        "11 CATEGORIES", "UTILITY TAB", "UTILITY: HEAT", "POWER TAB: SUN", "NINE SLOTS", "9 SLOTS", "5 BERTHS",
        "FIVE BERTHS", "BMI_PAD"
    };
    static char src[120000];
    char lit[300];
    size_t f, k;
    for (f = 0; f < sizeof files / sizeof *files; f++) {
        char path[96];
        const char *p;
        snprintf(path, sizeof path, "source/game/%s.c", files[f]);
        if (!aut_slurp(path, src, sizeof src)) { CHECK_MSG(0, "cannot read %s", path); continue; }
        for (p = src; (p = aut_next_lit(p, lit, sizeof lit)) != NULL;)
            for (k = 0; k < sizeof stale / sizeof *stale; k++)
                CHECK_MSG(!aut_has_ci(lit, stale[k]), "%s: string \"%s\" names removed / wrong thing '%s'", path, lit, stale[k]);
    }
}

// ---- tutorial panel ----

TEST(autut_tutorial_lines_fit_the_panel) {
    static char src[24000], hdr[4000];
    char lit[300];
    const char *p, *end;
    int checked = 0;
    double lineLen;
    CHECK(aut_slurp("source/game/tutor_step.c", src, sizeof src));
    CHECK(aut_slurp("source/game/tutor_step.h", hdr, sizeof hdr));
    p = strstr(hdr, "#define TUTOR_LINE_LEN ");
    CHECK(p != NULL);
    lineLen = p ? strtod(p + strlen("#define TUTOR_LINE_LEN "), NULL) : 0.0;
    p = strstr(src, "k_text[TS_COUNT] = {");
    end = p ? strstr(p, "\n};") : NULL;
    CHECK(p && end);
    for (; p && end && (p = aut_next_lit(p, lit, sizeof lit)) != NULL && p < end;) {
        // panel 126 px wide, text from x + 6: the longest line must end 4 px inside the edge
        CHECK_MSG((double)strlen(lit) <= lineLen - 1.0, "tutorial text '%s' is %d letters, the line holds %d", lit, (int)strlen(lit),
                  (int)lineLen - 1);
        CHECK_MSG(6.0f + (float)strlen(lit) * AUT_GLYPH <= 126.0f - 4.0f, "tutorial text '%s' runs out of the panel", lit);
        checked++;
    }
    CHECK_MSG(checked > 60, "only %d tutorial strings found", checked);
    // the lines tutor_text() builds itself
    CHECK(strlen("TURN TO THE RIGHT") <= 19 && strlen("KEEP BURNING UNTIL") <= 19 && strlen("PE IS OVER 30 KM.") <= 19 &&
          strlen("DOWN SAFELY. REVERT") <= 19 && strlen("LAUNCH, ORBIT AND") <= 19);
}

// ---- settings help ----

TEST(autut_settings_help_fits_and_debug_names_legacy) {
    static char src[16000];
    char lit[300];
    const char *p, *end;
    int sawDebug = 0;
    int idx = 0, n = 0;
    CHECK(aut_slurp("source/game/settings_scene.c", src, sizeof src));
    p = strstr(src, "k_help[S_COUNT] = {");
    end = p ? strstr(p, "\n};") : NULL;
    CHECK(p && end);
    for (; p && end && (p = aut_next_lit(p, lit, sizeof lit)) != NULL && p < end; idx++) {
        // drawn centred at x 200 inside the 300 px panel (x 50..350): 6 px of margin each side
        CHECK_MSG((float)strlen(lit) * AUT_GLYPH <= 300.0f - 12.0f, "settings help '%s' is %d letters, wider than the panel", lit,
                  (int)strlen(lit));
        if (idx == 4) sawDebug = 1;   // S_DEBUG is the fifth row (SHOW FPS, FRAME RATE, INVERT, SHAKE, DEBUG MENU)
        if (idx == 4) {
            CHECK_MSG(aut_has_ci(lit, "LEGACY"), "DEBUG MENU help '%s' does not say it also shows the LEGACY builder parts", lit);
            CHECK_MSG(aut_has_ci(lit, "PAUSE"), "DEBUG MENU help '%s' does not mention the pause menu", lit);
        }
        n++;
    }
    CHECK(sawDebug);
    CHECK_MSG(n == 12, "expected 12 settings help lines, found %d", n);
}

// ---- builder menu labels ----

TEST(autut_builder_menu_labels_fit_the_rows) {
    static char src[24000];
    char lit[300];
    const char *p, *end;
    int n = 0;
    CHECK(aut_slurp("source/game/builder_bot.c", src, sizeof src));
    p = strstr(src, "s_menuLabel[BMI_COUNT] = {");
    end = p ? strstr(p, "};") : NULL;
    CHECK(p && end);
    for (; p && end && (p = aut_next_lit(p, lit, sizeof lit)) != NULL && p < end;) {
        // builder_bot.c draw_menu: the picture takes 28 px from the row's left edge, the label ends 4 px inside it
        CHECK_MSG(28.0f + (float)strlen(lit) * AUT_GLYPH <= SU_MENU_W - 4.0f, "builder menu label '%s' is wider than its row", lit);
        for (const char *c = lit; *c; c++)
            CHECK_MSG(!islower((unsigned char)*c), "builder menu label '%s' is not all capitals", lit);
        n++;
    }
    CHECK_MSG(n == 9, "expected 9 builder menu labels, found %d", n);
    CHECK(strstr(src, "\"CHANGE LAUNCH SITE\"") != NULL);
}

// ---- release notes ----

TEST(autut_release_script_states_the_note_limit) {
    static char sh[6000], hdr[2000];
    const char *p = NULL;
    double len;
    CHECK(aut_slurp("tools/release.sh", sh, sizeof sh));
    CHECK(aut_slurp("source/net/updfeed.h", hdr, sizeof hdr));
    p = strstr(hdr, "#define UPD_NOTE_LEN ");
    CHECK(p != NULL);
    len = p ? strtod(p + strlen("#define UPD_NOTE_LEN "), NULL) - 1.0 : 0.0;   // the game keeps LEN - 1 letters
    {
        char want[96];
        snprintf(want, sizeof want, "game shows the first %d letters", (int)len);
        CHECK_MSG(strstr(sh, want) != NULL, "tools/release.sh usage line does not say '%s'", want);
    }
    CHECK_MSG(strstr(sh, "47 letters each") == NULL, "tools/release.sh still promises 47 letters each as a hard limit");
}

// ---- docs ----

TEST(autut_art_reference_files_heat_shield_with_flame) {
    static char md[40000];
    const char *u, *e;
    char sect[8000];
    size_t n;
    CHECK(aut_slurp("docs/art/parts-reference.md", md, sizeof md));
    u = strstr(md, "## Utility");
    e = u ? strstr(u + 4, "\n## ") : NULL;
    CHECK(u && e);
    n = u && e ? (size_t)(e - u) : 0;
    if (n >= sizeof sect) n = sizeof sect - 1;
    if (u) memcpy(sect, u, n);
    sect[n] = 0;
    CHECK_MSG(!aut_has_ci(sect, "| Heat shield"), "the Heat shield row is still under Utility (it is on the FLAME tab)");
    CHECK_MSG(aut_has_ci(md, "## Flame"), "no Flame section in docs/art/parts-reference.md");
}
