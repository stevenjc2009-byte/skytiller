// flight_landcmds.c - emulator test command for LAND HERE (AUTOTEST builds only):
//   landcraft      launch a small lander: pod1 / solar drum / tank 2x2 / Wren / legs
//   landcraft cap  launch a capsule: chute / pod1 / heat shield / decoupler / tank 2x4 / Lumen
//                  (then `cmd orbit BODY ALT` puts it in orbit, `cmd land` starts the landing)
#ifdef AUTOTEST

#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "game.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"

static void land_craft(int cap) {
    Craft *bp = &g_game.blueprint;
    char msg[48];
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    if (cap) {
        blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
        p = blueprint_attach(bp, P_HEATSHIELD_2, p, ATT_BOTTOM, 0.0f, 0);
        p = blueprint_attach(bp, P_DECOUPLER_2, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ENG_LUMEN, t, ATT_BOTTOM, 0.0f, 0);
    } else {
        p = blueprint_attach(bp, P_BATT_1, p, ATT_BOTTOM, 0.0f, 0);   // was the Sun Drum (LEGACY)
        blueprint_attach(bp, P_SOLAR_TILE, p, ATT_SIDE_R, 0.0f, 1);
        t = blueprint_attach(bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, -1.0f, 1);
        blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    }
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, cap ? "CAPSULE" : "LANDER");
    snprintf(g_game.bpName, sizeof g_game.bpName, "%s", bp->name);
    if (!blueprint_validate(bp, msg, (int)sizeof msg) || game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("lcmd: landcraft failed: %s", msg);
        return;
    }
    flight_reset_state();
    if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
    log_printf("lcmd: landcraft launched parts=%d", g_game.world.crafts[g_game.world.active].nparts);
}

static bool land_cmd(const char *t) {
    if (strcmp(t, "landcraft") == 0) { land_craft(0); return true; }
    if (strcmp(t, "landcraft cap") == 0) { land_craft(1); return true; }
    return false;
}

__attribute__((constructor)) static void land_cmd_hook(void) { autotest_set_cmd_handler(land_cmd); }

#endif
