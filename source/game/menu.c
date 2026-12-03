// menu.c - main menu scene ("menu"): continue / build / load / settings.
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../platform/timing.h"
#include "../platform/updater.h"
#include "../sim/blueprint.h"
#include "../ui/ui.h"
#include "game.h"
#include "menu_common.h"
#include "scene.h"
#include "worldsave_fmt.h"

enum { M_CONTINUE, M_BUILD, M_LOAD, M_MULTI, M_SETTINGS, M_UPDATE, M_COUNT };

static const char *const k_label[M_COUNT] = { "CONTINUE FLIGHT", "BUILD ROCKET", "LOAD FLIGHT", "MULTIPLAYER", "SETTINGS",
                                             "UPDATE" };
static const int k_icon[M_COUNT] = { SPR_UI_PLAY, SPR_UI_LAUNCH, SPR_UI_LOAD, SPR_UI_CAT_COUPLING, SPR_UI_SETTINGS,
                                     SPR_UI_ARROW_UP };
static const char *const k_scene[M_COUNT] = { "flight", "builder", "saves", "netlobby", "settings", "update" };

static const char *const k_tips[] = {
    "STAGE ENGINES WITH A. SEPARATE EARLY, NOT LATE.",
    "SPEED ALONE DOES NOT MAKE AN ORBIT. GO SIDEWAYS.",
    "BURN PROGRADE AT APOAPSIS TO RAISE PERIAPSIS.",
    "SAS HOLDS YOUR ATTITUDE. D-PAD UP TOGGLES IT.",
    "THIN AIR, THICK SKIN: WATCH HEAT ON REENTRY.",
    "PARACHUTES OPEN ONLY IN SENSIBLE AIR AND SPEED.",
};
#define N_TIPS ((int)(sizeof k_tips / sizeof k_tips[0]))

#define BTN_X 30.0f
#define BTN_W 260.0f
#define BTN_H 31.0f
#define BTN_Y0 9.0f
#define BTN_GAP 5.0f

static int s_sel;
static float s_t;
static int s_tip;
static char s_flight[96];   // cached on enter: nothing here changes while the menu is up
static char s_design[32];
static char s_parts[40];

static int enabled(int i) { return i != M_CONTINUE || g_game.flightActive; }

static void step_sel(int dir)
{
    for (int n = 0; n < M_COUNT; n++) {
        s_sel = (s_sel + dir + M_COUNT) % M_COUNT;
        if (enabled(s_sel)) return;
    }
}

static float btn_y(int i) { return BTN_Y0 + (float)i * (BTN_H + BTN_GAP); }

static void menu_enter(void *arg)
{
    (void)arg;
    s_t = 0.0f;
    s_tip = (int)(timing_frame() % (unsigned)N_TIPS);
    s_sel = g_game.flightActive ? M_CONTINUE : M_BUILD;
    s_flight[0] = 0;
    if (g_game.flightActive) wsfmt_describe(&g_game.world, s_flight, (int)sizeof s_flight);
    wsfmt_display_name(s_design, (int)sizeof s_design, g_game.bpName, "UNSAVED DESIGN");
    int np = g_game.blueprint.nparts;
    int ns = craft_max_stage(&g_game.blueprint) + 1;
    snprintf(s_parts, sizeof s_parts, "%d PARTS - %d STAGES", np, ns < 0 ? 0 : ns);
    if (np <= 0) snprintf(s_parts, sizeof s_parts, "NO PARTS");
    menu_apply_settings();
}

static void activate(int i)
{
    if (!enabled(i)) return;
    scene_set_by_name(k_scene[i], NULL);
}

static void menu_update(float dt)
{
    s_t += dt;
    ui_update();
    if (input_repeat(KEY_DUP, 20, 8)) step_sel(-1);
    if (input_repeat(KEY_DDOWN, 20, 8)) step_sel(1);
    if (input_pressed(KEY_A)) activate(s_sel);
    if (input_pressed(KEY_B)) scene_set_by_name("title", NULL);
    for (int i = 0; i < M_COUNT; i++) {
        if (!enabled(i)) continue;
        if (ui_tap(BTN_X, btn_y(i), BTN_W, BTN_H)) { s_sel = i; activate(i); }
    }
}

static void menu_draw_top(void)
{
    menu_top_stars(s_t);
    font_draw(TOP_W / 2, 22, 1.0f, RGB(150, 160, 175), FONT_CENTER | FONT_BIG | FONT_SHADOW, "SKYTILLER");
    menu_rule(TOP_W / 2, 44, 90, RGB(170, 205, 255));

    ui_panel(50, 70, 300, 92);
    if (g_game.flightActive) {
        font_draw(200, 80, 1.0f, UI_ACCENT, FONT_CENTER, "FLIGHT IN PROGRESS");
        font_draw(200, 94, 1.0f, UI_TEXT, FONT_CENTER, s_flight);
    } else {
        font_draw(200, 87, 1.0f, UI_DIM, FONT_CENTER, "NO FLIGHT IN PROGRESS");
    }
    draw_rect(70, 112, 260, 1, RGBA(255, 255, 255, 40));
    font_draw(200, 120, 1.0f, UI_DIM, FONT_CENTER, "CURRENT DESIGN");
    font_draw(200, 134, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, s_design);
    font_draw(200, 148, 1.0f, UI_DIM, FONT_CENTER, s_parts);

    font_draw(TOP_W / 2, 180, 1.0f, RGB(120, 132, 150), FONT_CENTER, k_tips[s_tip]);
    menu_fps_overlay(1);
    menu_top_planet(30.0f);
}

static void menu_draw_bottom(void)
{
    menu_bottom_bg(s_t);
    for (int i = 0; i < M_COUNT; i++) {
        int flags = !enabled(i) ? UI_DISABLED : (i == s_sel ? UI_ON : 0);
        float y = btn_y(i);
        ui_button(BTN_X, y, BTN_W, BTN_H, -1, NULL, flags);
        bool fresh = i == M_UPDATE && updater_state() == UPD_FOUND;
        uint32_t col = !enabled(i) ? UI_DIM : fresh ? UI_GOOD : (i == s_sel ? UI_ACCENT : UI_TEXT);
        draw_sprite(SHEET_UI, k_icon[i], BTN_X + 28, y + BTN_H * 0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f, col, false);
        font_draw(BTN_X + 56, y + BTN_H * 0.5f, 1.0f, col, FONT_VCENTER | FONT_BIG, k_label[i]);
        if (fresh) font_drawf(BTN_X + BTN_W - 12, y + BTN_H * 0.5f, 1.0f, col, FONT_VCENTER | FONT_RIGHT, "NEW: %s",
                              updater_info()->verText);
    }
    font_draw(BOT_W / 2, 228, 1.0f, UI_DIM, FONT_CENTER, "D-PAD MOVE   A SELECT   B BACK");
}

const Scene scene_menu = {
    .name = "menu",
    .enter = menu_enter,
    .update = menu_update,
    .draw_top = menu_draw_top,
    .draw_bottom = menu_draw_bottom,
};
