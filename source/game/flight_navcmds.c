// flight_navcmds.c - emulator test commands for NAVIGATE TO and the debug autopilot
// (AUTOTEST builds only), used from scripts as `cmd TEXT`:
//   nav BODY           open the map and its NAVIGATE TO panel for BODY (same as tapping it)
//   nav off            close the panel
//   autopilot on|off   the DEBUG MENU AUTOPILOT toggle
//   fly BODY           what FLY HERE AUTOMATICALLY does (flight_ap_start)
//   land               what LAND HERE does (flight_ap_start_land)
//   apstop             what a player key does while it flies (AUTOPILOT OFF)
//   apstate            log autopilot phase, status, SOI, Pe, Ap, warp
//   navcraft           launch the host tests' transfer rocket (tests/test_transfer.c
//                      nav_test_rocket, full): two stages with an RTG, so it can turn on a
//                      days-long coast (the demo two-stage's battery runs flat)
#ifdef AUTOTEST

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "debugmenu.h"
#include "flight.h"
#include "flight_ap.h"
#include "game.h"
#include "mapview_int.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../sim/bodies.h"

static int nav_body(const char *s) {
    int i;
    for (i = 0; i < BODY_COUNT; i++)
        if (strncasecmp(s, g_bodies[i].name, strlen(g_bodies[i].name)) == 0) return i;
    return -1;
}

// pod + chute / heat shield / decoupler / tank 2x4 + RTG / Lumen / decoupler / tank 2x8 / Heron + fins
static void nav_craft(void) {
    Craft *bp = &g_game.blueprint;
    int pod, sh, d1, t1, e1, d2, t2;
    char msg[48];
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    sh = blueprint_attach(bp, P_HEATSHIELD_1, pod, ATT_BOTTOM, 0.0f, 0);
    sh = blueprint_attach(bp, P_DECOUPLER_1, sh, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_ADAPTER_21, sh, ATT_BOTTOM, 0.0f, 0);
    t1 = blueprint_attach(bp, P_TANK_2x4, d1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_RTG, t1, ATT_SIDE_R, 0.0f, 1);
    e1 = blueprint_attach(bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    d2 = blueprint_attach(bp, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(bp, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, "NAVTEST");
    snprintf(g_game.bpName, sizeof g_game.bpName, "%s", bp->name);
    if (!blueprint_validate(bp, msg, (int)sizeof msg) || game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("ncmd: navcraft failed: %s", msg);
        return;
    }
    flight_reset_state();
    if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
    log_printf("ncmd: navcraft launched parts=%d", g_game.world.crafts[g_game.world.active].nparts);
}

static bool nav_cmd(const char *t) {
    World *w = &g_game.world;
    if (strcmp(t, "navcraft") == 0) { nav_craft(); return true; }
    if (strcmp(t, "apstate") == 0) { flight_ap_log_state(w); return true; }
    if (strncmp(t, "toggle ", 7) == 0) { flight_act_toggle((PartKind)atoi(t + 7), "PART"); return true; }
    if (strcmp(t, "land") == 0) { log_printf("ncmd: land -> %d", flight_ap_start_land(w)); return true; }
    if (strcmp(t, "rcs") == 0) { flight_act_rcs(); return true; }
    if (strcmp(t, "apstop") == 0) { flight_ap_stop(1); return true; }
    if (strcmp(t, "autopilot on") == 0 || strcmp(t, "autopilot off") == 0) {
        debugmenu_set_autopilot(t[11] == 'n');
        log_printf("ncmd: autopilot %s", debugmenu_autopilot() ? "on" : "off");
        return true;
    }
    if (strcmp(t, "nav off") == 0) { mv_nav_close(); return true; }
    if (strncmp(t, "nav ", 4) == 0 && nav_body(t + 4) >= 0) {
        if (!g_fl.mapOpen) flight_act_map();
        mv_set_focus(nav_body(t + 4));
        mv_nav_set(nav_body(t + 4));
        return true;
    }
    if (strncmp(t, "fly ", 4) == 0 && nav_body(t + 4) >= 0) {
        log_printf("ncmd: fly %s -> %d", t + 4, flight_ap_start(w, nav_body(t + 4)));
        return true;
    }
    return false;
}

__attribute__((constructor)) static void nav_cmd_hook(void) { autotest_set_cmd_handler(nav_cmd); }

#endif
