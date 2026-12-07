// update_scene.c - "update": shows this version and the newest one on GitHub, downloads and installs it.
// All the work is in platform/updater.c; leaving this scene stops a download, a finished install stays.
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "../core/version.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../platform/updater.h"
#include "../ui/ui.h"
#include "game.h"
#include "menu_common.h"
#include "scene.h"

#define BTN_X 30.0f
#define BTN_W 260.0f
#define MAIN_Y 120.0f
#define BACK_Y 168.0f
#define BTN_H 40.0f

static float s_t;
static int s_sure;          // an unsaved flight: the second press does it

static bool working(int st) { return st == UPD_LOADING || st == UPD_FINISHING; }

// This copy can replace itself: a 3dsx has no title to update.
static bool can_install(void)
{
#ifdef AUTOTEST
    return true;
#else
    return !envIsHomebrew();
#endif
}

// What the big button does now ("" = no button).
static const char *main_label(int st)
{
    switch (st) {
    case UPD_IDLE: case UPD_CURRENT: case UPD_CHECK_FAILED: return updater_busy() ? "" : "CHECK AGAIN";
    case UPD_FOUND: case UPD_FAILED:
        if (!can_install() || g_game.online || updater_busy()) return "";
        return s_sure ? "YES, UPDATE" : st == UPD_FAILED ? "TRY AGAIN" : "UPDATE NOW";
    case UPD_DONE: return "RESTART THE GAME";
    default: return "";
    }
}

static void press_main(void)
{
    int st = updater_state();
    if (!main_label(st)[0]) return;
    if (st == UPD_DONE) updater_restart();
    else if (st != UPD_FOUND && st != UPD_FAILED) updater_check();
    else if (g_game.flightActive && !s_sure) s_sure = 1;
    else { s_sure = 0; updater_install(); }
}

static void press_back(void)
{
    int st = updater_state();
    if (st == UPD_FINISHING || (st == UPD_DONE)) return;    // the old version is gone: only a restart now
    if (s_sure) { s_sure = 0; return; }
    if (st == UPD_LOADING) updater_cancel();
    else scene_set_by_name("menu", NULL);
}

static void update_enter(void *arg)
{
    int st = updater_state();
    (void)arg;
    s_t = 0.0f;
    s_sure = 0;
    if (st == UPD_IDLE || st == UPD_CHECK_FAILED || st == UPD_CURRENT) updater_check();
    menu_apply_settings();
}

static void update_update(float dt)
{
    s_t += dt;
    ui_update();
    if (input_pressed(KEY_A) || ui_tap(BTN_X, MAIN_Y, BTN_W, BTN_H)) press_main();
    if (input_pressed(KEY_B) || ui_tap(BTN_X, BACK_Y, BTN_W, BTN_H)) press_back();
}

static void update_draw_top(void)
{
    int st = updater_state();
    const UpdInfo *u = updater_info();
    menu_top_stars(s_t);
    font_draw(TOP_W / 2, 18, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "UPDATE");
    menu_rule(TOP_W / 2, 40, 100, RGB(170, 205, 255));
    ui_panel(50, 54, 300, 120);
    font_draw(200, 64, 1.0f, UI_DIM, FONT_CENTER, "YOU HAVE VERSION " GAME_VERSION);
    if (u->size) {
        font_drawf(200, 80, 1.0f, UI_GOOD, FONT_CENTER, "VERSION %s IS OUT - %d.%d MB", u->verText,
                   (int)(u->size / 1048576u), (int)((u->size % 1048576u) * 10u / 1048576u));
        for (int i = 0; i < u->nnotes; i++)
            font_drawf(200, 98.0f + 12.0f * (float)i, 1.0f, UI_TEXT, FONT_CENTER, "%s", u->note[i]);
    } else if (st == UPD_CHECKING) {
        font_draw(200, 104, 1.0f, UI_TEXT, FONT_CENTER, "LOOKING FOR A NEW VERSION");
    } else if (st == UPD_CURRENT) {
        font_draw(200, 104, 1.0f, UI_GOOD, FONT_CENTER, "THIS IS THE NEWEST VERSION");
    } else if (st == UPD_CHECK_FAILED) {
        font_draw(200, 98, 1.0f, UI_BAD, FONT_CENTER, "COULD NOT CHECK");
        font_draw(200, 114, 1.0f, UI_TEXT, FONT_CENTER, updater_error());
        font_draw(200, 128, 1.0f, UI_DIM, FONT_CENTER, updater_error_code());
    }
    menu_fps_overlay(1);
    menu_top_planet(30.0f);
}

// Two lines above the buttons: what is going on.
static void draw_state(int st)
{
    const char *a = "", *b = "";
    uint32_t col = UI_TEXT;
    if (st == UPD_LOADING) { a = "DOWNLOADING - KEEP THE 3DS OPEN"; }
    else if (st == UPD_FINISHING) { a = "INSTALLING - DO NOT TURN OFF"; col = UI_ACCENT; }
    else if (st == UPD_DONE) { a = "UPDATE INSTALLED"; b = "RESTART TO PLAY THE NEW VERSION"; col = UI_GOOD; }
    else if (st == UPD_FAILED) { a = "UPDATE FAILED - NOTHING WAS CHANGED"; b = updater_error(); col = UI_BAD; }
    else if (st == UPD_FOUND) {
        if (!can_install()) { a = "THIS COPY CANNOT UPDATE ITSELF"; b = "INSTALL THE CIA VERSION ONCE"; }
        else if (g_game.online) { a = "LEAVE MULTIPLAYER FIRST"; col = UI_ACCENT; }
        else { a = "YOUR SAVES STAY"; }
    }
    if (s_sure) { a = "THE FLIGHT IN PROGRESS IS LOST"; b = "SAVE IT FIRST IF YOU NEED IT"; col = UI_BAD; }
    font_draw(BOT_W / 2, 50, 1.0f, col, FONT_CENTER, a);
    font_draw(BOT_W / 2, 66, 1.0f, UI_TEXT, FONT_CENTER, b);
    if (st == UPD_FAILED && !s_sure) font_draw(BOT_W / 2, 80, 1.0f, UI_DIM, FONT_CENTER, updater_error_code());
    if (st == UPD_LOADING || st == UPD_FINISHING) {
        float p = st == UPD_FINISHING ? 1.0f : updater_progress();
        ui_bar(BTN_X, 74, BTN_W, 14, p, UI_GOOD);
        font_drawf(BOT_W / 2, 94, 1.0f, UI_TEXT, FONT_CENTER, "%d%%", (int)(p * 100.0f));
    }
}

static void update_draw_bottom(void)
{
    int st = updater_state();
    const char *label = main_label(st);
    menu_bottom_bg(s_t);
    menu_bottom_heading("UPDATE");
    draw_state(st);
    if (label[0]) {
        ui_button(BTN_X, MAIN_Y, BTN_W, BTN_H, -1, NULL, UI_ON);
        font_draw(BOT_W / 2, MAIN_Y + BTN_H * 0.5f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_VCENTER | FONT_BIG, label);
    }
    if (st != UPD_FINISHING && st != UPD_DONE) {
        ui_button(BTN_X, BACK_Y, BTN_W, BTN_H, -1, NULL, 0);
        font_draw(BOT_W / 2, BACK_Y + BTN_H * 0.5f, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG,
                  st == UPD_LOADING ? "CANCEL" : s_sure ? "NO" : st == UPD_FOUND ? "LATER" : "BACK");
    }
    if (!working(st)) font_draw(BOT_W / 2, 226, 1.0f, UI_DIM, FONT_CENTER, st == UPD_DONE ? "A RESTART" : "A OK   B BACK");
}

const Scene scene_updater = {
    .name = "update",
    .enter = update_enter,
    .update = update_update,
    .draw_top = update_draw_top,
    .draw_bottom = update_draw_bottom,
};
