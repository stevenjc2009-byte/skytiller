// netlobby.c - "netlobby": MULTIPLAYER. Pages: HOME (join server / local play), SERVER (address, name,
// code, connect), LIST (saved servers, netlobby_servers.c), LOCAL (name, host, find), FIND (found games), LOBBY (the session: all players).
// Drawing is in netlobby_draw.c. Touch and D-pad work like settings_scene.c / saves.c.
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "../platform/autotest.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/net_soc.h"
#include "../platform/net_uds.h"
#include "../platform/timing.h"
#include "../ui/ui.h"
#include "game/netgame_int.h"
#include "game/input_act.h"
#include "game/netlobby_int.h"
#include "net/ngwords.h"
#include "netteam.h"
#include "scene.h"
#include "../core/uiopt.h"

Lb g_lb;

float lb_home_y(int i) { return 44.0f + (float)i * 54.0f; }
float lb_form_y(int i) { return i < 3 ? 36.0f + (float)i * 38.0f : i == 3 ? 152.0f : LB_BACK_Y; }
float lb_local_y(int i) { return i == 0 ? 36.0f : i == 1 ? 78.0f : i == 2 ? 128.0f : LB_BACK_Y; }
float lb_game_y(int i) { return LB_ROW_Y0 + (float)i * (LB_ROW_H + LB_ROW_GAP); }

void lb_fit(char *out, size_t cap, const char *s, int maxChars) {
    size_t n = strlen(s);
    if (cap == 0) return;
    if ((int)n <= maxChars) { snprintf(out, cap, "%s", s); return; }
    snprintf(out, cap, "%.*s..", maxChars - 2 > 0 ? maxChars - 2 : 0, s);
}

void lb_go(int page) {
    g_lb.page = page;
    g_lb.sel = 0;
    g_lb.confirm = 0;
    g_lb.msg[0] = 0;
}

// The 3DS keyboard blocks the main thread (no wireless pump meanwhile). It is only used on pages where
// no session runs. Scripts never open it: they use `cmd net_set`.
int lb_edit(char *buf, size_t cap, const char *hint, int maxLen, int allowEmpty, int (*clean)(char *, size_t)) {
    SwkbdState kb;
    char tmp[64];
    AutotestInput ai;
    int done = 0;
    if (autotest_get_input(&ai)) { log_printf("netlobby: keyboard skipped (script running)"); return 0; }
    snprintf(tmp, sizeof tmp, "%s", buf);
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, maxLen);
    swkbdSetInitialText(&kb, buf);
    swkbdSetHintText(&kb, hint);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "CANCEL", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "OK", true);
    swkbdSetValidation(&kb, allowEmpty ? SWKBD_ANYTHING : SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (swkbdInputText(&kb, tmp, sizeof tmp) == SWKBD_BUTTON_RIGHT) {
        clean(tmp, sizeof tmp);
        if (ia_text_keep(tmp, allowEmpty)) {   // nothing printable left of a name: same as CANCEL
            snprintf(buf, cap, "%.*s", (int)cap - 1, tmp);
            done = 1;
        }
    }
    timing_reset_window();      // the keyboard took seconds: no catch-up steps
    timing_skip_interval();
    ui_drop_touch();
    return done;
}

static void edit_name(void) {
    NgCfg *c = netgame_cfg();
    if (lb_edit(c->name, sizeof c->name, "YOUR NAME", NET_NAME_LEN - 1, 0, ngcfg_clean_name)) netgame_cfg_save();
}

static void do_connect(void) {
    NgCfg *c = netgame_cfg();
    if (!ngcfg_addr_ok(c->addr)) { snprintf(g_lb.msg, sizeof g_lb.msg, "TYPE THE SERVER ADDRESS FIRST"); return; }
    netgame_cfg_save();
    if (netgame_start_server(c->addr, c->name, c->code) < 0) snprintf(g_lb.msg, sizeof g_lb.msg, "%s", netgame_problem());
    else lb_go(LB_LOBBY);
}

static void do_host(void) {
    NgCfg *c = netgame_cfg();
    if (netuds_state() == NETUDS_SCANNING) { snprintf(g_lb.msg, sizeof g_lb.msg, "STILL SEARCHING - TRY AGAIN"); return; }
    netgame_cfg_save();
    if (netgame_start_host(c->name) < 0) snprintf(g_lb.msg, sizeof g_lb.msg, "%s", netgame_problem());
    else lb_go(LB_LOBBY);
}

static void do_scan(void) {
    if (netsoc_active()) netsoc_close();        // one radio
    g_lb.off = 0;
    g_lb.sel = 0;
    g_lb.msg[0] = 0;
    g_lb.scanFailed = 0;
    if (netuds_scan() < 0) {
        g_lb.scanFailed = 1;
        g_lb.scanning = 0;
        snprintf(g_lb.scanErr, sizeof g_lb.scanErr, "%s", netuds_error()[0] ? netuds_error() : "SCAN DID NOT START");
    } else {
        g_lb.scanning = 1;
    }
}

static void do_join_game(int i) {
    NgCfg *c = netgame_cfg();
    NetUdsGame g;
    if (netuds_scan_get(i, &g) < 0) return;
    if (!g.compatible) { snprintf(g_lb.msg, sizeof g_lb.msg, "%s", ng_version_words(g.version, 1)); return; }
    if (g.nodes >= g.maxNodes) { snprintf(g_lb.msg, sizeof g_lb.msg, "THE GAME IS FULL"); return; }
    if (netgame_start_guest(i, c->name) < 0) snprintf(g_lb.msg, sizeof g_lb.msg, "%s", netgame_problem());
    else lb_go(LB_LOBBY);
}

// Stop the session and go back to the page it was started from.
static void do_leave(void) {
    int was = netgame_mode();
    netgame_stop();
    lb_go(was == NG_SERVER ? LB_SERVER : was == NG_OFF ? LB_HOME : LB_LOCAL);
}

static void nl_enter(void *arg) {
    (void)arg;
    memset(&g_lb, 0, sizeof g_lb);
    netgame_cfg();
    g_lb.page = netgame_on() ? LB_LOBBY : LB_HOME;
}

static void nl_leave(void) {
    if (!netgame_on() && netuds_active()) netuds_close();   // scanning left the radio on: give it back
}

static void step(int n, int dir) { g_lb.sel = (g_lb.sel + dir + n) % n; }

static void update_home(void) {
    if (input_repeat(KEY_DUP, 20, 8)) step(3, -1);
    if (input_repeat(KEY_DDOWN, 20, 8)) step(3, 1);
    for (int i = 0; i < 3; i++)
        if (ui_tap(LB_X, lb_home_y(i), LB_W, 44)) { g_lb.sel = i; goto act; }
    if (input_pressed(KEY_A)) goto act;
    if (input_pressed(KEY_B)) scene_set_by_name("menu", NULL);
    return;
act:
    if (g_lb.sel == 0) lb_go(LB_SERVER);
    else if (g_lb.sel == 1) lb_go(LB_LOCAL);
    else scene_set_by_name("menu", NULL);
}

static void update_server(void) {
    int act = -1;
    if (input_repeat(KEY_DUP, 20, 8)) step(6, -1);
    if (input_repeat(KEY_DDOWN, 20, 8)) step(6, 1);
    for (int i = 0; i < 5; i++)
        if (ui_tap(uiopt_mx(LB_X, i == 4 ? LB_BACK_W : LB_W), lb_form_y(i), i == 4 ? LB_BACK_W : LB_W,
                   i == 3 || i == 4 ? LB_BACK_H : 34.0f)) act = i;
    if (ui_tap(uiopt_mx(LB_X + LB_LIST_DX, LB_LIST_W), LB_BACK_Y, LB_LIST_W, LB_BACK_H)) act = 5;
    if (act >= 0) g_lb.sel = act;
    else if (input_pressed(KEY_A)) act = g_lb.sel;
    if (input_pressed(KEY_B)) act = 4;
    if (act == 0) lb_edit_addr();
    else if (act == 1) edit_name();
    else if (act == 2) lb_edit_code();
    else if (act == 3) do_connect();
    else if (act == 4) lb_go(LB_HOME);
    else if (act == 5) lb_go(LB_LIST);
}

static void update_local(void) {
    int act = -1;
    if (input_repeat(KEY_DUP, 20, 8)) step(4, -1);
    if (input_repeat(KEY_DDOWN, 20, 8)) step(4, 1);
    for (int i = 0; i < 4; i++)
        if (ui_tap(uiopt_mx(LB_X, i == 3 ? 120.0f : LB_W), lb_local_y(i), i == 3 ? 120.0f : LB_W,
                   i == 0 ? 34.0f : i == 3 ? LB_BACK_H : 44.0f)) act = i;
    if (act >= 0) g_lb.sel = act;
    else if (input_pressed(KEY_A)) act = g_lb.sel;
    if (input_pressed(KEY_B)) act = 3;
    if (act == 0) edit_name();
    else if (act == 1) do_host();
    else if (act == 2) { lb_go(LB_FIND); do_scan(); }
    else if (act == 3) lb_go(LB_HOME);
}

static void update_find(void) {
    int n = netuds_scan_count();
    if (g_lb.scanning && netuds_state() != NETUDS_SCANNING) {   // netuds_state() also drives the scan
        g_lb.scanning = 0;
        if (netuds_rc(NETUDS_RC_SCAN) != 0) {
            g_lb.scanFailed = 1;
            snprintf(g_lb.scanErr, sizeof g_lb.scanErr, "%s", netuds_error());
        }
        n = netuds_scan_count();
    }
    if (g_lb.scanning) n = 0;
    if (n > 0) {
        if (input_repeat(KEY_DUP, 20, 8)) g_lb.sel = (g_lb.sel + n - 1) % n;
        if (input_repeat(KEY_DDOWN, 20, 8)) g_lb.sel = (g_lb.sel + 1) % n;
        if (g_lb.sel < g_lb.off) g_lb.off = g_lb.sel;
        if (g_lb.sel >= g_lb.off + LB_ROWS) g_lb.off = g_lb.sel - LB_ROWS + 1;
        for (int i = 0; i < LB_ROWS && g_lb.off + i < n; i++)
            if (ui_tap(LB_X, lb_game_y(i), LB_W, LB_ROW_H)) { g_lb.sel = g_lb.off + i; do_join_game(g_lb.sel); return; }
        if (input_pressed(KEY_A)) { do_join_game(g_lb.sel); return; }
    }
    if ((input_pressed(KEY_X | KEY_Y) || ui_tap(uiopt_mx(LB_X, 140), LB_BACK_Y, 140, LB_BACK_H)) && !g_lb.scanning) do_scan();
    if (input_pressed(KEY_B) || ui_tap(uiopt_mx(LB_X + 152, 140), LB_BACK_Y, 140, LB_BACK_H)) lb_go(LB_LOCAL);
}

static void update_lobby(void) {
    int joined = netgame_joined();
    if (!netgame_on()) { lb_go(LB_HOME); return; }
    if (g_lb.confirm) {
        if (input_pressed(KEY_A) || ui_tap(30, 140, 120, 40)) do_leave();
        else if (input_pressed(KEY_B) || ui_tap(170, 140, 120, 40)) g_lb.confirm = 0;
        return;
    }
    if (joined && netteam_page()) {
        if (input_pressed(KEY_B)) netteam_show(NTM_CLOSED);
        else netteam_update();
        return;
    }
    if (!joined) {          // connecting, or a problem: only CANCEL
        if (input_pressed(KEY_A | KEY_B) || ui_tap(LB_X, LB_BACK_Y, LB_W, LB_BACK_H)) do_leave();
        return;
    }
    // left / right follow TEAM and LEAVE, which swap sides in the left-handed layout
    if (input_repeat(KEY_DUP, 20, 8) || input_repeat(uiopt_left() ? KEY_DRIGHT : KEY_DLEFT, 20, 8)) step(3, -1);
    if (input_repeat(KEY_DDOWN, 20, 8) || input_repeat(uiopt_left() ? KEY_DLEFT : KEY_DRIGHT, 20, 8)) step(3, 1);
    if (ui_tap(LB_X, 150, LB_W, 38)) { g_lb.sel = 0; scene_set_by_name("builder", NULL); return; }
    if (ui_tap(uiopt_mx(LB_X, 140), LB_BACK_Y, 140, LB_BACK_H)) { g_lb.sel = 1; netteam_show(NTM_MAIN); return; }
    if (ui_tap(uiopt_mx(LB_X + 152, 140), LB_BACK_Y, 140, LB_BACK_H)) { g_lb.confirm = 1; return; }
    if (input_pressed(KEY_A)) {
        if (g_lb.sel == 0) scene_set_by_name("builder", NULL);
        else if (g_lb.sel == 1) netteam_show(NTM_MAIN);
        else g_lb.confirm = 1;
    }
    if (input_pressed(KEY_B)) g_lb.confirm = 1;
}

static void nl_update(float dt) {
    g_lb.t += dt;
    ui_update();
    switch (g_lb.page) {
    case LB_HOME: update_home(); break;
    case LB_SERVER: update_server(); break;
    case LB_LOCAL: update_local(); break;
    case LB_FIND: update_find(); break;
    case LB_LIST: lb_servers_update(); break;
    default: update_lobby(); break;
    }
}

const Scene scene_netlobby = {
    .name = "netlobby",
    .enter = nl_enter,
    .leave = nl_leave,
    .update = nl_update,
    .draw_top = netlobby_draw_top,
    .draw_bottom = netlobby_draw_bottom,
};
