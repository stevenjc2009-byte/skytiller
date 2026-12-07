// netteam.c - multiplayer TEAM: messages, races, WARP TOGETHER and HAND OVER (netteam.h).
#include <stdio.h>
#include <string.h>
#include "netteam_int.h"
#include "netteam_geom.h"
#include "netteam_type.h"
#include "builder.h"
#include "flight.h"
#include "flight_fmt.h"
#include "hud_layout.h"
#include "netgame.h"
#include "nethud.h"
#include "netplay.h"
#include "scene.h"
#include "../core/uiopt.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../ui/ui.h"

#define LINE_S 5.0

NtTeam g_nt;

static int at_scene(const char *name) {
    const Scene *sc = scene_current();
    return sc && sc->name && strcmp(sc->name, name) == 0;
}

void nt_names(const char *names[NET_PLAYERS + 1]) {   // netplay_name has one buffer: keep copies
    static char nm[NET_PLAYERS + 1][24];
    int p;
    for (p = 0; p <= NET_PLAYERS; p++) {
        snprintf(nm[p], sizeof nm[p], "%s", p ? netplay_name(p) : "");
        names[p] = nm[p];
    }
}

void netteam_tell(const char *text, uint32_t col) {
    snprintf(g_nt.line, sizeof g_nt.line, "%s", text);
    g_nt.lineCol = col;
    g_nt.lineUntil = timing_seconds() + LINE_S;
    if (at_scene("flight")) flight_msg(text, col);
    else if (at_scene("builder") && !g_nt.page) bld_toast(text, 0);
    log_printf("netteam: %s", text);
}

const char *netteam_line(uint32_t *col) {
    *col = g_nt.lineCol;
    return timing_seconds() < g_nt.lineUntil ? g_nt.line : "";
}

int netteam_page(void) { return g_nt.page; }

void netteam_show(int page) {
    if (page && !netgame_joined()) return;
    g_nt.page = page;
    ui_drop_touch();
}

static void race_news(NetSync *s, int me) {
    const NetRace *q = netsync_race(s);
    const char *names[NET_PLAYERS + 1];
    char b[40];
    int who, go;
    const World *w = &g_game.world;
    if (ng_session_is_new(&g_nt.raceOf, netgame_serial())) {   // a session just joined: what it already had is no news
        g_nt.race = *q;
        g_nt.wentStart = q->start;
        return;
    }
    nt_names(names);
    if (ng_race_news(&g_nt.race, q, me, names, b, sizeof b, &who)) netteam_tell(b, who ? nethud_color(who) : UI_ACCENT);
    go = q->state == NET_RACE_RUN && g_nt.wentStart != q->start && w->time >= q->start;
    if (go) {
        g_nt.wentStart = q->start;
        if (!q->late) netteam_tell("GO", UI_GOOD);      // found running on joining: nothing to start
    }
    g_nt.race = *q;
}

void netteam_frame(void) {
    NetSync *s = netgame_sync();
    const Scene *sc = scene_current();
    NetStatus st;
    const char *names[NET_PLAYERS + 1];
    char b[40];
    int from, what;
    if (g_nt.page && (!s || sc != g_nt.scene)) g_nt.page = NTM_CLOSED;
    g_nt.scene = sc;
    if (!s) {
        g_nt.raceOf = 0;
        g_nt.lineUntil = 0.0;
        g_nt.askShown = ng_ask_frame(&g_nt.ask, 0, 0, 0);   // no session: no WARP TOGETHER question left over
        return;
    }
    if (!netgame_joined()) {
        g_nt.askShown = ng_ask_frame(&g_nt.ask, 0, 0, 0);   // link lost / syncing: the question is not about now
        return;
    }
    netgame_status(&st);
    race_news(s, st.player);
    if (g_game.world.dbgCheat && ng_race_cheats(g_game.world.dbgCheat, netsync_race(s), st.player) == 0) {
        g_game.world.dbgCheat = 0;      // FUEL / HEAT switched on before the race end with my race starting
        netteam_tell("CHEATS OFF FOR THE RACE", UI_BAD);
    }
    while (netsync_said(s, &from, &what)) {
        snprintf(b, sizeof b, "%s: %s", netplay_name(from), ng_say_words(what));
        netteam_tell(b, nethud_color(from));
    }
    nt_names(names);
    while (ntt_news(s, names, b, sizeof b, &from)) netteam_tell(b, nethud_color(from));   // typed messages (cleaned)
    if (netsync_hand_failed(s)) netteam_tell("COULD NOT HAND OVER - YOU STILL FLY", UI_BAD);
    from = 0;
    what = at_scene("flight") && flight_active_ok() && netplay_riding() < 0 ? netsync_warp_asked(s, &from) : 0;
    g_nt.askShown = ng_ask_frame(&g_nt.ask, 1, what, from);
}

// ---- actions ----

void nt_say(int what) {
    NetSync *s = netgame_sync();
    char b[40];
    if (!s || !netsync_say(s, what)) return;         // resting: the button shows it
    g_nt.sayRest = timing_seconds() + NT_SAY_REST_S;
    snprintf(b, sizeof b, "SENT: %s", ng_say_words(what));
    netteam_show(NTM_CLOSED);
    netteam_tell(b, UI_DIM);
}

int nt_say_ready(void) { return timing_seconds() >= g_nt.sayRest; }

void nt_hand_over(void) {
    static const char *const k_words[] = { "", "STOP THE WARP FIRST", "NOBODY RIDES WITH YOU", "TRY AGAIN IN A MOMENT" };
    NetSync *s = netgame_sync();
    char b[40];
    int p, rc;
    if (!s) return;
    p = netsync_passenger(s);
    rc = netsync_hand_over(s);
    log_printf("netteam: hand over to %d rc=%d", p, rc);
    if (rc != NS_HAND_OK) { netteam_tell(k_words[rc >= 0 && rc <= NS_HAND_WAIT ? rc : NS_HAND_WAIT], UI_BAD); return; }
    snprintf(b, sizeof b, "HANDING OVER TO %s", netplay_name(p));
    netteam_show(NTM_CLOSED);
    netteam_tell(b, UI_ACCENT);
}

void nt_race(int op, int kind) {
    NetSync *s = netgame_sync();
    if (s && !netsync_race_op(s, op, kind)) netteam_tell("NO CONNECTION", UI_BAD);
}

// ---- WARP TOGETHER ----

int netteam_asked(int *player) {
    if (player) *player = g_nt.ask.player;
    return g_nt.askShown ? g_nt.ask.level : 0;
}

int nt_warp_level(void) { return g_nt.ask.level; }

void netteam_warp(void) {
    World *w = &g_game.world;
    int level = g_nt.ask.level, got;
    const char *why;
    if (!level || !flight_active_ok()) return;
    why = flight_warp_refusal(w, level);
    if (why) { netteam_tell(why, UI_BAD); return; }
    got = world_clamp_warp(w, level);
    netplay_set_warp(w, got);
    log_printf("netteam: warp together %d of %d", got, level);
    ng_ask_hide(&g_nt.ask);             // said yes (or as far as this craft can)
    g_nt.askShown = 0;
}

void netteam_ask_label(char *out, int n) {
    char b[24];
    ffmt_warp(b, (int)sizeof b, g_nt.ask.level);
    snprintf(out, (size_t)n, "WARP TOGETHER %s", g_nt.ask.level > 0 ? b + 5 : "");   // "50x" without "WARP "
}

#define NO_W 52.0f

// The ask covers the gauges: YES (wide) and NO, which sits on the outer side for either hand.
static float yes_x(float x) { return uiopt_left() ? x + NO_W + 4.0f : x; }
static float no_x(float x, float w) { return uiopt_left() ? x : x + w - NO_W; }

int netteam_ask_update(float x, float y, float w, float h) {
    if (!g_nt.askShown) return 0;
    if (ui_tap(yes_x(x), y, w - NO_W - 4.0f, h)) netteam_warp();
    else if (ui_tap(no_x(x, w), y, NO_W, h)) {
        ng_ask_hide(&g_nt.ask);
        g_nt.askShown = 0;
    }
    return 1;
}

int netteam_ask_draw(float x, float y, float w, float h) {
    char b[40], c[40];
    float mid = yes_x(x) + (w - NO_W - 4.0f) * 0.5f;
    if (!g_nt.askShown) return 0;
    netteam_ask_label(b, sizeof b);
    snprintf(c, sizeof c, "%s ASKS - TAP FOR YES", netplay_name(g_nt.ask.player));
    ui_button(yes_x(x), y, w - NO_W - 4.0f, h, -1, NULL, UI_ON);
    {   // the big label is 12 px a letter: WARP TOGETHER 1000x and up is wider than the YES button, so those go small
        int big = ntg_ask_big((int)strlen(b), w - NO_W - 4.0f);
        font_draw(mid, y + (big ? 5.0f : 10.0f), 1.0f, UI_ACCENT, FONT_CENTER | (big ? FONT_BIG : 0), b);
    }
    font_draw(mid, y + 27.0f, 1.0f, nethud_color(g_nt.ask.player), FONT_CENTER, c);
    ui_button(no_x(x, w), y, NO_W, h, -1, "NO", 0);
    return 1;
}

// ---- race panel ----

static int race_rows(char a[NG_RACE_ROW], char b[NG_RACE_ROW]) {
    const char *names[NET_PLAYERS + 1];
    NetStatus st;
    NetSync *s = netgame_sync();
    if (!s || !netgame_joined()) return 0;
    netgame_status(&st);
    nt_names(names);
    return ng_race_rows(netsync_race(s), st.player, g_game.world.time, names, a, b);
}

int netteam_race_h(void) {
    char a[NG_RACE_ROW], b[NG_RACE_ROW];
    return race_rows(a, b) ? HUD_RACE_H : 0;
}

void netteam_draw_race(void) {
    char a[NG_RACE_ROW], b[NG_RACE_ROW];
    if (!race_rows(a, b)) return;
    ui_panel((float)HUD_RACE_X, (float)HUD_RACE_Y, (float)HUD_RACE_W, (float)HUD_RACE_H);
    font_draw((float)(HUD_RACE_X + HUD_PAD), (float)HUD_RACE_Y + 4.0f, 1.0f, UI_TEXT, FONT_LEFT, a);
    font_draw((float)(HUD_RACE_X + HUD_PAD), (float)(HUD_RACE_Y + HUD_ROW) + 4.0f, 1.0f, UI_ACCENT, FONT_LEFT, b);
}
