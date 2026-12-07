// game.c - shared state, launch, settings file, scene registration.
// Registers every scene (all of them are always linked) and loads state.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flight_log.h"
#include "game.h"
#include "netplay.h"
#include "scene.h"
#include "../core/snd_logic.h"
#include "../core/uiopt.h"
#include "../sim/bodies.h"
#include "../sim/blueprint.h"
#include "../sim/launchsite.h"
#include "../sim/terrain.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../platform/timing.h"
#include "../render/planetdraw.h"
#include "../render/fx.h"

GameState g_game;

extern const Scene scene_menu;
extern const Scene scene_builder;
extern const Scene scene_flight;
extern const Scene scene_settings;
extern const Scene scene_saves;
extern const Scene scene_netlobby;
extern const Scene scene_updater;
extern const Scene scene_flightlog;
extern const Scene scene_rendertest;

void game_register_scenes(void) {
    const Scene *list[] = { &scene_menu, &scene_builder, &scene_flight,
                            &scene_settings, &scene_saves, &scene_netlobby, &scene_updater, &scene_rendertest,
                            &scene_flightlog };
    for (unsigned i = 0; i < sizeof list / sizeof list[0]; i++)
        scene_register(list[i]);
    game_init();
}

void game_init(void) {
    static int done;
    if (done) return;
    done = 1;
    memset(&g_game, 0, sizeof g_game);
    g_game.worldSlot = -1;
    bodies_init();
    planetdraw_init();
    fx_init();
    blueprint_clear(&g_game.blueprint);
    g_game.settings.soundVol = SND_VOL_SOUND;
    g_game.settings.musicVol = SND_VOL_MUSIC;
    game_settings_load();
    uiopt_set(g_game.settings.leftHand, g_game.settings.bigText, g_game.settings.dimPanels);
    flight_log_load();
    timing_force_mode(g_game.settings.fpsMode);   // 0 adaptive, 30, 60
}

int game_launch(char *msg, int msgLen) {
    if (!blueprint_validate(&g_game.blueprint, msg, msgLen)) return -1;
    if (g_game.online) return netplay_launch(msg, msgLen);   // into the running shared world
    world_init(&g_game.world);
    int site = launchsite_clamp(g_game.launchSite ? g_game.launchSite : g_game.launchPad + 1);
    int slot = launchsite_slot_valid(site, g_game.launchSlot) ? g_game.launchSlot : 0;
    g_game.world.site = (uint8_t)site;
    g_game.world.slot = (uint8_t)slot;
    g_game.world.pad = (uint8_t)site;     // what a game from before the sites reads: the pad it left from
    launchsite_set_ground(&g_game.world, 0);   // the strip of sites: one flat ground under every berth
    Craft c;
    blueprint_spawn(&g_game.blueprint, &c, g_game.world.time, g_game.world.nextUid++, launchsite_berth(site, slot));
    int idx = world_add_craft(&g_game.world, &c);
    if (idx < 0) { snprintf(msg, (size_t)msgLen, "WORLD FULL"); return -1; }
    world_set_active(&g_game.world, idx);
    g_game.flightActive = 1;
    g_game.launched = g_game.blueprint;
    g_game.worldSlot = -1;   // a new flight: SAVE must not overwrite the slot it was loaded from
    g_game.savedTime = -1.0;   // not saved yet
    fx_clear();
    log_printf("game: launch '%s' parts=%d", g_game.bpName, c.nparts);
    return 0;
}

int game_settings_save(void (*done)(bool ok, int user)) {
    // The SD write stalled the frame 134-175 ms: it runs on the save worker (save.h) and
    // `done` gets the result from save_pump(). A newer change replaces a queued one.
    enum { CAP = 256 };
    char *buf = malloc(CAP);
    if (!buf) return -1;
    int n = settings_format(&g_game.settings, buf, CAP);
    if (n < 0) {
        free(buf);
        return -1;
    }
    return save_write_async(GAME_DIR "/settings.txt", buf, (size_t)n, done, 0) > 0 ? 0 : -1;   // owns buf
}

int game_settings_load(void) {
    size_t n = 0;
    char *buf = save_read_file(GAME_DIR "/settings.txt", &n);
    if (!buf) return -1;
    settings_parse(buf, &g_game.settings);
    free(buf);
    return 0;
}
