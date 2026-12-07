// saves.c - "saves": nine flight slots plus the AUTO and QUICK saves (6 rows to a page, < > or left / right
// to turn the page), LOAD / DELETE (confirmed) / RENAME / BACK.
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../platform/save.h"
#include "../render/fx.h"
#include "../ui/ui.h"
#include "builder_confirm.h"
#include "game.h"
#include "menu_common.h"
#include "saves_extra.h"
#include "scene.h"
#include "worldsave.h"
#include "worldsave_fmt.h"
#include "../core/saveslots.h"
#include "../core/uiopt.h"

#define SLOT_X SAVESLOTS_ROW_X
#define SLOT_W SAVESLOTS_ROW_W
#define SLOT_H SAVESLOTS_ROW_H
#define BTN_Y 202.0f
#define BTN_H 32.0f
#define BTN_W 72.0f      // LOAD, DELETE, RENAME, BACK side by side
#define BTN_X(k) uiopt_mx(10.0f + (float)(k) * 76.0f, BTN_W)
#define TEXT_X 90.0f     // row text starts right of the little pictures (saves_extra.c)
#define NSLOT WORLDSAVE_FILES   // rows: slots 1..9, AUTO, QUICK

static char s_first[NSLOT][48];   // "FALCON" - name part of the description, '_' as space
static char s_rest[NSLOT][48];    // "EARTH ORBIT - T+00:12:05"
static int s_used[NSLOT];
static int s_bad[NSLOT];   // file there but unreadable (damaged or other version): DELETE only
static int s_old[NSLOT];   // ...because it is another save version (not damage)
// Slots not read yet (bit i = slot i). Reading a slot (62 KB) off the SD took 31-60 ms on the
// emulator (all three in saves_enter: one 141 ms frame), so the save worker reads them
// (worldsave_read_async) and slot_read_done classifies the bytes when they arrive.
static int s_pending;
// Bumped by refresh(): a read queued before it (an older visit, a re-read) is ignored on arrival.
static int s_gen;
static int s_loading;   // LOAD is reading the slot on the save worker: "LOADING...", no input
static int s_sel;
static int s_armed;   // slot the player has picked; a tap on it again loads
// 1 while "DELETE?" is up; 2 = "DELETING..." on screen, delete next step; 3 = the save worker
// is removing the files (job s_delJob), "DELETING..." stays up until it is done
static int s_confirm, s_delJob;
static int s_replace;   // 1 while "REPLACE CURRENT FLIGHT?" is up (LOAD over an unsaved flight)
static float s_t;
static char s_msg[40];

static float slot_y(int i) { SlotRect r; saveslots_row_rect(i, &r); return r.y; }

// "SLOT 2", "AUTOSAVE", "QUICKSAVE": what the top panel and the DELETE question call a row.
static const char *slot_title(int i) {
    static char buf[24];
    if (i == WORLDSAVE_AUTO) return "AUTOSAVE";
    if (i == WORLDSAVE_QUICK) return "QUICKSAVE";
    snprintf(buf, sizeof buf, "SLOT %d", i + 1);
    return buf;
}

// r = worldsave_info / worldsave_info_buf result, desc its description.
static void set_slot(int i, int r, char *desc)
{
    s_used[i] = r == 0;
    s_old[i] = r == WORLDSAVE_OLDVER;
    s_bad[i] = r == WORLDSAVE_DAMAGED || s_old[i];
    // Split once here, not every frame in the draw functions.
    char *sep = strstr(desc, " - ");
    s_rest[i][0] = 0;
    if (sep) { *sep = 0; snprintf(s_rest[i], sizeof s_rest[i], "%s", sep + 3); }
    wsfmt_display_name(s_first[i], (int)sizeof s_first[i], desc, "");
    s_pending &= ~(1 << i);
}

// Save worker -> save_pump: slot (user & 15) of read generation (user >> 4) has been read.
static void slot_read_done(void *data, size_t size, bool found, int user)
{
    int i = user & 15;   // 4 bits: NSLOT is 11
    if ((user >> 4) == s_gen && i < NSLOT && (s_pending & (1 << i))) {
        char desc[80];
        desc[0] = 0;
        set_slot(i, worldsave_info_buf(i, data, size, found, desc, (int)sizeof desc), desc);
        if (s_used[i]) saves_extra_read(i, data, size);
    }
    free(data);
}

// Forget every slot and queue a read of each on the save worker (it runs after any queued
// write, so a save made just before is what gets read). Shown blank until it arrives.
static void refresh(void)
{
    s_gen = (s_gen + 1) & 0xFFFFF;
    saves_extra_reset();
    for (int i = 0; i < NSLOT; i++) {
        s_used[i] = s_bad[i] = s_old[i] = 0;
        s_first[i][0] = s_rest[i][0] = 0;
    }
    s_pending = (1 << NSLOT) - 1;
    for (int i = 0; i < NSLOT; i++)
        if (!worldsave_read_async(i, slot_read_done, (s_gen << 4) | i)) {
            // could not queue (path too long): read it here, a stall beats a slot that never shows
            char desc[80];
            desc[0] = 0;
            set_slot(i, worldsave_info(i, desc, (int)sizeof desc), desc);
        }
}

static void saves_enter(void *arg)
{
    (void)arg;
    s_sel = 0;
    s_armed = -1;
    s_confirm = 0;
    s_replace = 0;
    s_loading = 0;
    s_t = 0.0f;
    s_msg[0] = 0;
    saves_extra_bind(s_msg, sizeof s_msg);
    refresh();
}

static void select_slot(int i)
{
    if (i != s_sel) s_msg[0] = 0;   // "SLOT 2 DELETED" etc. belongs to the old pick
    s_sel = i;
    s_armed = i;
}

// A tap on a page arrow or left / right: the page turns, the pick stays in the same place on it.
static void turn_page(int dir)
{
    int to = saveslots_flip(s_sel, dir, NSLOT);
    if (to != s_sel) select_slot(to);
}

extern const Scene scene_saves;

// Save worker -> save_pump: the slot LOAD asked for has been read; decode it and fly.
static void load_read_done(void *data, size_t size, bool found, int user)
{
    (void)found;
    // Still the same visit and still on this screen (BACK is blocked while loading, but the
    // scene could have been changed from elsewhere): else the bytes are dropped.
    if (s_loading && user == ((s_gen << 4) | s_sel) && scene_current() == &scene_saves) {
        s_loading = 0;
        if (worldsave_load_buf(s_sel, data, size) == 0) {
            fx_clear();   // no smoke or debris sparks from the previous flight
            scene_set_by_name("flight", NULL);
        }
        else snprintf(s_msg, sizeof s_msg, "CANNOT LOAD THIS SAVE");
    }
    free(data);
}

static void load_now(void)
{
    s_replace = 0;
    if (worldsave_read_async(s_sel, load_read_done, (s_gen << 4) | s_sel)) s_loading = 1;
    else snprintf(s_msg, sizeof s_msg, "CANNOT LOAD THIS SAVE");
}

static void do_load(void)
{
    if (g_game.online) {
        snprintf(s_msg, sizeof s_msg, "NOT IN MULTIPLAYER");
        return;
    }
    if (!s_used[s_sel]) {
        snprintf(s_msg, sizeof s_msg, s_bad[s_sel] ? "CANNOT LOAD THIS SAVE" : "SLOT IS EMPTY");
        return;
    }
    if (worldsave_flight_unsaved()) s_replace = 1;   // the flight in progress would be lost: ask
    else load_now();
}

static void do_rename(void)
{
    if (g_game.online) snprintf(s_msg, sizeof s_msg, "NOT IN MULTIPLAYER");
    else if (s_used[s_sel]) saves_extra_rename(s_sel);
    else snprintf(s_msg, sizeof s_msg, s_bad[s_sel] ? "CANNOT RENAME THIS SAVE" : "SLOT IS EMPTY");
}

static void do_delete(void)
{
    s_confirm = 0;
    if (worldsave_delete(s_sel) == 0) {   // queued on the save worker: no SD stall this frame
        s_delJob = save_last_job();
        s_confirm = 3;
        return;
    }
    snprintf(s_msg, sizeof s_msg, "DELETE FAILED");
    refresh();
}

// The delete job is over: the slot is empty now (no need to read the card again).
static void delete_done(int ok)
{
    s_confirm = 0;
    s_delJob = 0;
    if (!ok) {
        snprintf(s_msg, sizeof s_msg, "DELETE FAILED");
        refresh();
        return;
    }
    snprintf(s_msg, sizeof s_msg, "%s DELETED", slot_title(s_sel));
    s_used[s_sel] = s_bad[s_sel] = s_old[s_sel] = 0;
    s_first[s_sel][0] = s_rest[s_sel][0] = 0;
    saves_extra_forget(s_sel);
}

static void saves_update(float dt)
{
    s_t += dt;
    ui_update();
    if (s_loading) return;   // LOADING...: load_read_done leaves for the flight (or says why not)
    if (saves_extra_busy()) return;   // a new name is being written
    if (s_pending) {   // still reading the slots: only BACK works (LOAD / DELETE need them)
        if (input_pressed(KEY_B) || ui_tap(BTN_X(3), BTN_Y, BTN_W, BTN_H)) scene_set_by_name("menu", NULL);
        return;
    }
    if (s_replace) {
        int a = replace_confirm_input();
        if (a > 0) load_now();
        else if (a < 0) s_replace = 0;
        return;
    }
    if (s_confirm == 2) {   // "DELETING..." has been shown for a frame: queue the delete
        do_delete();
        return;
    }
    if (s_confirm == 3) {
        int st = save_job_status(s_delJob);
        if (st != SAVE_JOB_PENDING) delete_done(st == SAVE_JOB_OK);
        return;
    }
    if (s_confirm) {
        if (input_pressed(KEY_A) || ui_tap(30, 140, 120, 40)) s_confirm = 2;
        else if (input_pressed(KEY_B) || ui_tap(170, 140, 120, 40)) s_confirm = 0;
        return;
    }
    if (input_repeat(KEY_DUP, 20, 8)) select_slot(saveslots_step(s_sel, -1, NSLOT));
    if (input_repeat(KEY_DDOWN, 20, 8)) select_slot(saveslots_step(s_sel, 1, NSLOT));
    if (input_pressed(KEY_DLEFT)) turn_page(-1);
    if (input_pressed(KEY_DRIGHT)) turn_page(1);
    for (int a = 0; a < 2; a++) {
        SlotRect ar;
        saveslots_arrow_rect(a, &ar);
        if (ui_tap(ar.x, ar.y, ar.w, ar.h)) turn_page(a ? 1 : -1);
    }
    int pg0 = saveslots_page_first(saveslots_page_of(s_sel));   // only the rows of the page on screen
    for (int i = pg0; i < pg0 + SAVESLOTS_PAGE_ROWS && i < NSLOT; i++)
        if (ui_tap(SLOT_X, slot_y(i), SLOT_W, SLOT_H)) {
            // Same for every slot: the first tap picks it, a tap on the picked slot loads.
            if (s_armed == i) do_load();
            else select_slot(i);
        }
    if (input_pressed(KEY_A) || ui_tap(BTN_X(0), BTN_Y, BTN_W, BTN_H)) do_load();
    if (input_pressed(KEY_X | KEY_Y) || ui_tap(BTN_X(1), BTN_Y, BTN_W, BTN_H)) {
        if (s_used[s_sel] || s_bad[s_sel]) s_confirm = 1;
        else snprintf(s_msg, sizeof s_msg, "SLOT IS EMPTY");
    }
    if (input_pressed(KEY_R) || ui_tap(BTN_X(2), BTN_Y, BTN_W, BTN_H)) do_rename();
    if (input_pressed(KEY_B) || ui_tap(BTN_X(3), BTN_Y, BTN_W, BTN_H)) scene_set_by_name("menu", NULL);
}

static void saves_draw_top(void)
{
    menu_top_stars(s_t);
    font_draw(TOP_W / 2, 30, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "LOAD FLIGHT");
    menu_rule(TOP_W / 2, 52, 100, RGB(170, 205, 255));
    ui_panel(40, 78, 320, 70);
    font_draw(200, 90, 1.0f, UI_ACCENT, FONT_CENTER, slot_title(s_sel));
    if (s_pending & (1 << s_sel)) {
        // not read yet (a frame or two): no "EMPTY SLOT" flash
    } else if (s_used[s_sel] && saves_extra_name(s_sel)[0]) {
        // the player's name for it, the auto-made description small underneath
        font_draw(200, 108, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, saves_extra_name(s_sel));
        font_drawf(200, 128, 1.0f, UI_DIM, FONT_CENTER, "%s - %s", s_first[s_sel], s_rest[s_sel]);
    } else if (s_used[s_sel]) {
        font_draw(200, 108, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, s_first[s_sel]);
        font_draw(200, 128, 1.0f, UI_DIM, FONT_CENTER, s_rest[s_sel]);
    } else if (s_old[s_sel]) {
        font_draw(200, 108, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "OLD VERSION - CANNOT LOAD");
        font_draw(200, 128, 1.0f, UI_DIM, FONT_CENTER, "DELETE IT TO FREE THE SLOT");
    } else if (s_bad[s_sel]) {
        font_draw(200, 108, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "DAMAGED SAVE");
        font_draw(200, 128, 1.0f, UI_DIM, FONT_CENTER, "CANNOT LOAD - DELETE TO FREE THE SLOT");
    } else {
        font_draw(200, 112, 1.0f, UI_DIM, FONT_CENTER, "EMPTY SLOT");
    }
    if (s_msg[0]) font_draw(TOP_W / 2, 170, 1.0f, UI_ACCENT, FONT_CENTER, s_msg);
    menu_fps_overlay(1);
    menu_top_planet(30.0f);
}

static void saves_draw_bottom(void)
{
    menu_bottom_bg(s_t);
    menu_bottom_heading("LOAD FLIGHT");
    SlotRect ar;
    for (int a = 0; a < 2; a++) {
        saveslots_arrow_rect(a, &ar);
        ui_button(ar.x, ar.y, ar.w, ar.h, -1, a ? ">" : "<", 0);
    }
    int pg = saveslots_page_of(s_sel), pg0 = saveslots_page_first(pg);
    font_drawf(BOT_W / 2, slot_y(pg0 + SAVESLOTS_PAGE_ROWS - 1) + SLOT_H + 3, 1.0f, UI_DIM, FONT_CENTER, "PAGE %d/%d", pg + 1,
               saveslots_pages(NSLOT));
    for (int i = pg0; i < pg0 + SAVESLOTS_PAGE_ROWS && i < NSLOT; i++) {
        float y = slot_y(i);
        ui_button(SLOT_X, y, SLOT_W, SLOT_H, -1, NULL, i == s_sel && !s_confirm && !s_replace && !s_loading ? UI_ON : 0);
        uint32_t col = i == s_sel ? UI_ACCENT : UI_TEXT;
        if (i < WORLDSAVE_SLOTS) font_drawf(SLOT_X + 12, y + (SLOT_H - 16.0f) * 0.5f, 1.0f, col, FONT_BIG, "%d", i + 1);
        else font_draw(SLOT_X + 6, y + SLOT_H * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, worldsave_slot_label(i));
        if (s_pending & (1 << i)) {
            // not read yet: blank for a frame or two
        } else if (s_used[i]) {
            saves_extra_draw(i, y, SLOT_H);
            if (saves_extra_name(i)[0]) {
                font_draw(SLOT_X + TEXT_X, y + SLOT_H * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, saves_extra_name(i));
            } else {
                font_draw(SLOT_X + TEXT_X, y + 2, 1.0f, col, FONT_LEFT, s_first[i]);
                font_draw(SLOT_X + TEXT_X, y + 12, 1.0f, UI_DIM, FONT_LEFT, s_rest[i]);
            }
        } else if (s_bad[i]) {
            font_draw(SLOT_X + TEXT_X, y + SLOT_H * 0.5f, 1.0f, UI_BAD, FONT_LEFT | FONT_VCENTER,
                      s_old[i] ? "OLD VERSION - CANNOT LOAD" : "DAMAGED - CANNOT LOAD");
        } else {
            font_draw(SLOT_X + TEXT_X, y + SLOT_H * 0.5f, 1.0f, UI_DIM, FONT_LEFT | FONT_VCENTER, "EMPTY");
        }
    }
    ui_button(BTN_X(0), BTN_Y, BTN_W, BTN_H, -1, "LOAD", s_used[s_sel] ? 0 : UI_DISABLED);
    ui_button(BTN_X(1), BTN_Y, BTN_W, BTN_H, -1, "DELETE", s_used[s_sel] || s_bad[s_sel] ? 0 : UI_DISABLED);
    ui_button(BTN_X(2), BTN_Y, BTN_W, BTN_H, -1, "RENAME", s_used[s_sel] ? 0 : UI_DISABLED);
    ui_button(BTN_X(3), BTN_Y, BTN_W, BTN_H, -1, "BACK", 0);
    if (s_confirm) {
        draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
        ui_panel(20, 80, 280, 110);
        font_drawf(160, 100, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "DELETE %s?", slot_title(s_sel));
        font_draw(160, 124, 1.0f, UI_DIM, FONT_CENTER, "THIS CANNOT BE UNDONE");
        if (s_confirm >= 2) {
            font_draw(160, 160, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG | FONT_VCENTER, "DELETING...");
        } else {
            ui_button(30, 140, 120, 40, -1, "DELETE", 0);
            ui_button(170, 140, 120, 40, -1, "CANCEL", 0);
        }
    }
    if (s_replace) replace_confirm_draw();
    if (s_loading) {
        draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
        ui_panel(60, 100, 200, 50);
        font_draw(160, 125, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG | FONT_VCENTER, "LOADING...");
    }
    if (saves_extra_busy()) {
        draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
        ui_panel(60, 100, 200, 50);
        font_draw(160, 125, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG | FONT_VCENTER, "SAVING...");
    }
}

const Scene scene_saves = {
    .name = "saves",
    .enter = saves_enter,
    .update = saves_update,
    .draw_top = saves_draw_top,
    .draw_bottom = saves_draw_bottom,
};
