// flight_pause.c - pause overlay (START): RESUME / SAVE / QUICKSAVE / QUICKLOAD / GOALS /
// REVERT TO LAUNCH / BACK TO BUILDER / MAIN MENU, by touch or D-pad + A. When the active craft is lost
// the same menu style shows CRAFT DESTROYED with SWITCH TO NEAREST CRAFT (only while another
// craft survives) / REVERT / BUILDER / MENU. Any button skips the wait before it appears.
// Multiplayer: the menu stops nothing, has no saving or REVERT (DEBUG only with Settings > DEBUG MENU ON,
// it moves only my own crafts: debugmenu_net.h), and LEAVE SESSION asks first.
// The pause menu also has PHOTO beside its rows (photo.h); the D-pad reaches it with RIGHT.
#include <3ds.h>
#include <stdio.h>
#include "death_why.h"
#include "flight.h"
#include "flight_pause_act.h"
#include "input_act.h"
#include "debugmenu.h"
#include "netgame.h"
#include "netplay.h"
#include "photo.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "worldsave_fmt.h"
#include "../ui/ui.h"
#include "../core/uiopt.h"

#define BTN_X 60.0f
#define BTN_W 200.0f
#define BTN_H 36.0f
#define PHOTO_X uiopt_mx(264.0f, PHOTO_W)   // beside the rows (left-handed: the left side); pauseSel -1 = PHOTO
#define PHOTO_Y 6.0f
#define PHOTO_W 52.0f
#define PHOTO_H 44.0f
#define DESTROYED_DELAY 1.5f   // s of watching the wreck before the panel appears (any button skips it)
#define DESTROYED_GUARD 0.25f  // s after it appears that A is ignored: a mashed staging key must not pick REVERT

enum { A_RESUME, A_SAVE, A_QSAVE, A_QLOAD, A_GOALS, A_REVERT, A_BUILDER, A_MENU, A_DEBUG, A_SWITCH, A_LEAVE, A_STAY, A_LEAVE_YES };

// SAVE chosen: 1 = "SAVING..." shows for a frame, then the save is queued; 2 = the save
// worker is writing job s_saveJob ("SAVING..." stays up until the file is on the card).
static int s_savePending, s_saveJob;

typedef struct {
    const char *label;
    int icon, act;
} PauseItem;

static const PauseItem s_pause[] = {
    { "RESUME", SPR_UI_PLAY, A_RESUME },
    { "SAVE", SPR_UI_SAVE, A_SAVE },
    { "QUICKSAVE", SPR_UI_SAVE, A_QSAVE },
    { "QUICKLOAD", SPR_UI_LAUNCH, A_QLOAD },
    { "GOALS", SPR_UI_MAP, A_GOALS },
    { "REVERT TO LAUNCH", SPR_UI_LAUNCH, A_REVERT },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
};
// Same list plus DEBUG (Settings > DEBUG MENU ON); rows are packed closer to fit the screen.
static const PauseItem s_pauseDbg[] = {
    { "RESUME", SPR_UI_PLAY, A_RESUME },
    { "SAVE", SPR_UI_SAVE, A_SAVE },
    { "QUICKSAVE", SPR_UI_SAVE, A_QSAVE },
    { "QUICKLOAD", SPR_UI_LAUNCH, A_QLOAD },
    { "GOALS", SPR_UI_MAP, A_GOALS },
    { "REVERT TO LAUNCH", SPR_UI_LAUNCH, A_REVERT },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
    { "DEBUG", SPR_UI_MAP, A_DEBUG },
};
// Multiplayer.
static const PauseItem s_pauseNet[] = {
    { "RESUME", SPR_UI_PLAY, A_RESUME },
    { "GOALS", SPR_UI_MAP, A_GOALS },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
    { "LEAVE SESSION", SPR_UI_ARROW_RIGHT, A_LEAVE },
};
static const PauseItem s_pauseNetDbg[] = {   // the same plus DEBUG (Settings > DEBUG MENU ON)
    { "RESUME", SPR_UI_PLAY, A_RESUME },
    { "GOALS", SPR_UI_MAP, A_GOALS },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
    { "DEBUG", SPR_UI_MAP, A_DEBUG },
    { "LEAVE SESSION", SPR_UI_ARROW_RIGHT, A_LEAVE },
};
static const PauseItem s_ask[] = {
    { "NO", SPR_UI_BACK, A_STAY },
    { "YES", SPR_UI_ARROW_RIGHT, A_LEAVE_YES },
};
static const PauseItem s_dead[] = {
    { "SWITCH TO NEAREST CRAFT", SPR_UI_ARROW_RIGHT, A_SWITCH },   // dropped when nothing survives
    { "REVERT TO LAUNCH", SPR_UI_LAUNCH, A_REVERT },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
};
static const PauseItem s_deadNet[] = {   // no REVERT: the world is shared
    { "SWITCH TO NEAREST CRAFT", SPR_UI_ARROW_RIGHT, A_SWITCH },
    { "BACK TO BUILDER", SPR_UI_BACK, A_BUILDER },
    { "MAIN MENU", SPR_UI_SETTINGS, A_MENU },
};
static int s_asking;   // LEAVE SESSION? is up

int flight_destroyed_panel(void) {
    return !g_fl.paused && g_fl.destroyedT >= DESTROYED_DELAY;
}

static const PauseItem *items_net(int *n, float *y0) {
    if (s_asking) {
        *n = 2;
        *y0 = 120.0f;
        return s_ask;
    }
    if (g_fl.paused && g_game.settings.debugMenu) {
        *n = (int)(sizeof s_pauseNetDbg / sizeof s_pauseNetDbg[0]);
        *y0 = 12.0f;
        return s_pauseNetDbg;
    }
    if (g_fl.paused) {
        *n = (int)(sizeof s_pauseNet / sizeof s_pauseNet[0]);
        *y0 = 12.0f;
        return s_pauseNet;
    }
    *n = (int)(sizeof s_deadNet / sizeof s_deadNet[0]);
    *y0 = 62.0f;
    if (world_nearest_craft(&g_game.world) >= 0) return s_deadNet;
    *n -= 1;
    *y0 = 78.0f;
    return s_deadNet + 1;
}

static const PauseItem *items(int *n, float *y0) {
    s_asking = fpa_asking(s_asking, g_fl.paused, g_game.online);   // not past the menu closing, nor past the session
    if (g_game.online) return items_net(n, y0);
    if (g_fl.paused && g_game.settings.debugMenu) {
        *n = (int)(sizeof s_pauseDbg / sizeof s_pauseDbg[0]);
        *y0 = 6.0f;
        return s_pauseDbg;
    }
    if (g_fl.paused) {
        *n = (int)(sizeof s_pause / sizeof s_pause[0]);
        *y0 = 6.0f;
        return s_pause;
    }
    *n = (int)(sizeof s_dead / sizeof s_dead[0]);
    *y0 = 62.0f;
    if (world_nearest_craft(&g_game.world) >= 0) return s_dead;
    *n -= 1;                  // nothing to switch to: hide the first row
    *y0 = 78.0f;
    return s_dead + 1;
}

// 8 rows (9 with DEBUG) fill the 240 px touch screen; the 3-row crash panel keeps big buttons.
static float pitch(int n) { return n > 8 ? 26.0f : n > 5 ? 29.0f : 44.0f; }
static float btn_h(int n) { return n > 8 ? 24.0f : n > 5 ? 27.0f : BTN_H; }

// PHOTO is offered by the pause menu, not by the crash panel or the LEAVE question.
static int has_photo(void) { return g_fl.paused && !s_asking; }

static void switch_nearest(void) {
    World *w = &g_game.world;
    int idx = world_nearest_craft(w);
    char buf[40], nm[24];
    if (idx < 0 || !netplay_fly(w, idx)) return;
    wsfmt_display_name(nm, (int)sizeof nm, w->crafts[idx].name, "CRAFT");
    snprintf(buf, sizeof buf, "SWITCHED TO %s", nm);
    flight_msg_drop("CRASHED");   // another craft is flown now
    flight_msg(buf, UI_GOOD);
    log_printf("flight: crash menu -> craft %d", idx);
}

static void run(int act) {
    g_fl.pauseNote[0] = 0;
    // Leaving the crash panel: the wreck is not a flight to CONTINUE.
    if (!g_fl.paused && (act == A_BUILDER || act == A_MENU)) g_game.flightActive = 0;
    switch (act) {
    case A_RESUME: g_fl.paused = 0; break;
    case A_SAVE: s_savePending = 1; break;   // written next frame, after "SAVING..." shows
    case A_QSAVE:   // queued at once; the flight goes on and shows QUICKSAVED
        flight_act_quicksave();
        g_fl.paused = 0;
        g_fl.heldMask = input_held();
        break;
    case A_QLOAD: flight_act_quickload(); break;   // loads when the read is back (resets g_fl)
    case A_GOALS: g_fl.goalsOpen = 1; break;
    case A_REVERT: g_fl.paused = 0; flight_act_revert(); break;
    case A_BUILDER: g_fl.paused = 0; flight_act_scene("builder"); break;
    case A_MENU: g_fl.paused = 0; flight_act_scene("menu"); break;
    case A_DEBUG: debugmenu_open(); break;
    case A_LEAVE: s_asking = 1; g_fl.pauseSel = 0; break;   // NO is picked
    case A_STAY: s_asking = 0; g_fl.pauseSel = 0; break;
    case A_LEAVE_YES:
        s_asking = 0;
        g_fl.paused = 0;
        netplay_leave();
        break;
    case A_SWITCH: switch_nearest(); break;
    default: break;
    }
    // The A that chose RESUME / SWITCH is still down: it must not fire the jetpack of the craft flown next.
    g_fl.heldMask = ia_mask_after_menu(g_fl.heldMask, input_held(), !g_fl.paused);
}

void flight_pause_update(void) {
    int n, i;
    float y0;
    const PauseItem *it = items(&n, &y0);
    if (g_fl.paused && g_fl.goalsOpen) {
        flight_goals_update();
        return;
    }
    if (g_fl.paused && flight_quickload_busy()) return;   // QUICKLOAD is reading: no input
    if (s_savePending == 1) {   // "SAVING..." has been on screen for a frame: queue the save
        int before = save_last_job();
        flight_act_save();
        s_saveJob = save_last_job() != before ? save_last_job() : 0;
        s_savePending = s_saveJob ? 2 : 0;
        return;
    }
    if (s_savePending == 2) {   // the SD write runs on the save worker; the menu waits for it
        int st = save_job_status(s_saveJob);
        if (st == SAVE_JOB_PENDING) return;
        if (st == SAVE_JOB_FAILED) flight_msg("SAVE FAILED", UI_BAD);
        s_savePending = 0;
        s_saveJob = 0;
        return;
    }
    if (s_asking && input_pressed(KEY_B)) {
        s_asking = 0;
        return;
    }
    if (g_fl.paused && (input_pressed(KEY_START) || input_pressed(KEY_B))) {
        g_fl.paused = 0;
        g_fl.heldMask = input_held();   // the B that closed the menu must not cut the throttle
        log_printf("flight: resumed");
        return;
    }
    if (g_fl.pauseSel >= n) g_fl.pauseSel = n - 1;
    // Crash panel: A was likely being mashed (staging) as it appeared; wait for a fresh press.
    if (!g_fl.paused && g_fl.destroyedT < DESTROYED_DELAY + DESTROYED_GUARD) return;
    if (g_fl.pauseSel < 0) {   // on PHOTO: any other direction goes back to the rows
        u32 back = uiopt_left() ? KEY_DRIGHT : KEY_DLEFT;   // away from where PHOTO is
        if (!has_photo() || input_pressed(back | KEY_DUP | KEY_DDOWN)) g_fl.pauseSel = 0;
    } else {
        if (input_repeat(KEY_DDOWN, 20, 6)) g_fl.pauseSel = (g_fl.pauseSel + 1) % n;
        if (input_repeat(KEY_DUP, 20, 6)) g_fl.pauseSel = (g_fl.pauseSel + n - 1) % n;
        if (has_photo() && input_pressed(uiopt_left() ? KEY_DLEFT : KEY_DRIGHT)) g_fl.pauseSel = -1;
    }
    if (input_pressed(KEY_A)) {
        if (g_fl.pauseSel < 0) photo_request();
        else run(it[g_fl.pauseSel].act);
        return;
    }
    if (has_photo() && ui_tap(PHOTO_X, PHOTO_Y, PHOTO_W, PHOTO_H)) {
        photo_request();
        return;
    }
    for (i = 0; i < n; i++) {
        if (ui_tap(BTN_X, y0 + (float)i * pitch(n), BTN_W, btn_h(n))) {
            g_fl.pauseSel = i;
            run(it[i].act);
            return;
        }
    }
}

// Crash panel step: the wait before the panel ends on any key press or screen tap.
void flight_destroyed_update(void) {
    if (g_fl.destroyedT < DESTROYED_DELAY) {
        if (input_pressed(IA_BUTTON_BITS) || input_touch_up()) g_fl.destroyedT = DESTROYED_DELAY;
        return;
    }
    flight_pause_update();
}

void flight_pause_draw_top(void) {
    if (g_fl.paused && g_fl.goalsOpen) {
        flight_goals_draw_top();
        return;
    }
    draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, RGBA(0, 0, 0, 120));
    if (g_fl.paused) {
        font_draw(200.0f, 112.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW,
                  s_savePending ? "SAVING..." : flight_quickload_busy() ? "LOADING..."
                  : g_game.online ? "GAME IS NOT PAUSED" : "PAUSED");
        if (g_fl.pauseNote[0])
            font_draw(200.0f, 140.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_SHADOW, g_fl.pauseNote);
        int good;
        const char *photo = photo_note(&good);
        if (photo) font_draw(200.0f, 156.0f, 1.0f, good ? UI_GOOD : UI_BAD, FONT_CENTER | FONT_SHADOW, photo);
    } else {
        char why[32];
        const int known = death_why_line(why, (int)sizeof why);   // what ended it, if we know
        ui_panel(98.0f, 92.0f, 204.0f, known ? 68.0f : 56.0f);
        font_draw(200.0f, 102.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "CRAFT DESTROYED");
        if (known) font_draw(200.0f, 124.0f, 1.0f, UI_TEXT, FONT_CENTER, why);
        font_draw(200.0f, known ? 140.0f : 126.0f, 1.0f, UI_DIM, FONT_CENTER, "CHOOSE ON THE TOUCH SCREEN");
    }
}

void flight_pause_draw_bottom(void) {
    int n, i;
    float y0;
    const PauseItem *it = items(&n, &y0);
    if (g_fl.paused && g_fl.goalsOpen) {
        flight_goals_draw_bottom();
        return;
    }
    draw_rect(0.0f, 0.0f, (float)BOT_W, 240.0f, RGB(14, 16, 20));
    if (!g_fl.paused)
        font_draw(160.0f, 40.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "CRAFT DESTROYED");
    if (s_asking) {
        font_draw(160.0f, 36.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "LEAVE SESSION?");
        font_draw(160.0f, 66.0f, 1.0f, UI_TEXT, FONT_CENTER, "YOU GO BACK TO YOUR OWN GAME.");
        if (netgame_mode() == NG_HOST)
            font_draw(160.0f, 82.0f, 1.0f, UI_TEXT, FONT_CENTER, "IT ENDS FOR ALL PLAYERS.");
    }
    for (i = 0; i < n; i++)
        ui_button(BTN_X, y0 + (float)i * pitch(n), BTN_W, btn_h(n), it[i].icon, it[i].label,
                  UI_ROW | (i == g_fl.pauseSel ? UI_ON : 0));
    if (has_photo())
        ui_button(PHOTO_X, PHOTO_Y, PHOTO_W, PHOTO_H, -1, "PHOTO",
                  photo_busy() ? UI_DISABLED : g_fl.pauseSel < 0 ? UI_ON : 0);
}
