// flight_auto.c - autosave (AUTO slot) and QUICKSAVE / QUICKLOAD for the flight scene.
// The AUTO file is written every AUTO_GAME_S of game time (never more often than
// AUTO_MIN_REAL_S of real time, so rails warp cannot make it save every frame) and soon after
// the active craft enters another body's sphere of influence. The write itself runs on the
// save worker (worldsave_save -> save_write_async: temp file, then rename); the main thread
// only encodes the buffer (the cost is logged: "worldsave: slot 3 queued ... main thread").
#include <stdio.h>
#include <stdlib.h>
#include "flight.h"
#include "netplay.h"
#include "worldsave.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../render/fx.h"
#include "../ui/ui.h"

#define AUTO_GAME_S 300.0      // game seconds between timed autosaves
#define AUTO_MIN_REAL_S 30.0f  // ... and at least this much real time
#define AUTO_SOI_REAL_S 5.0f   // after an SOI change (a craft skimming the edge must not save in a loop)

static double s_lastT;          // world time of the last autosave (or flight start / load)
static float s_realGap;         // real seconds since then
static int s_soiWant;           // an SOI change is waiting for its autosave
static double s_intervalS = AUTO_GAME_S;
static float s_minRealS = AUTO_MIN_REAL_S;
static int s_quickLoading;      // QUICKLOAD read queued on the save worker

void flight_autosave_reset(void) {
    s_lastT = g_game.world.time;
    s_realGap = 0.0f;
    s_soiWant = 0;
}

void flight_autosave_interval(double gameSeconds) {   // emulator scripts only
    s_intervalS = gameSeconds > 0.0 ? gameSeconds : AUTO_GAME_S;
    s_minRealS = gameSeconds > 0.0 ? 2.0f : AUTO_MIN_REAL_S;
}

void flight_autosave_request(void) { s_soiWant = 1; }

void flight_autosave_step(float dt) {
    const World *w = &g_game.world;
    int timed, soi;
    s_realGap += dt;
    if (g_game.online) return;   // the shared world is kept by the session, never in my save files
    // A wreck or a lost craft never replaces the last good autosave; nothing changed = nothing to write.
    if (!flight_active_ok() || w->time == s_lastT) return;
    timed = w->time - s_lastT >= s_intervalS && s_realGap >= s_minRealS;
    soi = s_soiWant && s_realGap >= AUTO_SOI_REAL_S;
    if ((!timed && !soi) || save_busy()) return;   // busy: try again next step
    s_soiWant = 0;
    s_lastT = w->time;
    s_realGap = 0.0f;
    if (worldsave_save(WORLDSAVE_AUTO) == 0) {
        flight_msg("AUTOSAVED", UI_DIM);
        log_printf("flight: autosave t=%.1f (%s)", w->time, soi ? "new sphere of influence" : "timer");
    } else {
        log_printf("flight: autosave FAILED");
    }
}

void flight_act_quicksave(void) {
    if (netplay_refuse()) return;
    if (!flight_active_ok()) {
        flight_msg("NOTHING TO SAVE", UI_BAD);
        return;
    }
    if (worldsave_save(WORLDSAVE_QUICK) == 0) flight_msg("QUICKSAVED", UI_GOOD);
    else flight_msg("QUICKSAVE FAILED", UI_BAD);
    log_printf("flight: quicksave t=%.1f", g_game.world.time);
}

// Save worker -> save_pump: the quick file has been read; load it into the running flight.
static void quick_read_done(void *data, size_t size, bool found, int user) {
    (void)user;
    s_quickLoading = 0;
    if (data && worldsave_load_buf(WORLDSAVE_QUICK, data, size) == 0) {
        fx_clear();   // no smoke or sparks from the flight being replaced
        flight_reset_state();   // fresh camera / HUD for the loaded world; closes the pause menu
        flight_autosave_reset();
        flight_msg("QUICKLOADED", UI_GOOD);
        log_printf("flight: quickload t=%.1f", g_game.world.time);
    } else {
        snprintf(g_fl.pauseNote, sizeof g_fl.pauseNote, "%s", found ? "QUICKSAVE UNREADABLE" : "NO QUICKSAVE YET");
        log_printf("flight: quickload failed (%s)", found ? "unreadable" : "no file");
    }
    free(data);
}

void flight_act_quickload(void) {
    if (netplay_refuse()) return;
    if (s_quickLoading) return;
    if (worldsave_read_async(WORLDSAVE_QUICK, quick_read_done, 0)) s_quickLoading = 1;
    else snprintf(g_fl.pauseNote, sizeof g_fl.pauseNote, "CANNOT LOAD");
}

int flight_quickload_busy(void) { return s_quickLoading; }
