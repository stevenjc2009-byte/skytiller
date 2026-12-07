// netplay.c - see netplay.h. The pure parts are in netplay_logic.c.
#include "netplay.h"
#include "netteam.h"
#include "undock_pick.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "flight.h"
#include "flight_ap.h"
#include "mapview_int.h"
#include "netgame.h"
#include "scene.h"
#include "../net/net_sync_int.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../sim/blueprint.h"
#include "../sim/goals.h"
#include "../sim/launchsite.h"
#include "../sim/terrain.h"
#include "../ui/ui.h"

static NplStash *s_stash;      // the single player flight while a session runs
static MvPlan *s_plan;         // and the burns planned on its map
static const NetSync *s_sync;  // the session g_game.world belongs to
static int s_hadPlayer;        // that session has joined once
static int s_stepped;          // the scene stepped the world this step
static int s_inForce;          // warp level in force this step
static int s_lost, s_refused, s_dead;  // notices already shown (s_dead: the relay refused us mid-session)
static int s_rideUid;          // craft the IS FLYING NOW notice was shown for
static void plan_stops(const World *w);

#define NODE_EARLY 10.0        // s

// ---- session ----

static int in_flight(void) {
    const Scene *sc = scene_current();
    return sc && strcmp(sc->name, "flight") == 0;
}

static void new_session(const NetSync *s) {
    s_sync = s;
    s_hadPlayer = s_lost = s_refused = s_dead = s_rideUid = 0;
    terrain_set_sites(1);   // the strip of launch sites
    fx_clear();
}

static void restore(void) {
    npl_end(&g_game, s_stash);
    s_stash = NULL;
    s_sync = NULL;
    if (s_plan) g_plan = *s_plan;
    else memset(&g_plan, 0, sizeof g_plan);
    free(s_plan);
    s_plan = NULL;
    launchsite_set_ground(&g_game.world, 0);   // the single player flight's own ground
    fx_clear();
    log_printf("netplay: session over, single player flight back (active=%d t=%.1f)", g_game.flightActive, g_game.world.time);
}

// Start of a session, or another one at once.
static void edges(void) {
    const NetSync *s = netgame_sync();
    if (!s) return;
    if (!g_game.online) {
        s_stash = npl_begin(&g_game);
        if (!s_stash) {
            log_printf("netplay: no memory to keep the single player flight, session stopped");
            netgame_stop();
            return;
        }
        s_plan = malloc(sizeof *s_plan);
        if (s_plan) *s_plan = g_plan;
        memset(&g_plan, 0, sizeof g_plan);
        new_session(s);
        log_printf("netplay: session begins, single player flight put aside");
        return;
    }
    if (g_game.world.net.player) s_hadPlayer = 1;
    if (s != s_sync || (s_hadPlayer && !g_game.world.net.player)) {   // stopped and started within one frame
        npl_fresh(&g_game);
        new_session(s);
        log_printf("netplay: another session begins");
    }
}

void netplay_settle(int fromFlight) {
    if (g_game.online && !netgame_on() && (fromFlight || !in_flight())) restore();
}

void netplay_frame(void) {
    edges();
    netteam_frame();
    undock_pick_frame();
    if (!g_game.online) return;
    if (!netgame_on()) {
        if (!in_flight()) restore();
        else if (!scene_change_pending()) scene_set_by_name("menu", NULL);   // flight_leave brings single player back
        return;
    }
    if (!in_flight()) g_game.flightActive = npl_own_craft(&g_game.world) >= 0;
}

void netplay_leave(void) {
    if (!g_game.online) return;
    log_printf("netplay: LEAVE SESSION");
    netgame_stop();
    scene_set_by_name("menu", NULL);
}

// ---- the world's step ----

double netplay_begin(World *w, float dt) {
    double d;
    if (!g_game.online) return (double)dt;
    s_stepped = 1;
    d = netgame_pre(w, (double)dt);
    plan_stops(w);
    s_inForce = w->warpIndex;
    return d;
}

void netplay_end(World *w) {
    if (g_game.online) netgame_post(w);
}

static void background_step(float dt) {
    World *w = &g_game.world;
    double d = netplay_begin(w, dt);
    world_release_controls(w);
    world_step(w, d);
    netplay_end(w);
    w->nevents = 0;
}

void netplay_after_update(float dt) {
    int done = s_stepped;
    s_stepped = 0;
    if (!g_game.online && !netgame_on()) return;
    edges();   // the lobby may just have started a session
    if (g_game.online && netgame_on() && !done) background_step(dt);
    s_stepped = 0;
}

void netplay_idle(float dt) {
    if (!g_game.online || !netgame_on()) return;
    if (in_flight()) flight_idle_step(dt);
    else background_step(dt);
    s_stepped = 0;
}

// ---- warp ----

static NetSync *sync_online(void) { return g_game.online ? netgame_sync() : NULL; }

void netplay_set_warp(World *w, int level) {
    NetSync *s;
    if (!g_game.online) { w->warpIndex = level; return; }
    s = netgame_sync();
    if (s) netsync_want_warp(s, (uint8_t)(level < 0 ? 0 : level));
}

int netplay_warp_base(const World *w) {
    const NetSync *s = sync_online();
    return s ? s->want : w->warpIndex;
}

int netplay_warp_waiting(void) {
    const NetSync *s = sync_online();
    return s && s->want > g_game.world.warpIndex;
}

void netplay_ap_warp(World *w) {
    int level = w->warpIndex;
    if (!g_game.online) return;
    if (level != netplay_warp_base(w)) netplay_set_warp(w, level);
    w->warpIndex = s_inForce;   // what the session allows, not what the autopilot would like
    if (netgame_engines_locked() && flight_active_ok()) {
        Craft *c = &w->crafts[w->active];
        c->throttle = 0.0f;
        c->rcsX = c->rcsY = 0.0f;
    }
}

// Warp must end at TIME WARP HERE's point and a little before a planned burn (the order takes a moment).
static void plan_stops(const World *w) {
    NetSync *s = sync_online();
    const MvNode *n = &g_plan.n[0];
    double t = mv_warp_time(), b;
    if (!s) return;
    if (g_plan.count > 0 && !n->bad && n->serial == w->serial && isfinite(n->burnTime)) {
        b = n->t - 0.5 * n->burnTime - NODE_EARLY;
        if (b > w->time && b < t) t = b;
    }
    netsync_stop_at(s, t);
}

int netplay_hold(World *w, Craft *c, float before) {
    if (!g_game.online || !netgame_engines_locked()) return 0;
    if (c->throttle > before) {
        netplay_set_warp(w, 0);
        flight_msg("WAIT: WARP IS STOPPING", UI_ACCENT);
    }
    c->throttle = 0.0f;
    c->rcsX = c->rcsY = 0.0f;
    return 1;
}

// ---- crafts ----

static Craft s_c;   // too big for the stack

static int spawn_on_pad(void) {
    if (!npl_on_site(netgame_joined(), netgame_berth())) return 0;   // no launch site yet = nowhere to put it
    blueprint_spawn(&g_game.blueprint, &s_c, g_game.world.time, 0, netgame_berth());
    return 1;
}

int netplay_pad(char *msg, int n) {
    int r;
    if (!spawn_on_pad()) return NPL_PAD_FREE;   // the launch itself says NOT CONNECTED
    r = npl_pad_state(&g_game.world, &s_c);
    if (r == NPL_PAD_TAKEN) snprintf(msg, (size_t)n, "PAD BLOCKED BY %s", netplay_name(npl_pad_taker(&g_game.world, &s_c)));
    if (r == NPL_PAD_MINE) snprintf(msg, (size_t)n, "YOUR CRAFT IS ON THE PAD");
    return r;
}

int netplay_launch(char *msg, int n) {
    World *w = &g_game.world;
    int idx;
    if (!spawn_on_pad()) {
        snprintf(msg, (size_t)n, netgame_joined() ? "NO LAUNCH SITE" : "NOT CONNECTED YET");
        return -1;
    }
    if (npl_pad_state(w, &s_c) == NPL_PAD_TAKEN) idx = -2;
    else {
        npl_pad_clear(w, &s_c);   // mine: the builder has asked
        idx = netsync_launch(netgame_sync(), &s_c);
    }
    if (idx < 0) {
        if (idx == -2) snprintf(msg, (size_t)n, "PAD BLOCKED BY %s", netplay_name(npl_pad_taker(w, &s_c)));
        else snprintf(msg, (size_t)n, "TOO MANY CRAFTS: %d", w->net.cap);
        log_printf("netplay: launch refused: %s", msg);
        return -1;
    }
    g_game.flightActive = 1;
    g_game.launched = g_game.blueprint;
    log_printf("netplay: launch '%s' berth=%d slot=%d parts=%d", g_game.bpName, netgame_berth(), idx, s_c.nparts);
    return 0;
}

int netplay_fly(World *w, int idx) {
    char b[40];
    if (!g_game.online) { world_set_active(w, idx); return 1; }
    if (idx < 0 || idx >= WORLD_MAX_CRAFTS || !w->crafts[idx].alive) return 0;
    if (w->crafts[idx].remote) {
        snprintf(b, sizeof b, "THAT IS THE CRAFT OF %s", netplay_name(w->crafts[idx].remote));
        flight_msg(b, UI_BAD);
        return 0;
    }
    return netgame_sync() && netsync_fly(netgame_sync(), idx);
}

int netplay_take_own(void) {
    NetSync *s = sync_online();
    int i = s ? npl_own_craft(&g_game.world) : -1;
    return i >= 0 && netsync_fly(s, i);
}

int netplay_riding(void) {
    NetSync *s = sync_online();
    if (!s || flight_active_ok()) return -1;
    return netsync_riding(s);
}

int netplay_locked(void) {
    if (!g_game.online || !netgame_engines_locked()) return 0;
    flight_msg("WAIT: WARP IS STOPPING", UI_ACCENT);
    return 1;
}

// ---- words ----

int netplay_refuse(void) {
    if (!g_game.online) return 0;
    flight_msg("NOT IN MULTIPLAYER", UI_BAD);
    return 1;
}

const char *netplay_name(int player) {
    static char b[NET_NAME_LEN];
    const char *s = netgame_name(player);
    int i;
    if (!s[0]) return "ANOTHER PLAYER";
    for (i = 0; s[i] && i < (int)sizeof b - 1; i++) b[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    b[i] = 0;
    return b;
}

void netplay_notices(void) {
    World *w = &g_game.world;
    NetStatus st;
    if (!g_game.online) return;
    netgame_status(&st);
    if (w->net.player && npl_link(st.state) == NPL_LINK_REFUSED && !s_dead) {
        // the relay answered a re-join with a refusal (another version after a restart, full, another code):
        // the session never retries after that, so "TRYING" would be a lie
        const char *why = netgame_problem();
        s_dead = s_lost = 1;
        flight_msg(why && why[0] ? why : "REFUSED BY THE GAME", UI_BAD);
        log_printf("netplay: refused mid-session: %s", why ? why : "");
    } else if (w->net.player && npl_link(st.state) == NPL_LINK_LOST && !s_lost) {
        s_lost = 1;
        flight_msg("CONNECTION LOST - TRYING", UI_BAD);
        log_printf("netplay: connection lost");
    } else if (s_lost && netgame_joined()) {
        s_lost = 0;
        flight_msg("CONNECTED AGAIN", UI_GOOD);
        log_printf("netplay: connected again");
    }
    if (w->net.notice == NETN_BOARD) flight_msg("THAT SHIP IS ANOTHER PLAYER'S", UI_BAD);
    w->net.notice = NETN_NONE;
    if (w->net.refused > s_refused) flight_msg("NO ROOM FOR ANOTHER CRAFT", UI_BAD);
    s_refused = w->net.refused;
}

int netplay_not_mine(const World *w, const WorldEvent *e) {
    if (!g_game.online) return 0;
    if (e->craft < 0) return w->active < 0;   // "no craft" must not pass for the active one
    return e->craft < WORLD_MAX_CRAFTS && w->crafts[e->craft].alive && w->crafts[e->craft].remote;
}

int netplay_no_crash(World *w) {
    int i = netplay_riding();
    char b[40];
    if (!g_game.online) return 0;
    if (i < 0) {
        s_rideUid = 0;
        return !netgame_joined() && !(w->active >= 0 && w->crafts[w->active].destroyedFlag);
    }
    g_fl.prevValid = 0;
    if (s_rideUid == w->crafts[i].uid) return 1;
    s_rideUid = w->crafts[i].uid;
    if (goals_ride_docked(w, i, netgame_sync()->player)) flight_msg("GOAL: DOCK", UI_GOOD);
    flight_ap_stop(0);
    g_fl.camUid = 0;
    g_fl.activeUid = 0;   // the camera is fitted again when I fly again
    flight_view_fit_zoom();
    snprintf(b, sizeof b, "%s IS FLYING NOW", netplay_name(w->crafts[i].remote));
    flight_msg(b, UI_ACCENT);
    log_printf("netplay: riding craft %d uid %d", i, s_rideUid);
    return 1;
}
