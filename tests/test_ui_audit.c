// test_ui_audit.c - UI geometry / text audit (2026-12-07, tag -auui): every map button is a fingertip (>= 22 px),
// on the 320 x 240 bottom screen, mirrors in left-handed play and overlaps no button that shows with it; part
// descriptions wrap into the builder's 2 x 26 character panel lines; every name table is printable ASCII (the
// font has glyphs for 32..126 only; anything else draws '?'); quick messages fit their 98 px buttons.
// Tables that live in 3DS-only files (mapview_list.c, mapview_popup.c, hud_systems.c) are read as text.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_proto.h"
#include "net/ngteam.h"
#include "sim/bodies.h"
#include "sim/parts.h"
#include "sim/part_class.h"
#include "../source/game/mapview_btns.h"
#include "../source/game/netteam_geom.h"
#include "../source/game/builder_logic.h"

#define SCR_W 320.0f
#define SCR_H 240.0f
#define GLYPH 6.0f      // small font cell (gfx/font.h)
#define MIN_TARGET 22.0f

static int printable(const char *s) {
    for (; *s; s++)
        if ((unsigned char)*s < 32 || (unsigned char)*s > 126) return 0;
    return 1;
}

// Read a whole source file (cwd is the repo root: tools/test.sh cd's there). Returns 0 when it cannot.
static int slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return 1;
}

// ---- map buttons (mapview_btns.h) ----

TEST(uiaudit_map_buttons_are_fingertips) {
    int b;
    for (b = 0; b < B_COUNT; b++) {
        CHECK_MSG(k_btn[b][2] >= MIN_TARGET && k_btn[b][3] >= MIN_TARGET, "map button %d is %.0f x %.0f", b,
                  (double)k_btn[b][2], (double)k_btn[b][3]);
        CHECK_MSG(k_btn[b][0] >= 0.0f && k_btn[b][1] >= 0.0f && k_btn[b][0] + k_btn[b][2] <= SCR_W &&
                      k_btn[b][1] + k_btn[b][3] <= SCR_H,
                  "map button %d leaves the screen", b);
        CHECK(SCR_W - k_btn[b][0] - k_btn[b][2] >= 0.0f);   // left-handed mirror stays on screen
    }
}

// Buttons that share a place on purpose (one shows at a time) are listed; every other pair must not overlap.
static int shares_place(int a, int b) {
    int g[2] = { a, b }, i, ok = 0;
    static const int set1[] = { B_DOCK, B_DEL, B_WARP, B_LAND, B_PREV, B_NEXT };   // ORBIT -/+, DOCK, WARP, LAND family
    for (i = 0; i < 2; i++) {
        int j, in = 0;
        for (j = 0; j < (int)(sizeof set1 / sizeof set1[0]); j++) in |= g[i] == set1[j];
        ok += in;
    }
    return ok == 2;
}

TEST(uiaudit_map_buttons_no_stray_overlap) {
    int a, b;
    for (a = 0; a < B_COUNT; a++)
        for (b = a + 1; b < B_COUNT; b++) {
            int ov = k_btn[a][0] < k_btn[b][0] + k_btn[b][2] && k_btn[b][0] < k_btn[a][0] + k_btn[a][2] &&
                     k_btn[a][1] < k_btn[b][1] + k_btn[b][3] && k_btn[b][1] < k_btn[a][1] + k_btn[a][3];
            if (ov && !shares_place(a, b)) CHECK_MSG(0, "map buttons %d and %d overlap", a, b);
        }
}

// ---- TEAM page ----

TEST(uiaudit_team_page_targets) {
    int i;
    NtgRect t = ntg_type(), bk = ntg_back(1);
    for (i = 0; i < NET_SAY_COUNT; i++) {
        NtgRect r = ntg_say(i);
        const char *w = ng_say_words(i);
        CHECK(r.w >= MIN_TARGET && r.h >= MIN_TARGET);
        CHECK(r.x >= 0.0f && r.x + r.w <= SCR_W && r.y >= 0.0f && r.y + r.h <= SCR_H);
        CHECK(printable(w) && strcmp(w, "?") != 0);
        // ui_button draws the label at the small font (netteam_draw.c:154)
        CHECK_MSG((float)strlen(w) * GLYPH <= r.w - 2.0f,
                  "quick message %d '%s' is wider than its button", i, w);
    }
    CHECK(t.w >= MIN_TARGET && t.h >= MIN_TARGET && bk.w >= MIN_TARGET && bk.h >= MIN_TARGET);
    CHECK(t.x + t.w <= SCR_W && t.y + t.h <= SCR_H);
}

// ---- name tables ----

TEST(uiaudit_names_are_printable_ascii) {
    int i;
    for (i = 0; i < BODY_COUNT; i++) CHECK_MSG(printable(g_bodies[i].name), "body %d name", i);
    for (i = 0; i < P_COUNT; i++) {
        CHECK_MSG(g_parts[i].name && printable(g_parts[i].name), "part %d name", i);
        CHECK_MSG(g_parts[i].desc && printable(g_parts[i].desc), "part %d desc", i);
    }
}

// builder_stats.c draws part_type_name(def) and part_size_label() in the 26 character panel (the part's own
// name is not drawn there, so its length is no UI limit).
TEST(uiaudit_part_type_and_size_labels_fit_the_panel) {
    int i;
    char v[28];
    for (i = 0; i < P_COUNT; i++) {
        const char *t = part_type_name(i);
        CHECK(t && printable(t));
        CHECK_MSG(strlen(t) <= 26, "part %d type '%s' wider than the stats panel", i, t);
        v[0] = 0;
        part_size_label(i, NULL, v, (int)sizeof v);
        CHECK(printable(v));
        CHECK_MSG(strlen(v) <= 26, "part %d size label '%s' wider than the stats panel", i, v);
    }
}

// builder_stats.c: the description is wrapped to 2 lines of 26 characters; a third line would be cut off.
TEST(uiaudit_part_descs_wrap_in_two_lines) {
    int i;
    for (i = 0; i < P_COUNT; i++) {
        const char *txt = g_parts[i].desc, *rest = NULL;
        int ln, n;
        for (ln = 0; ln < 2 && *txt; ln++) {
            n = bl_wrap(txt, 26, &rest);
            CHECK(n >= 1 && n <= 26);
            txt = rest;
        }
        CHECK_MSG(*txt == 0, "part %d '%s' desc needs a third line: '%s'", i, g_parts[i].name, txt);
    }
}

// ---- tables in 3DS-only files, read as text ----

// Every `{ x, y, w, h }` row of the named static table must be >= 22 x 22.
static void check_rects_in(const char *path, const char *key) {
    static char buf[200000];
    char *p;
    int k = 0;
    CHECK_MSG(slurp(path, buf, sizeof buf), "cannot read %s", path);
    p = strstr(buf, key);
    CHECK_MSG(p != NULL, "%s: no %s", path, key);
    if (!p) return;
    p = strchr(p, '=');
    for (; p && *p && *p != ';' && k < 3; p++) {
        int x, y, w, h, used;
        if (*p == '{' && sscanf(p, "{ %d, %d, %d, %d }%n", &x, &y, &w, &h, &used) == 4) {
            CHECK_MSG(w >= 22 && h >= 22, "%s %s rect %d is %d x %d", path, key, k, w, h);
            k++;
            p += used - 1;
        }
    }
    CHECK_MSG(k == 3, "%s %s: found %d rects", path, key, k);
}

TEST(uiaudit_map_list_buttons_are_fingertips) { check_rects_in("source/game/mapview_list.c", "k_cb[3][4]"); }

TEST(uiaudit_map_popup_buttons_are_fingertips) {
    static char buf[200000];
    char *p;
    int n = 0;
    CHECK(slurp("source/game/mapview_popup.c", buf, sizeof buf));
    for (p = buf; (p = strstr(p, "ui_button(b.x + 4.0f, b.y + ")) != NULL; p++) {
        float y, h;
        CHECK(sscanf(p, "ui_button(b.x + 4.0f, b.y + %ff, PW - 8.0f, %ff", &y, &h) == 2);
        CHECK_MSG(h >= 22.0f, "popup button at y+%.0f is %.0f tall", (double)y, (double)h);
        n++;
    }
    CHECK_MSG(n == 2, "popup buttons found: %d", n);
}

// hud_systems.c: a SYSTEMS button is 54 px wide (hud_bottom_int.h SYS_W); its label (also the toast name) is
// centred at the small font and must clear the border: 8 characters at most.
TEST(uiaudit_system_labels_fit_54px_buttons) {
    static char buf[200000];
    char *p;
    int n = 0;
    CHECK(slurp("source/game/hud_systems.c", buf, sizeof buf));
    for (p = buf; (p = strstr(p, "{ PK_")) != NULL; p++) {
        char *q = strchr(p, '"'), *e;
        if (!q) break;
        e = strchr(q + 1, '"');
        if (!e) break;
        CHECK_MSG((float)(e - q - 1) * GLYPH <= 54.0f - 2.0f, "SYSTEMS label '%.*s' is %d px in a 54 px button",
                  (int)(e - q - 1), q + 1, (int)(e - q - 1) * 6);
        n++;
    }
    CHECK_MSG(n >= 10, "SYSTEMS labels found: %d", n);
}

// netteam_draw.c: the newest message is right-aligned at x 306, top 8..24, beside the big page title (MESSAGES:
// 8 x 12 px from x 16 = 112). The longest typed one, "NAME: TEXT" = 11 + 2 + 24 = 37 chars, is 222 px, which starts
// at x 84 and runs through the title. It is wrapped to rows of NTG_LINE_MAXCH characters instead.
#ifndef NTG_LINE_MAXCH
#define NTG_LINE_MAXCH 0    // 0 = no wrapping: the line is drawn whole
#endif
TEST(uiaudit_team_line_clears_the_title) {
    static const char *const msgs[] = {
        "WWWWWWWWWWW: ABCDEFGHI JKLMNOPQRSTUVW",       // longest typed message with a space
        "WWWWWWWWWWW: ABCDEFGHIJKLMNOPQRSTUVWX",       // no space at all: hard cut
        "COULD NOT HAND OVER - YOU STILL FLY",         // netteam.c:105
    };
    int i, per = NTG_LINE_MAXCH > 0 ? NTG_LINE_MAXCH : 1000;
    for (i = 0; i < 3; i++) {
        const char *rest = msgs[i], *cur = msgs[i];
        int rows = 0;
        while (*cur && rows < 4) {
            int n = (int)strlen(cur) <= per ? (int)strlen(cur) : bl_wrap(cur, per, &rest);
            CHECK_MSG(306.0f - (float)n * GLYPH >= 112.0f + 2.0f, "team line row %d of '%s' starts at x %.0f, inside the title",
                      rows, msgs[i], (double)(306.0f - (float)n * GLYPH));
            if (n >= (int)strlen(cur)) break;
            cur = rest;
            rows++;
        }
        CHECK_MSG(rows <= 1, "team line '%s' needs %d rows", msgs[i], rows + 1);
    }
}
