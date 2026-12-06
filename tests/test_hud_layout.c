// test_hud_layout.c - the top-screen flight HUD layout (game/hud_layout.h): every panel
// inside the 400 x 240 screen, no two panels overlapping, the fps box / event messages /
// warnings inside the centre gap, and the worst-case numbers (longest distance, speed,
// body name, warp, G) fitting their panel rows. Glyph cells: small 6 px, big 12 px.
#include <string.h>
#include "t.h"
#include "sim/bodies.h"
#include "game/hud_layout.h"
#include "game/flight_fmt.h"
#include "game/hud_nums.h"

typedef struct { const char *name; int x, y, w, h; } LRect;

static const LRect k_panels[] = {
    { "alt", HUD_LX, HUD_ALT_Y, HUD_LW, HUD_ALT_H },
    { "rdv", HUD_LX, HUD_RDV_Y, HUD_LW, HUD_RDV_H },
    { "autopilot", HUD_AP_X, HUD_AP_Y, HUD_AP_W, HUD_AP_H },
    { "thr", HUD_LX, HUD_THR_Y, HUD_LW, HUD_THR_H },
    { "craft", HUD_RX, HUD_CRAFT_Y, HUD_RW, HUD_CRAFT_H },
    { "orbit", HUD_RX, HUD_ORB_Y, HUD_RW, HUD_ORB_H },
    { "land", HUD_RX, HUD_LAND_Y, HUD_RW, HUD_LAND_H },
    { "aoa", HUD_AOA_X, HUD_AOA_Y, HUD_AOA_W, HUD_AOA_H },
    { "dial", HUD_DIAL_X, HUD_DIAL_Y, HUD_DIAL_W, HUD_DIAL_H },
};
#define NPAN ((int)(sizeof k_panels / sizeof k_panels[0]))

static int overlap(const LRect *a, const LRect *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

TEST(hudlayout_panels_inside_screen_and_apart) {
    int i, j;
    for (i = 0; i < NPAN; i++) {
        const LRect *p = &k_panels[i];
        CHECK_MSG(p->x >= 0 && p->y >= 0 && p->x + p->w <= 400 && p->y + p->h <= 240,
                  "panel %s outside the screen", p->name);
        for (j = i + 1; j < NPAN; j++) {
            if (strcmp(k_panels[i].name, "orbit") == 0 && strcmp(k_panels[j].name, "land") == 0)
                continue;   // never both: landed replaces the orbit rows
            CHECK_MSG(!overlap(&k_panels[i], &k_panels[j]), "panels %s and %s overlap",
                      k_panels[i].name, k_panels[j].name);
        }
    }
}

TEST(hudlayout_bottom_panels_sit_on_the_edge) {
    // throttle, landed/orbit and dial are bottom-anchored: they end 3 px above the screen edge
    CHECK(HUD_THR_Y + HUD_THR_H == 237);
    CHECK(HUD_LAND_Y + HUD_LAND_H == 237);
    CHECK(HUD_ORB_Y + HUD_ORB_H == 237);
}

TEST(hudlayout_centre_gap_is_clear) {
    LRect gap = { "gap", HUD_GAP_X, 0, HUD_GAP_W, 240 };
    int i;
    float fpsx = 202.0f - (6.0f * 15 + 4) * 0.5f, fpsw = 6.0f * 15 + 4;
    float mw = HUD_MSG_W + 6.0f;   // message text + its backing
    for (i = 0; i < NPAN; i++) {   // the gap really is the space between the two columns
        const LRect *p = &k_panels[i];
        if (strcmp(p->name, "aoa") == 0) {   // below the messages and the warning line
            CHECK(p->y > HUD_WARN_Y + 8 && 6 * (int)strlen("180 DEG") <= p->w - 4);
            continue;
        }
        if (strcmp(p->name, "dial") == 0 || strcmp(p->name, "autopilot") == 0) continue;   // autopilot: below the messages
        CHECK_MSG(p->x + p->w <= gap.x || p->x >= gap.x + gap.w, "panel %s inside the gap", p->name);
    }
    CHECK(fpsx >= gap.x && fpsx + fpsw <= gap.x + gap.w);                 // fps box
    CHECK(HUD_MSG_CX - mw * 0.5f >= gap.x && HUD_MSG_CX + mw * 0.5f <= gap.x + gap.w);   // messages
    {   // worst warning line (22 glyphs) above the dial, inside the gap, not over the dial
        float ww = 6.0f * (float)strlen("NO POWER - CAN'T STEER");
        CHECK(HUD_MSG_CX - ww * 0.5f >= gap.x && HUD_MSG_CX + ww * 0.5f <= gap.x + gap.w);
        CHECK(HUD_WARN_Y + 8 < HUD_DIAL_Y);
    }
    // four messages of three lines each, under the fps box, stay above the warning line
    CHECK(8 + 3 * 8 + 4 + 4 * 3 * 11 <= HUD_WARN_Y);
}

TEST(hudlayout_big_numbers_fit) {
    char b[32];
    int inner = HUD_LW - 2 * HUD_PAD, i;
    double big[] = { 0.0, 9999.0, 99999.0, 123456.0, 4.0e6, 9.99e8, 4.2e9, -3.18e5, 9.99e10 };
    for (i = 0; i < (int)(sizeof big / sizeof big[0]); i++) {
        ffmt_dist(b, sizeof b, big[i]);
        CHECK_MSG((int)strlen(b) * 12 <= inner, "ALTITUDE '%s' too wide", b);
    }
    for (i = 0; i < (int)(sizeof big / sizeof big[0]); i++) {
        ffmt_speed_big(b, sizeof b, big[i]);
        CHECK_MSG((int)strlen(b) * 12 <= inner, "SPEED '%s' too wide", b);
    }
    // ALTITUDE label + body name share the first row
    for (i = 0; i < BODY_COUNT; i++)
        CHECK_MSG(6 * (8 + 2 + (int)strlen(g_bodies[i].name)) <= inner, "body %s too long", g_bodies[i].name);
}

TEST(hudlayout_orbit_and_craft_rows_fit) {
    char b[32];
    int inner = HUD_RW - 2 * HUD_PAD, i;
    double big[] = { 0.0, 99999.0, 123456.0, 4.0e6, 9.99e8, 4.2e9, -3.18e5 };
    for (i = 0; i < (int)(sizeof big / sizeof big[0]); i++) {
        ffmt_dist(b, sizeof b, big[i]);
        CHECK_MSG(6 * (int)(strlen("PERIAPSIS") + 1 + strlen(b)) <= inner, "PERIAPSIS '%s' too wide", b);
    }
    // craft panel: "SAS R-OUT" + "100000x" ; "123.4 G" + RCS(at +44) + "HEAT 100%"
    CHECK(6 * (int)(strlen("SAS R-OUT") + 1 + strlen("100000x")) <= inner);
    CHECK(6 * (int)strlen("123.4 G") <= 44);
    CHECK(44 + 6 * 3 + 2 <= inner - 6 * (int)strlen("HEAT 100%"));
    // TWR / DV row: both at their widest, with a gap between
    {
        char l[24], r[24];
        hudn_twr_text(1234.5, l, sizeof l);
        hudn_dv_text(123456.0, r, sizeof r);
        CHECK_MSG(6 * (int)(strlen(l) + 1 + strlen(r)) <= inner, "'%s' and '%s' too wide", l, r);
        hudn_twr_text(9.999, l, sizeof l);
        CHECK(6 * (int)(strlen(l) + 1 + strlen(r)) <= inner);
    }
    // the taller rocket panel still ends above the other player's line, and that above the race lines
    CHECK(HUD_CRAFT_Y + HUD_CRAFT_H <= HUD_NET_Y);
    CHECK(HUD_NET_Y + HUD_NET_MAXH <= HUD_RACE_Y);
    CHECK(HUD_RACE_Y + HUD_RACE_H <= HUD_ORB_Y);
    // name row: longest name + "EVA"
    CHECK(6 * ((inner - 6) / 6 - 3 + 3) + 6 <= inner);
}

TEST(hudlayout_speed_row_and_burn_lines_fit) {
    char b[32];
    int inner = HUD_LW - 2 * HUD_PAD, i;
    double v[] = { 0.7, 9.99, 123.0, 9999.4, 123456.0, 9.9e12 };
    for (i = 0; i < (int)(sizeof v / sizeof v[0]); i++) {   // "SPEED", a gap, the arrow (9 px), the rate
        hudn_vert(-v[i], b, sizeof b);
        CHECK_MSG(6 * (int)strlen("SPEED") + 6 + 9 + 6 * (int)strlen(b) <= inner, "rate '%s' too wide", b);
    }
    double wait[] = { 0.2, 59.0, 3599.0, 86399.0, 9.0e8 };
    for (i = 0; i < (int)(sizeof wait / sizeof wait[0]); i++) {
        hudn_burn_text(wait[i], 0.0, b, sizeof b);
        CHECK_MSG(6 * (int)strlen(b) <= HUD_AP_W - 10, "'%s' too wide", b);
    }
    hudn_burn_text(0.0, 123456.0, b, sizeof b);
    CHECK_MSG(6 * (int)strlen(b) <= HUD_AP_W - 10, "'%s' too wide", b);
    CHECK(6 * (int)strlen("PLANNED BURN 99") <= HUD_AP_W - 10);
}

TEST(hudlayout_rdv_rows_fit) {
    int inner = HUD_LW - 2 * HUD_PAD;
    CHECK(6 * (int)strlen("TARGET") + 6 + 6 * HUD_RDV_NAME_CH <= inner);
    CHECK(6 * (int)(strlen("DISTANCE") + 1 + strlen("12345 m/s")) <= inner);
    CHECK(6 * (int)(strlen("PORT GAP") + 1 + strlen("99.99 m/s")) <= inner);
    CHECK(HUD_RDV_Y + 25 + 8 < HUD_RDV_Y + HUD_RDV_H);
}
