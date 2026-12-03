// game.h - shared game state and scene hand-offs (no rendering here).
// Scene names: "title" (platform), "menu", "builder", "flight", "settings",
// "saves". The map view is part of "flight" (mapview.h), not its own scene.
#ifndef SKY_GAME_H
#define SKY_GAME_H

#include <stdbool.h>
#include "../sim/world.h"

typedef struct {
    int showFps;        // debug overlay (timing_draw_overlay) on the top screen
    int fpsMode;        // 0 adaptive 60/30, 30 = locked 30, 60 = locked 60
    int invertRotate;   // 1 = circle pad left turns the craft right
    int soundVol;       // 0 (off) .. 10
    int musicVol;       // 0 (off) .. 10
    int debugMenu;      // 1 = flight pause menu offers DEBUG (teleport to every body); default 0
    int noShake;        // 1 = no camera shake at liftoff / in a crash; default 0 (shake on)
} Settings;

typedef struct {
    Craft blueprint;        // the design in the builder (local coords, see blueprint.h)
    char bpName[24];        // current design name ("" = unsaved)
    World world;            // the flight in progress
    int flightActive;       // 1 => world holds a flight that can be resumed
    int worldSlot;          // save slot the flight came from / goes to (0..2), -1 none
    Craft launched;         // the design this flight was launched with (REVERT uses it)
    Settings settings;
    double savedTime;       // world.time when the flight was last saved / loaded; -1 = never
    int online;             // 1 = world is the shared one of a multiplayer session (netplay.h)
} GameState;   // in memory only: never written to the SD card

extern GameState g_game;

#define GAME_DIR "sdmc:/skytiller"
#define GAME_CRAFT_DIR "sdmc:/skytiller/crafts"
#define GAME_WORLD_DIR "sdmc:/skytiller/saves"

// Startup: bodies_init, planetdraw/fx init, settings + last blueprint load.
void game_init(void);

// Fresh world with the current blueprint standing on the Earth pad.
// Returns 0 on success, -1 (msg filled) if the blueprint is not launchable.
int game_launch(char *msg, int msgLen);

// Settings persistence (GAME_DIR/settings.txt). Return 0 on success.
// save: queued on the save worker (no SD stall), 0 = queued. `done` (may be NULL) gets the
// write result later, on the main thread, from save_pump(). -1 = not queued (no call).
int game_settings_save(void (*done)(bool ok, int user));
int game_settings_load(void);

#endif
