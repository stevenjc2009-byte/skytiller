// test_ui_audit2.c - UI geometry / text audit, part 2 (2026-12-07, tag -auui2): the screens test_ui_audit.c did not
// cover. Strings drawn in 3DS-only files are read as text or rebuilt with the same format; sizes are the font's
// (small cell 6 px, big 12 px, gfx/font.h). What it pins:
//   - the map header's WARP line stays inside its 132 px panel at the top warp level;
//   - the DEBUG MENU's message (up to 31 letters online) wraps inside its 158 px button column, in both hands,
//     and the debug menu's buttons are fingertips that overlap nothing;
//   - FLIGHT LOG values keep their columns; the map's orbit / node rows keep label and value apart;
//   - the builder's part card rows keep label and value apart; the type name leaves room for ON ROCKET;
//   - no UI source file holds a character the font has no glyph for (it draws '?').
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "sim/bodies.h"
#include "sim/flightlog.h"
#include "sim/parts.h"
#include "sim/part_class.h"
#include "sim/world.h"
#include "../source/game/debugmenu_msg.h"
#include "../source/game/debugmenu_net.h"
#include "../source/game/hud_nums.h"
#include "../source/game/mapview_fmt.h"

#define GLYPH2 6.0f

static int slurp2(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

// The number after "#define NAME " in a source text, -1 when absent.
static double def_num(const char *src, const char *name) {
    char key[64];
    const char *p;
    snprintf(key, sizeof key, "#define %s ", name);
    p = strstr(src, key);
    return p ? strtod(p + strlen(key), NULL) : -1.0;
}

// ---- map header: WARP x100000  B: STOP ----

// mapview_info.c draws it at x 12 in the 132 px panel (x 4..136): the text must end 4 px inside the edge.
TEST(uiaudit2_map_warp_line_fits_header_panel) {
    static char src[24000];
    const char *p;
    char fmt[48], out[64];
    int i, n;
    CHECK(slurp2("source/game/mapview_info.c", src, sizeof src));
    p = strstr(src, "mv_warp_active() ? \"");
    CHECK(p != NULL);
    if (!p) return;
    p += strlen("mv_warp_active() ? \"");
    n = (int)(strchr(p, '"') - p);
    CHECK(n > 0 && n < (int)sizeof fmt);
    memcpy(fmt, p, (size_t)n);
    fmt[n] = 0;
    for (i = 0; i < world_warp_count; i++) {
        snprintf(out, sizeof out, fmt, (double)world_warp_levels[i]);
        CHECK_MSG(12.0f + (float)strlen(out) * GLYPH2 <= 136.0f - 4.0f, "'%s' is %d px, panel text ends at 132",
                  out, (int)(strlen(out) * GLYPH2));
    }
}

// ---- DEBUG MENU ----

// Every text debugmenu.c can show under the buttons: the refusals (online), its own messages, the teleport results.
static void debug_msgs_check(const char *txt) {
    char wrapped[64];
    int lines = dbgm_wrap(wrapped, (int)sizeof wrapped, txt, 26), l;
    const char *s = wrapped;
    CHECK_MSG(lines >= 1 && lines <= 2, "'%s'", txt);
    for (l = 0; l < lines; l++) {
        const char *e = strchr(s, '\n');
        int len = e ? (int)(e - s) : (int)strlen(s);
        CHECK_MSG(len <= 26, "'%s' line %d is %d letters, the column holds 26", txt, l, len);
        s = e ? e + 1 : s + len;
    }
}

TEST(uiaudit2_debug_messages_wrap_into_the_column) {
    static char src[24000], net[8000];
    const char *p;
    int i, k;
    char b[64];
    World *w;
    DbgNet n = { 1, 1, 1 };
    CHECK(slurp2("source/game/debugmenu.c", src, sizeof src));
    CHECK(slurp2("source/game/debugmenu_net.c", net, sizeof net));
    // the drawing code must really use the wrap (else the longest refusal is 186 px in a 158 px column, centred at
    // x 235: it ends at 328 on a 320 px screen and, left-handed, starts at -8)
    CHECK_MSG(strstr(src, "dbgm_wrap(") != NULL, "debugmenu.c draws its message without dbgm_wrap");
    CHECK(strstr(src, "debugmenu_msg.h") != NULL);
    // the refusals: every literal returned by dbg_refusal
    for (p = strstr(net, "return \""); p; p = strstr(p + 1, "return \"")) {
        const char *q = p + strlen("return \""), *e = strchr(q, '"');
        int len = (int)(e - q);
        if (len <= 0 || len >= (int)sizeof b) continue;
        memcpy(b, q, (size_t)len);
        b[len] = 0;
        debug_msgs_check(b);
    }
    // the ones debugmenu.c sets itself
    for (p = strstr(src, "set_msg(\""); p; p = strstr(p + 1, "set_msg(\"")) {
        const char *q = p + strlen("set_msg(\""), *e = strchr(q, '"');
        int len = (int)(e - q);
        if (len <= 0 || len >= (int)sizeof b) continue;
        memcpy(b, q, (size_t)len);
        b[len] = 0;
        debug_msgs_check(b);
    }
    debug_msgs_check("MAP: FLY HERE OFFERED");
    debug_msgs_check("HEAT DOES NO DAMAGE");
    debug_msgs_check("FUEL NEVER RUNS OUT");
    debug_msgs_check("NO DEBRIS TO CLEAR");
    for (k = 1; k <= 99999; k = k < 10 ? k + 1 : k * 10 + 9) {
        snprintf(b, sizeof b, "CLEAR %d DEBRIS? TAP AGAIN", k);
        debug_msgs_check(b);
        snprintf(b, sizeof b, "CLEARED %d DEBRIS", k);
        debug_msgs_check(b);
    }
    for (i = 0; i < BODY_COUNT; i++) {
        snprintf(b, sizeof b, "NO SURFACE ON %s", g_bodies[i].name);
        debug_msgs_check(b);
    }
    debug_msgs_check("STEEP GROUND 90 DEG");
    // the refusal with the real function (the literals above come from the source text)
    w = calloc(1, sizeof *w);
    CHECK(w != NULL);
    if (w) {
        const char *why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
        if (why) debug_msgs_check(why);
        free(w);
    }
}

TEST(uiaudit2_dbgm_wrap_rules) {
    char o[64];
    CHECK(dbgm_wrap(o, sizeof o, "SHORT TEXT", 26) == 1 && strcmp(o, "SHORT TEXT") == 0);
    CHECK(dbgm_wrap(o, sizeof o, "ANOTHER PLAYER'S PARTS ON BOARD", 26) == 2);
    CHECK(strcmp(o, "ANOTHER PLAYER'S PARTS ON\nBOARD") == 0);
    CHECK(dbgm_wrap(o, sizeof o, "ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEF", 26) == 1);   // no space: stays one line
    CHECK(dbgm_wrap(o, 8, "ABCDEFGHIJ", 26) == 1 && strlen(o) == 7);                // cut to the buffer
}

// The debug menu's bottom screen: sizes from the #defines, both hands.
TEST(uiaudit2_debug_menu_geometry) {
    static char src[24000];
    double LIST_X, LIST_W, LIST_Y, LIST_H, ACT_W, ACT_Y, ACT_H, ACT_GAP, TOG_Y, TOG2_Y, TOG_W, TOG_H, HELP_Y, MSG_Y,
        BACK_Y, BACK_H;
    int left;
    CHECK(slurp2("source/game/debugmenu.c", src, sizeof src));
    LIST_X = def_num(src, "LIST_X");
    LIST_W = def_num(src, "LIST_W");
    LIST_Y = def_num(src, "LIST_Y");
    LIST_H = def_num(src, "LIST_H");
    ACT_W = def_num(src, "ACT_W");
    ACT_Y = def_num(src, "ACT_Y");
    ACT_H = def_num(src, "ACT_H");
    ACT_GAP = def_num(src, "ACT_GAP");
    TOG_Y = def_num(src, "TOG_Y");
    TOG2_Y = def_num(src, "TOG2_Y");
    TOG_W = def_num(src, "TOG_W");
    TOG_H = def_num(src, "TOG_H");
    HELP_Y = def_num(src, "HELP_Y");
    MSG_Y = def_num(src, "MSG_Y");
    BACK_Y = def_num(src, "BACK_Y");
    BACK_H = def_num(src, "BACK_H");
    CHECK(LIST_X > 0 && ACT_W > 0 && BACK_H > 0 && TOG_W > 0);
    CHECK_MSG(LIST_W >= 22 && LIST_H >= 22 && ACT_H >= 22 && TOG_H >= 22 && TOG_W >= 22 && BACK_H >= 22, "a target under 22 px");
    // vertical stack (right to left makes no difference)
    CHECK(ACT_Y + 2 * (ACT_H + ACT_GAP) + ACT_H <= TOG_Y);   // the three mode buttons end above the first toggle row
    CHECK(TOG_Y + TOG_H <= TOG2_Y);
    CHECK(TOG2_Y + TOG_H <= HELP_Y);
    CHECK(HELP_Y + 9 + 8 <= MSG_Y - 9 + 0.01);              // two help lines stay above a two-line message (3rd help line hides)
    CHECK(MSG_Y + 8 <= BACK_Y);
    CHECK(BACK_Y + BACK_H <= 240);
    CHECK(2 * TOG_W + 4 <= ACT_W + 0.01);                    // the two toggles side by side
    for (left = 0; left < 2; left++) {
        double actX = left ? 320 - 156 - ACT_W : 156;
        double listW = 2 * LIST_W + 1, listX = left ? 320 - LIST_X - listW : LIST_X;
        CHECK_MSG(actX >= 0 && actX + ACT_W <= 320, "left=%d actions off screen", left);
        CHECK_MSG(listX >= 0 && listX + listW <= 320, "left=%d list off screen", left);
        CHECK_MSG(actX + ACT_W <= listX || listX + listW <= actX, "left=%d list and actions overlap", left);
        // the message is centred on the action column: a full 26 letter line stays on screen
        CHECK(actX + ACT_W * 0.5 - 26 * 3.0 >= 0 && actX + ACT_W * 0.5 + 26 * 3.0 <= 320);
    }
    CHECK(LIST_Y + 9 * LIST_H <= 232);   // BODY_COUNT <= 18 (static assert in debugmenu.c): 9 rows
    CHECK(BODY_COUNT <= 18);
}

// Two-line toggle texts in a 77 px button (the name and the state centred, 4 px each side).
TEST(uiaudit2_debug_toggle_texts_fit) {
    static const char *const t[] = { "AUTOPILOT", "CLEAR ALL", "DEBRIS", "TAP AGAIN", "FUEL", "HEAT", "INFINITE", "NORMAL",
                                     "NO DAMAGE", "ON", "OFF", "CLEAR 99999?" };
    size_t i;
    char nm[12];
    for (i = 0; i < sizeof t / sizeof *t; i++) {
        snprintf(nm, sizeof nm, "%s", t[i]);   // debugmenu.c keeps the "CLEAR %d?" name in char[12]
        CHECK_MSG(strlen(nm) * GLYPH2 <= 77 - 8, "'%s'", nm);
    }
}

// ---- FLIGHT LOG ----

// Top screen: right-aligned columns 70 px apart; the first also clears the 15 letter craft name (ends x 104).
// Bottom screen: BIG values from x 294 leftwards must clear "FARTHEST LANDING" (x 26 + 96).
// Ranges: distances to 1e13 m (Neptune's orbit is 4.5e12), speeds to 1e6 m/s, times to 1e10 s (317 years).
TEST(uiaudit2_flightlog_values_fit_columns) {
    char b[24];
    int k;
    double v;
    for (k = 0; k < FLOG_KINDS; k++) {
        double top = k == FLOG_SPEED ? 1e6 : k == FLOG_TIME ? 1e10 : 1e13;
        for (v = 0.5; v <= top; v *= 1.37) {
            flog_text(b, (int)sizeof b, k, v);
            CHECK_MSG(strlen(b) * GLYPH2 <= 66.0f, "kind %d value %g -> '%s' is %d px, a column holds 66", k, v, b,
                      (int)(strlen(b) * GLYPH2));
            CHECK_MSG(strlen(b) * 12.0f <= 294.0f - 122.0f - 6.0f, "kind %d '%s' BIG overruns the best-of-all label", k, b);
        }
    }
    // the cap itself (1e15 m, the biggest a log file may hold) still clears the bottom screen's label
    flog_text(b, (int)sizeof b, FLOG_LAND, 1e15);
    CHECK(strlen(b) * 12.0f <= 294.0f - 122.0f - 6.0f);
}

// ---- map info panels (mapview_info.c) ----

// Orbit panel: 132 wide, rows from x+8 to x+124 (116 px) with label left and value right. Node panel 194: 178 px.
TEST(uiaudit2_map_rows_keep_label_and_value_apart) {
    int i;
    char d[32], t[32];
    const double dists[] = { 0.4, 999.0, 5e4, 7e5, 4e8, 5e10, 1e12, 1e13, -3e4, -1e9 };
    const double times[] = { 5.0, 3500.0, 7e4, 9e6, 1e10 };
    size_t a, c;
    for (i = 0; i < BODY_COUNT; i++) {
        size_t nl = strlen(g_bodies[i].name);
        // ENCOUNTER <body name> : 9 + name letters, 12 px apart
        CHECK_MSG((9 + nl) * GLYPH2 + 12.0f <= 116.0f, "ENCOUNTER row with '%s' is %d px of 116", g_bodies[i].name,
                  (int)((9 + nl) * GLYPH2 + 12.0f));
        // node panel THEN row: "<BODY> PE <dist>" right, THEN left (178 px)
        for (a = 0; a < sizeof dists / sizeof *dists; a++) {
            char r[64];
            mv_fmt_dist(d, (int)sizeof d, dists[a]);
            snprintf(r, sizeof r, "%s PE %s", g_bodies[i].name, d);
            CHECK_MSG((4 + strlen(r)) * GLYPH2 + 12.0f <= 178.0f, "THEN row '%s'", r);
        }
    }
    for (a = 0; a < sizeof dists / sizeof *dists; a++) {
        mv_fmt_dist(d, (int)sizeof d, dists[a]);
        CHECK_MSG((8 + strlen(d)) * GLYPH2 + 12.0f <= 116.0f, "PE THERE '%s'", d);
    }
    for (c = 0; c < sizeof times / sizeof *times; c++) {
        mv_fmt_time(t, (int)sizeof t, times[c]);
        CHECK_MSG((12 + strlen(t)) * GLYPH2 + 12.0f <= 178.0f, "TIME TO NODE '%s'", t);
        {
            char r[40];
            snprintf(r, sizeof r, "LEAVES IN %s", t);
            CHECK_MSG((4 + strlen(r)) * GLYPH2 + 12.0f <= 178.0f, "THEN row '%s'", r);
        }
    }
}

// The planned-burn panel (hud_extra.c): 138 px wide, text from +6: 22 letters.
TEST(uiaudit2_planned_burn_text_fits) {
    char b[40];
    const double waits[] = { 0.0, 5.0, 3700.0, 9e4, 1e12 };
    const double lefts[] = { 0.0, 5.5, 1234.0, 99999.0, 1e6 };
    size_t i, j;
    for (i = 0; i < sizeof waits / sizeof *waits; i++)
        for (j = 0; j < sizeof lefts / sizeof *lefts; j++) {
            hudn_burn_text(waits[i], lefts[j], b, (int)sizeof b);
            CHECK_MSG(strlen(b) <= 22, "'%s' is %d letters of 22", b, (int)strlen(b));
        }
}

// ---- builder part card (builder_stats.c): 26 letters a line, 12 for a half-width item ----

TEST(uiaudit2_part_card_rows_fit) {
    int i;
    char v[48];
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        const char *t = part_type_name(i);
        // the type is drawn left, "ON ROCKET" (9) right: a space between
        CHECK_MSG(strlen(t) + 1 + 9 <= 26, "part %d type '%s' collides with ON ROCKET", i, t);
        snprintf(v, sizeof v, "%.0f K", (double)d->maxTemp);
        CHECK_MSG(strlen("MAX TEMP") + 1 + strlen(v) <= 26, "part %d '%s'", i, v);
        if (d->jetMach > 0.0f) {
            snprintf(v, sizeof v, "MACH %.0f", (double)d->jetMach);
            CHECK_MSG(strlen("NEEDS AIR, UP TO") + 1 + strlen(v) <= 26, "part %d '%s'", i, v);
        }
        if (d->ispVac > 0.0f) {
            snprintf(v, sizeof v, "%.0f / %.0f s", (double)d->ispVac, (double)d->ispSl);
            CHECK_MSG(strlen(d->ispVac >= 1000.0f ? "ISP VAC/SEA" : "ISP VAC / SEA") + 1 + strlen(v) <= 26, "part %d '%s'", i, v);
        }
        if (d->ecRate != 0.0f) {
            snprintf(v, sizeof v, "%+.2f EC/s", (double)d->ecRate);
            CHECK_MSG(strlen("MAKES WHEN ON") + 1 + strlen(v) <= 26, "part %d '%s'", i, v);
        }
    }
}

// ---- glyphs ----

// The font has glyphs for ASCII 32..126 and nothing else: a byte outside it in a UI source file would draw '?'.
TEST(uiaudit2_ui_sources_are_plain_ascii) {
    static const char *const files[] = {
        "goals_view", "hud_rdv", "hud", "hud_bottom", "hud_gauges", "hud_nav", "hud_xfer", "hud_extra", "hud_nums",
        "mapview_info", "mapview_panel", "mapview_mark", "settings_scene", "menu", "title", "menu_common", "debugmenu",
        "debugmenu_move", "debugmenu_place", "flight_pause", "flight_log", "saves", "builder_menu", "builder_stats",
        "tutorial", "tutor_step", "debugmenu_msg"
    };
    static char src[80000];
    size_t f, i;
    for (f = 0; f < sizeof files / sizeof *files; f++) {
        char path[96];
        int hit = 0;
        snprintf(path, sizeof path, "source/game/%s.%s", files[f], strcmp(files[f], "debugmenu_msg") ? "c" : "h");
        if (!slurp2(path, src, sizeof src)) {
            CHECK_MSG(0, "cannot read %s", path);
            continue;
        }
        for (i = 0; src[i] && !hit; i++) {
            unsigned char ch = (unsigned char)src[i];
            if (ch > 126 || (ch < 32 && ch != '\n' && ch != '\r' && ch != '\t')) hit = 1;
        }
        CHECK_MSG(!hit, "%s holds a byte the font cannot draw", path);
    }
}
