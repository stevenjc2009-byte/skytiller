// undock_pick.c - the list of docked pairs (undock_pick.h). The pilot's game undocks at once; a rider's
// pick is sent to the pilot's game.
#include <stdio.h>
#include <string.h>
#include "undock_pick.h"
#include "flight.h"
#include "netgame.h"
#include "netplay.h"
#include "scene.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/dock.h"
#include "../sim/dock_pick.h"
#include "../sim/remote.h"
#include "../ui/ui.h"

#define PICK_MAX 12
#define PICK_ROWS 4     // rows on the screen; with more pairs the last row is MORE

typedef struct { float x, y, w, h; } Rect;

static const Rect R_BACK = { 10.0f, 198.0f, 300.0f, 38.0f };
static int s_uid;       // craft the list is about, 0 = closed
static int s_nparts;    // its part count: a split or a docking makes the list old
static int s_page;
static const Scene *s_scene;

static Rect row_rect(int i) {
    Rect r = { 10.0f, 28.0f + (float)i * 42.0f, 300.0f, 38.0f };
    return r;
}

static bool tap(const Rect *r) { return ui_tap(r->x, r->y, r->w, r->h); }

// The craft the list is about, NULL = gone or changed.
static Craft *target(void) {
    World *w = &g_game.world;
    int i;
    if (!s_uid || !g_game.online || !netgame_joined()) return NULL;
    i = world_find_uid(w, s_uid);
    if (i < 0 || w->crafts[i].nparts != s_nparts || dock_pairs(&w->crafts[i]) < 2) return NULL;
    return &w->crafts[i];
}

int undock_pick_start(int slot) {
    const Craft *c = &g_game.world.crafts[slot];
    if (!g_game.online || !netgame_joined() || dock_pairs(c) < 2) return 0;
    s_uid = c->uid;
    s_nparts = c->nparts;
    s_page = 0;
    s_scene = scene_current();
    ui_drop_touch();
    log_printf("netplay: undock list uid=%d pairs=%d", (int)c->uid, dock_pairs(c));
    return 1;
}

int undock_pick_open(void) {
    if (s_uid && !target()) s_uid = 0;
    return s_uid != 0;
}

void undock_pick_close(void) { s_uid = 0; }

void undock_pick_frame(void) {
    if (s_uid && scene_current() != s_scene) s_uid = 0;
}

static void pick(const Craft *c, int port) {
    World *w = &g_game.world;
    int slot = world_find_uid(w, c->uid), rc;
    NetSync *s = netgame_sync();
    char b[40];
    undock_pick_close();
    if (!c->remote) {   // I fly it
        if (netplay_locked()) { netplay_set_warp(w, 0); return; }
        rc = world_undock(w, slot, port);
        flight_msg(rc == DOCK_NO_ROOM ? "WORLD FULL: CANNOT UNDOCK" : rc < 0 ? "NOT DOCKED" : "UNDOCKED", rc < 0 ? UI_DIM : UI_GOOD);
        log_printf("flight: undock picked port=%d other %d", port, rc);
        return;
    }
    if (netgame_engines_locked()) {   // the pilot warps, and a rider cannot stop it
        snprintf(b, sizeof b, "WAIT: %s IS WARPING", netplay_name(c->remote));
        flight_msg(b, UI_ACCENT);
        return;
    }
    rc = s && netsync_request_undock(s, c->uid, (uint16_t)port);
    log_printf("netplay: undock asked uid=%d port=%d rc=%d", (int)c->uid, port, rc);
    flight_msg(rc ? "UNDOCK ASKED" : "NO CONNECTION", rc ? UI_ACCENT : UI_BAD);
}

static int rows_per_page(int n) { return n > PICK_ROWS ? PICK_ROWS - 1 : PICK_ROWS; }

void undock_pick_update(void) {
    DockPick list[PICK_MAX];
    const Craft *c = target();
    int i, n, per;
    g_fl.jetTouch = 0;
    if (!c || tap(&R_BACK)) { undock_pick_close(); return; }
    n = dock_pick_list(c, list, PICK_MAX);
    per = rows_per_page(n);
    if (s_page * per >= n) s_page = 0;
    for (i = 0; i < per && s_page * per + i < n; i++) {
        Rect r = row_rect(i);
        if (tap(&r)) { pick(c, list[s_page * per + i].port); return; }
    }
    if (n > PICK_ROWS) {
        Rect r = row_rect(PICK_ROWS - 1);
        if (tap(&r)) s_page++;
    }
}

// owner 0 = a part nobody has docked in from outside: it is of whoever flies the craft.
static const char *owner_word(char *out, int n, int owner, int flier) {
    int me = g_game.world.net.player, p = owner ? owner : flier ? flier : me;
    const char *s = p == me ? "YOU" : netplay_name(p);
    snprintf(out, (size_t)n, "%s", s);   // netplay_name has one buffer: copy before the next call
    return out;
}

void undock_pick_draw(void) {
    DockPick list[PICK_MAX];
    const Craft *c = target();
    int i, n, per;
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGB(16, 19, 24));
    if (!c) return;
    n = dock_pick_list(c, list, PICK_MAX);
    per = rows_per_page(n);
    font_draw(160.0f, 8.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, "UNDOCK WHICH PAIR?");
    for (i = 0; i < per && s_page * per + i < n; i++) {
        const DockPick *p = &list[s_page * per + i];
        Rect r = row_rect(i);
        char a[NET_NAME_LEN + 4], b[NET_NAME_LEN + 4], who[40], ships[40];
        snprintf(who, sizeof who, "%s - %s", owner_word(a, sizeof a, p->ownerA, c->remote),
                 owner_word(b, sizeof b, p->ownerB, c->remote));
        snprintf(ships, sizeof ships, "%s - %s", p->shipA, p->shipB);
        ui_button(r.x, r.y, r.w, r.h, -1, NULL, 0);
        font_draw(160.0f, r.y + 11.0f, 1.0f, UI_TEXT, FONT_CENTER, who);
        font_draw(160.0f, r.y + 25.0f, 1.0f, UI_DIM, FONT_CENTER, ships);
    }
    if (n > PICK_ROWS) {
        Rect r = row_rect(PICK_ROWS - 1);
        ui_button(r.x, r.y, r.w, r.h, -1, "MORE", 0);
    }
    ui_button(R_BACK.x, R_BACK.y, R_BACK.w, R_BACK.h, -1, "BACK", 0);
}
