// netplay_ride.c - bottom screen while my craft is docked to the other player's craft and he flies it:
// UNDOCK (asks his game to let me go), TEAM, MAP, MENU, VIEW, ZOOM. The camera follows the ship.
#include <stdio.h>
#include "flight.h"
#include "flight_fmt.h"
#include "netgame.h"
#include "netplay.h"
#include "netteam.h"
#include "undock_pick.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define ASK_AGAIN 3.0f   // s the button rests after a tap

typedef struct { float x, y, w, h; } Rect;

static const Rect R_UNDOCK = { 60.0f, 64.0f, 200.0f, 44.0f };
static const Rect R_TEAM = { 60.0f, 114.0f, 200.0f, 40.0f };
static const Rect R_MAP = { 4.0f, 188.0f, 60.0f, 48.0f };
static const Rect R_MENU = { 67.0f, 188.0f, 60.0f, 48.0f };
static const Rect R_VIEW = { 130.0f, 188.0f, 60.0f, 48.0f };
static const Rect R_ZOUT = { 193.0f, 188.0f, 60.0f, 48.0f };
static const Rect R_ZIN = { 256.0f, 188.0f, 60.0f, 48.0f };
static float s_rest;     // s until UNDOCK may be tapped again

// LEFT-HANDED mirrors the rectangles (the two centred ones stay where they are).
static float left_of(const Rect *r) { return uiopt_mx(r->x, r->w); }
static bool tap(const Rect *r) { return ui_tap(left_of(r), r->y, r->w, r->h); }
static bool held(const Rect *r) { return ui_touching(left_of(r), r->y, r->w, r->h); }
static void button(const Rect *r, int icon, const char *label, int flags) {
    ui_button(left_of(r), r->y, r->w, r->h, icon, label, flags);
}

static void ask_undock(void) {
    int i = netplay_riding(), rc;
    NetSync *s = netgame_sync();
    if (i < 0 || !s) return;
    if (undock_pick_start(i)) return;   // three or more ships: he chooses the pair
    if (netgame_engines_locked()) {   // the pilot warps, and a rider cannot stop it
        char b[40];
        snprintf(b, sizeof b, "WAIT: %s IS WARPING", netplay_name(g_game.world.crafts[i].remote));
        flight_msg(b, UI_ACCENT);
        return;
    }
    rc = netsync_request_undock(s, g_game.world.crafts[i].uid, 0xFFFF);
    log_printf("netplay: undock asked uid=%d rc=%d", (int)g_game.world.crafts[i].uid, rc);
    flight_msg(rc ? "UNDOCK ASKED" : "NO CONNECTION", rc ? UI_ACCENT : UI_BAD);   // 1 = sent
    if (rc) s_rest = ASK_AGAIN;
}

void netplay_ride_update(void) {
    if (s_rest > 0.0f) s_rest -= 1.0f / 60.0f;
    g_fl.jetTouch = 0;
    if (tap(&R_MAP)) flight_act_map();
    if (tap(&R_MENU)) {
        g_fl.paused = 1;
        g_fl.pauseSel = 0;
        return;
    }
    if (tap(&R_TEAM)) { netteam_show(NTM_MAIN); return; }
    if (s_rest <= 0.0f && tap(&R_UNDOCK)) ask_undock();
    if (tap(&R_VIEW)) flight_cycle_target();
    if (held(&R_ZOUT)) g_fl.zoomTarget /= 1.0f + 2.0f / 60.0f;
    if (held(&R_ZIN)) g_fl.zoomTarget *= 1.0f + 2.0f / 60.0f;
    g_fl.zoomTarget = clampf(g_fl.zoomTarget, FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
}

void netplay_ride_draw(void) {
    const World *w = &g_game.world;
    char b[40];
    ui_panel(4.0f, 4.0f, 312.0f, 176.0f);
    int ship = netplay_riding();
    snprintf(b, sizeof b, "%s IS FLYING", netplay_name(ship >= 0 ? w->crafts[ship].remote : 0));
    font_draw(160.0f, 22.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, b);
    font_draw(160.0f, 48.0f, 1.0f, UI_TEXT, FONT_CENTER, "YOUR CRAFT IS DOCKED TO THIS ONE");
    button(&R_UNDOCK, SPR_UI_STAGE, s_rest > 0.0f ? "ASKED..." : "UNDOCK", UI_ROW | (s_rest > 0.0f ? UI_DISABLED : 0));
    ffmt_warp(b, (int)sizeof b, w->warpIndex);
    button(&R_TEAM, -1, "TEAM", 0);
    font_draw(160.0f, 163.0f, 1.0f, w->warpIndex ? UI_ACCENT : UI_DIM, FONT_CENTER, w->warpIndex ? b : "WARP 1x");
    button(&R_MAP, SPR_UI_MAP, "MAP", g_fl.mapOpen ? UI_ON : 0);
    button(&R_MENU, SPR_UI_PAUSE, "MENU", 0);
    button(&R_VIEW, SPR_UI_ARROW_RIGHT, "VIEW", 0);
    button(&R_ZOUT, SPR_UI_ZOOM_OUT, "ZOOM", 0);
    button(&R_ZIN, SPR_UI_ZOOM_IN, "ZOOM", 0);
}
