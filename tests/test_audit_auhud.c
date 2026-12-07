// test_audit_auhud.c - text-fit audit of the 3DS screens (2026-12-07, tag -auhud). The font is monospaced (gfx/font.h):
// a letter is 6 px wide in the small font and 12 px in FONT_BIG, times the scale (1.0 everywhere here), so the width of a
// line is letters * cell. Each check below rebuilds the worst string a screen can draw from the real tables or the real
// format string (read from the 3DS-only source as text, cwd is the repo root) and compares it with the box width read from
// the same source. What it pins:
//   - the multiplayer ask bar on the flight HUD (netteam.c netteam_ask_draw) at every warp level;
//   - the overwrite question of the builder (builder_bot.c, builder_qr_draw.c) with the longest slot name;
//   - the "FOUND ... (n PARTS)" line of the QR pick, the map pop-up reasons, the map's body rows and the main menu buttons.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/world.h"
#include "../source/game/mapview_fmt.h"
#include "../source/game/netteam_geom.h"

#define HS 6.0f    // small cell (gfx/font.h)
#define HB 12.0f   // FONT_BIG cell

static int hu_slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

// The number after `key` ("#define PW " or "= { 44.0f, 90.0f, " ...): atof of what follows.
static double hu_num_after(const char *src, const char *key) {
    const char *p = strstr(src, key);
    return p ? atof(p + strlen(key)) : -1.0;
}

// The first string literal at or after `from`, without quotes, into out. Returns the pointer past it, NULL when none.
static const char *hu_lit(const char *from, char *out, size_t cap) {
    const char *p = strchr(from, '"'), *q;
    size_t n = 0;
    if (!p) return NULL;
    for (q = p + 1; *q && *q != '"' && n + 1 < cap; q++) {
        if (*q == '\\' && q[1]) q++;
        out[n++] = *q;
    }
    out[n] = 0;
    return *q == '"' ? q + 1 : NULL;
}

// ---- 1. the ask bar: WARP TOGETHER <level>x on the HUD (netteam.c) ----

// What netteam_ask_draw does with the label: FONT_BIG only when gated by ntg_ask_big (netteam_geom.h), else always big.
static int hu_ask_drawn_big(const char *src, int chars, float box) {
    const char *fn = strstr(src, "int netteam_ask_draw(");
    const char *dr = fn ? strstr(fn, "font_draw(mid, y + ") : NULL;
    const char *end = dr ? strchr(dr, ';') : NULL;
    char stmt[256];
    size_t n;
    if (!dr || !end) return -1;
    n = (size_t)(end - dr) < sizeof stmt - 1 ? (size_t)(end - dr) : sizeof stmt - 1;
    memcpy(stmt, dr, n);
    stmt[n] = 0;
    if (!strstr(stmt, "FONT_BIG")) return 0;
    // gated: the helper is called between the function head and this draw, and FONT_BIG sits behind a `?`
    if (strchr(stmt, '?')) {
        char head[1024];
        size_t m = (size_t)(dr - fn) < sizeof head - 1 ? (size_t)(dr - fn) : sizeof head - 1;
        memcpy(head, fn, m);
        head[m] = 0;
        if (strstr(head, "ntg_ask_big(")) return ntg_ask_big(chars, box);
    }
    return 1;
}

TEST(auhud_ask_bar_fits_at_every_warp_level) {
    static char net[60000], hud[120000];
    char fmt[64], label[64];
    float box, btn;
    int lv, drawBig;
    CHECK(hu_slurp("source/game/netteam.c", net, sizeof net));
    CHECK(hu_slurp("source/game/hud_bottom.c", hud, sizeof hud));
    // box: YES button = R_GAUGES width (hud_bottom.c:53, 272) - NO_W (netteam.c:181, 52) - 4  -> 216
    box = (float)(hu_num_after(hud, "R_GAUGES = { 44.0f, 90.0f, ") - hu_num_after(net, "#define NO_W ") - 4.0);
    CHECK_NEAR(box, 216.0f, 0.01f);
    CHECK(hu_lit(strstr(net, "void netteam_ask_label") ? strstr(net, "snprintf(out, (size_t)n, ") : "", fmt, sizeof fmt) != NULL);
    CHECK(strstr(fmt, "WARP TOGETHER") == fmt);
    for (lv = 1; lv < world_warp_count; lv++) {
        char lvl[24];
        snprintf(lvl, sizeof lvl, "%.0fx", (double)world_warp_levels[lv]);   // ffmt_warp "WARP %.0fx" without "WARP "
        snprintf(label, sizeof label, "WARP TOGETHER %s", lvl);
        drawBig = hu_ask_drawn_big(net, (int)strlen(label), box);
        CHECK(drawBig >= 0);
        CHECK_MSG((float)strlen(label) * (drawBig ? HB : HS) <= box, "ask bar '%s' is %.0f px in a %.0f px button", label,
                  (double)strlen(label) * (double)(drawBig ? HB : HS), (double)box);
    }
    // the same label on the TEAM page (netteam_draw.c R_WARP, 147 px) and the map button (mapview_btns.h B_WARP, 152 px) is small
    {
        static char td[40000];
        CHECK(hu_slurp("source/game/netteam_draw.c", td, sizeof td));
        btn = (float)hu_num_after(td, "R_WARP = { 10.0f, 104.0f, ");
        CHECK_NEAR(btn, 147.0f, 0.01f);
        snprintf(label, sizeof label, "WARP TOGETHER %.0fx", (double)world_warp_levels[world_warp_count - 1]);
        CHECK_MSG((float)strlen(label) * HS <= btn, "TEAM page label '%s' wider than %.0f px", label, (double)btn);
        CHECK_MSG((float)strlen(label) * HS <= 152.0f, "map button label '%s' wider than 152 px", label);
    }
}

// ---- 2. the builder's overwrite question (panel 252 px: builder_bot.c:313, builder_qr_draw.c:104) ----

// The format string of the font_drawf that draws a slot name at y 110, in the file `path`.
static int hu_overwrite_fmt(const char *path, char *fmt, size_t cap) {
    static char src[160000];
    const char *p;
    if (!hu_slurp(path, src, sizeof src)) return 0;
    p = strstr(src, "font_drawf(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, ");
    if (!p) return 0;
    return hu_lit(p + strlen("font_drawf(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "), fmt, cap) != NULL;
}

TEST(auhud_overwrite_question_fits_the_modal_panel) {
    static const char *const files[] = { "source/game/builder_bot.c", "source/game/builder_qr_draw.c" };
    char fmt[96], line[160], nm[20];
    int f, i, parts;
    for (f = 0; f < 2; f++) {
        CHECK_MSG(hu_overwrite_fmt(files[f], fmt, sizeof fmt), "%s: overwrite format not found", files[f]);
        // slotName is char[16] (15 letters); a design holds up to CRAFT_MAX_PARTS (120) parts: 3 digits
        for (i = 0; i < 15; i++) nm[i] = 'W';
        nm[15] = 0;
        parts = 120;
        snprintf(line, sizeof line, fmt, nm, parts);
        CHECK_MSG((float)strlen(line) * HS <= 252.0f, "%s: '%s' is %.0f px in the 252 px panel", files[f], line,
                  (double)strlen(line) * (double)HS);
    }
}

TEST(auhud_qr_pick_found_line_fits) {
    static char src[160000];
    const char *p;
    char fmt[96], line[160], nm[20];
    int i;
    CHECK(hu_slurp("source/game/builder_qr_draw.c", src, sizeof src));
    p = strstr(src, "font_drawf(160.0f, 42.0f, 1.0f, UI_GOOD, FONT_CENTER, ");
    CHECK(p != NULL);
    if (!p) return;
    CHECK(hu_lit(p + strlen("font_drawf(160.0f, 42.0f, 1.0f, UI_GOOD, FONT_CENTER, "), fmt, sizeof fmt) != NULL);
    for (i = 0; i < 19; i++) nm[i] = 'W';   // wsfmt_display_name into char nm[20]
    nm[19] = 0;
    snprintf(line, sizeof line, fmt, nm, 120);
    CHECK_MSG((float)strlen(line) * HS <= 252.0f, "'%s' is %.0f px in the 252 px panel", line, (double)strlen(line) * (double)HS);
}

// ---- 3. the map ----

// Every string literal in the initializer that follows `anchor` (up to its ';').
static int hu_lits(const char *src, const char *anchor, char out[][40], int max) {
    const char *p = strstr(src, anchor), *end = p ? strchr(p, ';') : NULL;
    int n = 0;
    if (!p) return -1;
    p = strchr(p, '{');
    while (p && end && p < end && n < max) {
        const char *q = strchr(p, '"');
        if (!q || q > end) break;
        p = hu_lit(q, out[n], 40);
        n++;
    }
    return n;
}

TEST(auhud_map_popup_reasons_fit_the_popup) {
    static char src[80000];
    char why[8][40];
    float pw;
    int n, i;
    CHECK(hu_slurp("source/game/mapview_popup.c", src, sizeof src));
    pw = (float)hu_num_after(src, "#define PW ");   // mapview_popup.c:17, 108 px, text centred at the box middle
    CHECK_NEAR(pw, 108.0f, 0.01f);
    n = hu_lits(src, "k_why[] =", why, 8);
    CHECK(n >= 4);
    for (i = 0; i < n; i++)
        CHECK_MSG((float)strlen(why[i]) * HS <= pw, "pop-up reason '%s' is %.0f px in a %.0f px box", why[i],
                  (double)strlen(why[i]) * (double)HS, (double)pw);
    // the three words on its buttons (button width PW - 8)
    CHECK((float)strlen("TIME WARP HERE") * HS <= pw - 8.0f);
    CHECK((float)strlen("MOVE NODE HERE") * HS <= pw - 8.0f);
}

TEST(auhud_map_rows_with_body_names_and_distances_fit) {
    int b, i;
    size_t longest = 0;
    static const double dist[] = { -999.0, -99949.0, -999499.0, -99949999.0, -999499999.0, 99.9e9, -6.0e12, 1.5e13 };
    char d[32];
    size_t wd = 0;
    for (b = 0; b < BODY_COUNT; b++)
        if (strlen(g_bodies[b].name) > longest) longest = strlen(g_bodies[b].name);
    for (i = 0; i < (int)(sizeof dist / sizeof *dist); i++) {
        mv_fmt_dist(d, sizeof d, dist[i]);
        if (strlen(d) > wd) wd = strlen(d);
    }
    // orbit panel (mapview_info.c:12-13, PW 132, 8 px each side): ENCOUNTER <body>, PE THERE <distance>, one glyph apart
    CHECK_MSG((float)(strlen("ENCOUNTER") + longest + 1) * HS <= 132.0f - 16.0f, "ENCOUNTER row, body of %d letters", (int)longest);
    CHECK_MSG((float)(strlen("PE THERE") + wd + 1) * HS <= 132.0f - 16.0f, "PE THERE row, distance of %d letters", (int)wd);
    // node panel (LW 194, 8 px each side): THEN <body> PE <distance>
    CHECK_MSG((float)(strlen("THEN") + longest + 4 + wd + 1) * HS <= 194.0f - 16.0f, "THEN row");
    // body list (mapview_list.c LW 152, name from x+12)
    CHECK_MSG((float)longest * HS + 12.0f <= 152.0f, "body list name of %d letters", (int)longest);
    // craft list: name 13 letters from x+12, distance right at LW-2: they must not meet
    CHECK_MSG(12.0f + 13.0f * HS + (float)wd * HS <= 152.0f - 2.0f, "craft row name + distance");
}

// ---- 4. the main menu's big labels (menu.c: left pair button 112 px, right one 260 - 112 - 6 = 142 px) ----

TEST(auhud_main_menu_labels_fit_their_buttons) {
    static char src[40000];
    char lab[12][40];
    float pairW, bigW, rightW;
    int n, i;
    CHECK(hu_slurp("source/game/menu.c", src, sizeof src));
    pairW = (float)hu_num_after(src, "#define PAIR_W ");
    bigW = (float)hu_num_after(src, "#define BTN_W ");
    rightW = bigW - pairW - 6.0f;
    n = hu_lits(src, "k_label[M_COUNT] =", lab, 12);
    CHECK(n == 8);
    for (i = 0; i < n; i++) {
        // buttons 0..3 are full width with a picture (label from x + 56, so 260 - 56); 4..7 stand two in a row, big, centred
        float room = i < 4 ? bigW - 56.0f : (((i - 4) & 1) ? rightW : pairW);
        CHECK_MSG((float)strlen(lab[i]) * HB <= room, "menu label '%s' is %.0f px in %.0f", lab[i],
                  (double)strlen(lab[i]) * (double)HB, (double)room);
    }
}
