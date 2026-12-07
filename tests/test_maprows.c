// test_maprows.c - the map's BODIES list: which row is which body, and what the NAVIGATE TO panel calls
// it. The row geometry below MIRRORS source/game/mapview_list.c (RH 14, 18 px header, bottom aligned above
// MV_BAR_Y 218, height 20 + 14 n) because that file cannot be linked on the host: change both together.
// The emulator scripts that tap a row are read from tools/emu and must hit the body their comment says
// (nav_panel.txt once tapped y 136 = Mars and the "Moon" panel read MARS).
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/bodies.h"
#include "../source/game/mapview_fmt.h"

#define ROW_PITCH 14.0f
#define BAR_Y 218.0f

static float row_top(int n, int i) { return (BAR_Y - 2.0f - (20.0f + ROW_PITCH * (float)n)) + 18.0f + ROW_PITCH * (float)i; }

// The body under a tap at y in the BODIES list of a map whose home is `home`; -1 = none.
static int body_at(int home, float y) {
    int list[BODY_COUNT], n = mv_cycle_list(home, list), i;
    for (i = 0; i < n; i++)
        if (y >= row_top(n, i) && y < row_top(n, i) + ROW_PITCH) return list[i];
    return -1;
}

// The panel's name: mapview_nav.c upper() into a 16 byte buffer.
static void panel_name(char *d, int n, const char *s) {
    int i;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    d[i] = '\0';
}

TEST(maprows_every_row_is_its_body_and_panel_names_it) {
    int home, b;
    for (home = 0; home < BODY_COUNT; home++) {
        int list[BODY_COUNT], n = mv_cycle_list(home, list), i;
        CHECK(n > 0 && list[0] == home);
        for (i = 0; i < n; i++) {
            char nm[16], want[40];
            int k;
            CHECK_MSG(body_at(home, row_top(n, i) + ROW_PITCH * 0.5f) == list[i], "home %d row %d does not hit its body", home, i);
            panel_name(nm, (int)sizeof nm, g_bodies[list[i]].name);
            for (k = 0; k < 40 && g_bodies[list[i]].name[k]; k++) {
                char c = g_bodies[list[i]].name[k];
                want[k] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
            }
            want[k] = '\0';
            CHECK_MSG(strcmp(nm, want) == 0, "panel name '%s' for body %s (cut by the 16 byte buffer?)", nm, g_bodies[list[i]].name);
        }
    }
    for (b = 0; b < BODY_COUNT; b++) {
        char nm[16];
        panel_name(nm, (int)sizeof nm, g_bodies[b].name);
        CHECK_MSG(strlen(g_bodies[b].name) < sizeof nm && strchr(nm, '_') == NULL, "body %d name does not fit the panel", b);
    }
}

// First touch at x 60 after each tap on the BODIES button (78 228); returns how many were found.
static int script_rows(const char *path, int *ys, int max) {
    FILE *f = fopen(path, "r");
    char ln[160];
    int n = 0, armed = 0, x, y;
    if (!f) return -1;
    while (fgets(ln, sizeof ln, f)) {
        if (sscanf(ln, "touch %d %d", &x, &y) == 2) {
            if (x == 78 && y == 228) armed = 1;
            else if (armed && x == 60) { if (n < max) ys[n++] = y; armed = 0; }
            else armed = 0;
        }
    }
    fclose(f);
    return n;
}

static void script_hits(const char *file, int n, const int *want) {
    char path[96];
    int ys[8], k, got;
    snprintf(path, sizeof path, "tools/emu/%s", file);
    got = script_rows(path, ys, 8);
    CHECK_MSG(got == n, "%s: %d BODIES taps found, want %d", file, got, n);
    for (k = 0; k < got && k < n; k++)
        CHECK_MSG(body_at(BODY_EARTH, (float)ys[k]) == want[k], "%s tap %d at y %d hits body %d, want %d", file, k, ys[k],
                  body_at(BODY_EARTH, (float)ys[k]), want[k]);
}

TEST(maprows_emulator_scripts_tap_the_body_they_name) {
    const int moon[1] = { BODY_MOON }, mars[1] = { BODY_MARS }, both[2] = { BODY_MOON, BODY_MARS };
    script_hits("nav_panel.txt", 2, both);
    script_hits("map_fly.txt", 1, moon);
    script_hits("autopilot_moon.txt", 1, moon);
    script_hits("autopilot_mars.txt", 1, mars);
}
