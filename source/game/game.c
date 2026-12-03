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
#include "../sim/bodies.h"
#include "../sim/blueprint.h"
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
    flight_log_load();
    timing_force_mode(g_game.settings.fpsMode);   // 0 adaptive, 30, 60
}

int game_launch(char *msg, int msgLen) {
    if (!blueprint_validate(&g_game.blueprint, msg, msgLen)) return -1;
    if (g_game.online) return netplay_launch(msg, msgLen);   // into the running shared world
    world_init(&g_game.world);
    Craft c;
    blueprint_spawn(&g_game.blueprint, &c, g_game.world.time, g_game.world.nextUid++, 0);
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
    Settings *s = &g_game.settings;
    int n = snprintf(buf, CAP, "showFps %d\nfpsMode %d\ninvertRotate %d\ndebugMenu %d\nsoundVol %d\nmusicVol %d\nnoShake %d\n",
                     s->showFps, s->fpsMode, s->invertRotate, s->debugMenu, s->soundVol, s->musicVol, s->noShake);
    if (n < 0 || n >= CAP) {
        free(buf);
        return -1;
    }
    return save_write_async(GAME_DIR "/settings.txt", buf, (size_t)n, done, 0) > 0 ? 0 : -1;   // owns buf
}

int game_settings_load(void) {
    size_t n = 0;
    char *buf = save_read_file(GAME_DIR "/settings.txt", &n);
    if (!buf) return -1;
    Settings *s = &g_game.settings;
    // Old files may still carry hudScale / tutorialSeen lines: unknown keys are ignored.
    const char *keys[] = { "showFps", "fpsMode", "invertRotate", "debugMenu", "soundVol", "musicVol", "noShake" };
    int *vals[] = { &s->showFps, &s->fpsMode, &s->invertRotate, &s->debugMenu, &s->soundVol, &s->musicVol, &s->noShake };
    for (int i = 0; i < 7; i++) {
        const char *p = strstr(buf, keys[i]);
        if (p) sscanf(p + strlen(keys[i]), "%d", vals[i]);
    }
    free(buf);
    s->soundVol = snd_vol_clamp(s->soundVol);
    s->musicVol = snd_vol_clamp(s->musicVol);
    return 0;
}
