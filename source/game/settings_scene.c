// settings_scene.c - "settings": show FPS, frame rate, invert rotation, camera shake, debug menu, sound, music,
// left-handed layout, bigger text, dim panels, navball, velocity arrow. Three columns of up to four cells; the D-pad goes down the first, then the next.
// Every change is applied at once and saved with game_settings_save().
#include <3ds.h>
#include <stdio.h>

#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/audio.h"
#include "../platform/autotest.h"
#include "../platform/input.h"
#include "../ui/ui.h"
#include "game.h"
#include "menu_common.h"
#include "scene.h"

enum { S_FPS, S_RATE, S_INVERT, S_SHAKE, S_DEBUG, S_SOUND, S_MUSIC, S_LEFT, S_BIGTEXT, S_DIM, S_NAVBALL, S_VELARROW, S_COUNT };

#define ROW_X 4.0f
#define ROW_W 102.0f
#define ROW_H 29.0f
#define ROW_Y0 34.0f
#define ROW_GAP 2.0f
#define COL_STEP 105.0f
#define COL_ROWS 4
#define BACK_X ROW_X
#define BACK_W 120.0f
#define BACK_Y 190.0f

static const char *const k_name[S_COUNT] = { "SHOW FPS", "FRAME RATE", "INVERT ROTATION", "CAMERA SHAKE",
                                           "DEBUG MENU", "SOUND EFFECTS", "MUSIC",
                                           "LEFT-HANDED", "BIGGER TEXT", "DIM PANELS", "NAVBALL", "VELOCITY ARROW" };
static const char *const k_help[S_COUNT] = {
    "SHOWS FPS, CPU TIME AND DRAW COUNT ON SCREEN.",
    "AUTO DROPS TO 30 FPS WHEN NEEDED. OLD 3DS: 30.",
    "FLIP LEFT/RIGHT ON THE CIRCLE PAD WHILE FLYING.",
    "SHORT SHAKE AT LIFTOFF AND IN A CRASH.",
    "DEBUG TOOLS IN THE PAUSE MENU + LEGACY PARTS.",
    "HOW LOUD ENGINES, CRASHES AND BUTTONS ARE.",
    "HOW LOUD THE MUSIC IS.",
    "MIRRORS THE BOTTOM SCREEN BUTTONS.",
    "TALLER SMALL TEXT WHERE A SCREEN HAS ROOM.",
    "DARKER PANELS AND SOFTER TEXT FOR NIGHT.",
    "ATTITUDE BALL ON THE FLIGHT SCREEN.",
    "WHITE ARROW SHOWING WHERE THE ROCKET IS GOING.",
};

static int s_sel;
static int s_saveFailed;   // last settings write failed (save_done, or it could not be queued)
static float s_t;

static float row_x(int i) { return ROW_X + (float)(i / COL_ROWS) * COL_STEP; }
static float row_y(int i) { return ROW_Y0 + (float)(i % COL_ROWS) * (ROW_H + ROW_GAP); }
static bool is_volume(int i) { return i == S_SOUND || i == S_MUSIC; }

static const char *volume_text(int v)
{
    static char buf[4];
    if (audio_why_not()) return "NO SOUND";
    if (v == 0) return "OFF";
    snprintf(buf, sizeof buf, "%d", v);
    return buf;
}

static const char *value_text(int i)
{
    const Settings *s = &g_game.settings;
    switch (i) {
    case S_FPS: return s->showFps ? "ON" : "OFF";
    case S_RATE: return s->fpsMode == 30 ? "30" : s->fpsMode == 60 ? "60" : "AUTO";
    case S_INVERT: return s->invertRotate ? "ON" : "OFF";
    case S_SOUND: return volume_text(s->soundVol);
    case S_MUSIC: return volume_text(s->musicVol);
    case S_SHAKE: return s->noShake ? "OFF" : "ON";
    case S_LEFT: return s->leftHand ? "ON" : "OFF";
    case S_BIGTEXT: return s->bigText ? "ON" : "OFF";
    case S_DIM: return s->dimPanels ? "ON" : "OFF";
    case S_NAVBALL: return s->noNavball ? "OFF" : "ON";
    case S_VELARROW: return s->noVelArrow ? "OFF" : "ON";
    default: return s->debugMenu ? "ON" : "OFF";
    }
}

// The background write is over (save_pump, main thread): SAVE FAILED, or clear it.
static void save_done(bool ok, int user)
{
    (void)user;
    s_saveFailed = !ok;
}

static void change(int i, int dir)
{
    Settings *s = &g_game.settings;
    if (is_volume(i) && audio_why_not()) return;
    switch (i) {
    case S_FPS: s->showFps = !s->showFps; break;
    case S_RATE: {
        int idx = s->fpsMode == 30 ? 1 : s->fpsMode == 60 ? 2 : 0;
        idx = (idx + dir + 3) % 3;
        s->fpsMode = idx == 1 ? 30 : idx == 2 ? 60 : 0;
        break;
    }
    case S_INVERT: s->invertRotate = !s->invertRotate; break;
    case S_SOUND: s->soundVol = snd_vol_clamp(s->soundVol + dir); break;
    case S_MUSIC: s->musicVol = snd_vol_clamp(s->musicVol + dir); break;
    case S_SHAKE: s->noShake = !s->noShake; break;
    case S_LEFT: s->leftHand = !s->leftHand; break;
    case S_BIGTEXT: s->bigText = !s->bigText; break;
    case S_DIM: s->dimPanels = !s->dimPanels; break;
    case S_NAVBALL: s->noNavball = !s->noNavball; break;
    case S_VELARROW: s->noVelArrow = !s->noVelArrow; break;
    default: s->debugMenu = !s->debugMenu; break;
    }
    menu_apply_settings();
    audio_play(SND_TAP, 1.0f);
    if (game_settings_save(save_done) != 0) s_saveFailed = 1;
}

static void settings_enter(void *arg)
{
    (void)arg;
    s_sel = 0;
    s_saveFailed = 0;
    s_t = 0.0f;
}

static void settings_update(float dt)
{
    s_t += dt;
    ui_update();
    if (input_repeat(KEY_DUP, 20, 8)) s_sel = (s_sel + S_COUNT - 1) % S_COUNT;
    if (input_repeat(KEY_DDOWN, 20, 8)) s_sel = (s_sel + 1) % S_COUNT;
    if (input_pressed(KEY_DLEFT)) change(s_sel, -1);
    if (input_pressed(KEY_DRIGHT | KEY_A)) change(s_sel, 1);
    if (is_volume(s_sel) && !input_pressed(KEY_DLEFT | KEY_DRIGHT)) {   // held: runs on
        if (input_repeat(KEY_DLEFT, 20, 6)) change(s_sel, -1);
        if (input_repeat(KEY_DRIGHT, 20, 6)) change(s_sel, 1);
    }
    for (int i = 0; i < S_COUNT; i++) {   // a volume: left half quieter, right half louder
        float x = row_x(i), y = row_y(i), half = ROW_W * 0.5f;
        if (!is_volume(i)) {
            if (ui_tap(x, y, ROW_W, ROW_H)) { s_sel = i; change(i, 1); }
        } else if (ui_tap(x, y, half, ROW_H)) { s_sel = i; change(i, -1); }
        else if (ui_tap(x + half, y, half, ROW_H)) { s_sel = i; change(i, 1); }
    }
    if (input_pressed(KEY_B) || ui_tap(uiopt_mx(BACK_X, BACK_W), BACK_Y, BACK_W, 34))
        scene_set_by_name("menu", NULL);
}

static void settings_draw_top(void)
{
    menu_top_stars(s_t);
    font_draw(TOP_W / 2, 30, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "SETTINGS");
    menu_rule(TOP_W / 2, 52, 100, RGB(170, 205, 255));
    ui_panel(50, 80, 300, 64);
    font_draw(200, 94, 1.0f, UI_ACCENT, FONT_CENTER, k_name[s_sel]);
    font_draw(200, 114, 1.0f, UI_TEXT, FONT_CENTER,
              is_volume(s_sel) && audio_why_not() ? audio_why_not() : k_help[s_sel]);
    if (s_saveFailed) font_draw(200, 128, 1.0f, UI_BAD, FONT_CENTER, "SAVE FAILED");
    else font_draw(200, 128, 1.0f, UI_DIM, FONT_CENTER, "CHANGES ARE SAVED AT ONCE");
    menu_fps_overlay(1);
    menu_top_planet(30.0f);
}

static void settings_draw_bottom(void)
{
    menu_bottom_bg(s_t);
    menu_bottom_heading("SETTINGS");
    for (int i = 0; i < S_COUNT; i++) {
        float x = row_x(i), y = row_y(i);
        ui_button(x, y, ROW_W, ROW_H, -1, NULL, i == s_sel ? UI_ON : 0);
        uint32_t col = i == s_sel ? UI_ACCENT : UI_TEXT;
        font_draw(x + ROW_W * 0.5f, y + 3, 1.0f, col, FONT_CENTER, k_name[i]);
        font_draw(x + ROW_W * 0.5f, y + 20, 1.0f, col, FONT_CENTER | FONT_VCENTER | FONT_BIG, value_text(i));
        if (is_volume(i) && !audio_why_not()) {
            font_draw(x + 18, y + 20, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER | FONT_BIG, "-");
            font_draw(x + ROW_W - 18, y + 20, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER | FONT_BIG, "+");
        }
    }
    float bx = uiopt_mx(BACK_X, BACK_W);
    ui_button(bx, BACK_Y, BACK_W, 34, -1, NULL, 0);
    draw_sprite(SHEET_UI, SPR_UI_BACK, bx + 26, BACK_Y + 17, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f, UI_TEXT, false);
    font_draw(bx + 50, BACK_Y + 17, 1.0f, UI_TEXT, FONT_VCENTER | FONT_BIG, "BACK");
    bool left = uiopt_left();   // the key hint sits on the side away from BACK
    font_draw(left ? 8 : BOT_W - 8, 228, 1.0f, UI_DIM, left ? FONT_LEFT : FONT_RIGHT, "D-PAD CHANGE  B BACK");
}

#ifdef AUTOTEST
// Test command "opt L B D": set the three view options for this run only (nothing is saved).
static bool opt_cmd(const char *line)
{
    int l, b, d;
    if (sscanf(line, "opt %d %d %d", &l, &b, &d) != 3) return false;
    g_game.settings.leftHand = l;
    g_game.settings.bigText = b;
    g_game.settings.dimPanels = d;
    menu_apply_settings();
    return true;
}
__attribute__((constructor)) static void opt_hook(void) { autotest_set_cmd_handler(opt_cmd); }
#endif

const Scene scene_settings = {
    .name = "settings",
    .enter = settings_enter,
    .update = settings_update,
    .draw_top = settings_draw_top,
    .draw_bottom = settings_draw_bottom,
};
