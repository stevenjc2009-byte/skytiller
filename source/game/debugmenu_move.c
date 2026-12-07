// debugmenu_move.c - DEBUG MENU teleport, the screen side: which craft, the flight state after the move.
// The maths (orbit / land spot, the clean state of the craft) is debugmenu_place.c, host tested.
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "debugmenu_int.h"
#include "debugmenu_place.h"
#include "flight.h"
#include "netplay.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/world.h"
#define PI_D 3.14159265358979323846
#define SLOPE_OK 0.12       // tan of the steepest ground we will happily stand on (~7 degrees)

// ---------- teleport ----------

// The craft I fly. Never another player's copy (online the active slot can still point at one for a moment).
Craft *debug_active_craft(void) {
    World *w = &g_game.world;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) return NULL;
    if (w->crafts[w->active].remote) return NULL;
    return &w->crafts[w->active];
}

double debug_sun_angle(int body) { return dbg_sun_angle(&g_game.world, body); }
double debug_orbit_alt(int body) { return dbg_orbit_alt(body); }

// Flight state after any teleport: camera, map, unsaved mark, warp.
static void finish_move(Craft *c, int body) {
    World *w = &g_game.world;
    g_game.savedTime = -1.0;   // the flight changed: leaving it must ask about saving
    if (g_game.online) netplay_set_warp(w, 0);   // the clock is the relay's: my wish is 1x (online w->warpIndex is theirs)
    g_fl.prevValid = 0;
    g_fl.gforce = 0.0f;
    g_fl.wasGrounded = 0;
    g_fl.destroyedT = -1.0f;
    flight_map_close();
    g_fl.jetTouch = 0;
    g_fl.camUid = 0;            // follow the active craft ...
    g_fl.camLastUid = 0;        // ... straight there: no slide across the system
    g_fl.camOff = v2d(0.0, 0.0);
    g_fl.activeUid = c->uid;
    flight_view_fit_zoom();
    g_fl.zoom = g_fl.zoomTarget;
    fx_clear();
    if (body_soi_at(c->pos, w->time) != body)
        log_printf("debug: WARNING soi mismatch: placed in %s, world says %s", g_bodies[body].name,
                   g_bodies[body_soi_at(c->pos, w->time)].name);
}

void debug_put_orbit(Craft *c, int body) {
    dbg_place_orbit(&g_game.world, c, body, g_game.online);
    finish_move(c, body);
}

int debug_put_land(Craft *c, int body, char *msg, int msgLen) {
    DbgLand l;
    dbg_place_land(&g_game.world, c, body, g_game.online, &l);
    finish_move(c, body);
    log_printf("debug: land %s ang=%.4f slope=%.3f clear=%.5f", g_bodies[body].name, l.ang, l.slope, l.clear);
    if (l.slope > SLOPE_OK) snprintf(msg, (size_t)msgLen, "STEEP GROUND %.0f DEG", atan(l.slope) * 180.0 / PI_D);
    return 0;
}
