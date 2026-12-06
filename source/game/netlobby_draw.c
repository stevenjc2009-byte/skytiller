// netlobby_draw.c - both screens of the multiplayer lobby (netlobby.c has the logic).
// Text is capitals only (the font). Small font cell 6 px, big 12 px: every line is checked to fit
// 400 px (top) / 320 px (bottom).
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/net_uds.h"
#include "../ui/ui.h"
#include "game/netgame_int.h"
#include "game/netlobby_int.h"
#include "menu_common.h"
#include "nethud.h"
#include "netteam.h"
#include "net/ngwords.h"
#include "../core/uiopt.h"

static const char *s_titles[] = { "MULTIPLAYER", "JOIN SERVER", "LOCAL PLAY", "FIND A GAME", "MULTIPLAYER", "SAVED SERVERS" };

// ---- small helpers ----
static void dots(char *out, size_t cap, const char *base) {
    int n = (int)(g_lb.t * 2.5f) % 4;
    snprintf(out, cap, "%s%.*s", base, n, "...");
}

// One line of at most `max` cells, then the rest on the next line.
static void wrap2(float x, float y, uint32_t col, int flags, const char *s, int max) {
    char a[64], b[64];
    size_t n = strlen(s);
    if ((int)n <= max) { font_draw(x, y, 1.0f, col, flags, s); return; }
    int cut = max;
    while (cut > 0 && s[cut] != ' ') cut--;
    if (cut == 0) cut = max;
    snprintf(a, sizeof a, "%.*s", cut, s);
    snprintf(b, sizeof b, "%.*s", max, s + cut + (s[cut] == ' '));
    font_draw(x, y, 1.0f, col, flags, a);
    font_draw(x, y + 11, 1.0f, col, flags, b);
}

// A form row: small label above, the value below (big when it fits, else small).
static void form_row(float y, int sel, const char *label, const char *value, const char *empty) {
    char t[64];
    float x = LB_X + 10;
    ui_button(LB_X, y, LB_W, 34, -1, NULL, sel ? UI_ON : 0);
    font_draw(x, y + 4, 1.0f, sel ? UI_ACCENT : UI_DIM, 0, label);
    if (!value[0]) { font_draw(x, y + 17, 1.0f, UI_DIM, 0, empty); return; }
    if (strlen(value) <= 22) font_draw(x, y + 15, 1.0f, sel ? UI_ACCENT : UI_TEXT, FONT_BIG, value);
    else { lb_fit(t, sizeof t, value, 45); font_draw(x, y + 18, 1.0f, sel ? UI_ACCENT : UI_TEXT, 0, t); }
}

static void big_button(float y, float h, int sel, const char *label, int icon) {
    uint32_t col = sel ? UI_ACCENT : UI_TEXT;
    ui_button(LB_X, y, LB_W, h, -1, NULL, sel ? UI_ON : 0);
    if (icon >= 0) draw_sprite(SHEET_UI, icon, LB_X + 28, y + h * 0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f, col, false);
    font_draw(LB_X + (icon >= 0 ? 56 : 12), y + h * 0.5f, 1.0f, col, FONT_VCENTER | FONT_BIG, label);
}

static void back_button(float x, float w, int sel, const char *label) {
    x = uiopt_mx(x, w);
    ui_button(x, LB_BACK_Y, w, LB_BACK_H, -1, NULL, sel ? UI_ON : 0);
    if (w < 200) {
        draw_sprite(SHEET_UI, SPR_UI_BACK, x + 26, LB_BACK_Y + 17, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f, UI_TEXT, false);
        font_draw(x + 50, LB_BACK_Y + 17, 1.0f, UI_TEXT, FONT_VCENTER | FONT_BIG, label);
    } else {
        font_draw(x + w * 0.5f, LB_BACK_Y + 17, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, label);
    }
}

// ---- top screen ----
static void top_panel_lines(const char *a, const char *b, const char *c) {
    ui_panel(50, 80, 300, 64);
    font_draw(200, 91, 1.0f, UI_ACCENT, FONT_CENTER, a);
    font_draw(200, 108, 1.0f, UI_TEXT, FONT_CENTER, b);
    font_draw(200, 122, 1.0f, UI_TEXT, FONT_CENTER, c);
}

static void top_players(void) {
    NetStatus st;
    char line[48], nm[NET_NAME_LEN + 8];
    int i;
    if (!netgame_joined()) {
        const char *prob = netgame_problem();
        ui_panel(50, 80, 300, 64);
        if (prob[0]) {
            font_draw(200, 92, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "PROBLEM");
            wrap2(200, 116, UI_TEXT, FONT_CENTER, prob, 46);
        } else {
            dots(line, sizeof line, netgame_mode() == NG_HOST ? "STARTING" : "CONNECTING");
            font_draw(200, 104, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, line);
        }
        return;
    }
    netgame_status(&st);
    for (i = 1; i <= NET_PLAYERS; i++) {
        float y = 56.0f + 37.0f * (float)(i - 1);
        int me = i == st.player;
        ui_panel(30, y, 340, 35);
        if (!st.who[i].connected) {
            font_draw(46, y + 15, 1.0f, UI_DIM, 0, "FREE PLACE");
            continue;
        }
        snprintf(nm, sizeof nm, "%s", st.who[i].name);
        font_draw(46, y + 4, 1.0f, nethud_color(i), FONT_BIG, nm);
        font_draw(354, y + 7, 1.0f, me ? UI_ACCENT : UI_GOOD, FONT_RIGHT, me ? "YOU" : "CONNECTED");
        snprintf(line, sizeof line, "PAD %d - %s", st.who[i].pad + 1, ng_scene_words(st.who[i].scene));
        font_draw(46, y + 24, 1.0f, UI_TEXT, 0, line);
        if (me) {
            if (st.rttMs) snprintf(line, sizeof line, "ROUND TRIP %u MS", (unsigned)st.rttMs);
            else snprintf(line, sizeof line, "ROUND TRIP - MS");
            font_draw(354, y + 24, 1.0f, UI_DIM, FONT_RIGHT, line);
        }
    }
}

void netlobby_draw_top(void) {
    NgCfg *c = netgame_cfg();
    char a[64], b[64];
    menu_top_stars(g_lb.t);
    font_draw(TOP_W / 2, 30, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, s_titles[g_lb.page]);
    menu_rule(TOP_W / 2, 52, 100, RGB(170, 205, 255));
    switch (g_lb.page) {
    case LB_HOME:
        top_panel_lines("UP TO FOUR PLAYERS, ONE SOLAR SYSTEM", "JOIN SERVER: PLAY OVER THE INTERNET", "LOCAL PLAY: 3DS CLOSE TOGETHER");
        break;
    case LB_SERVER:
        ui_panel(30, 70, 340, 84);
        lb_fit(a, sizeof a, c->addr, 44);
        font_draw(46, 80, 1.0f, UI_DIM, 0, "ADDRESS");
        font_draw(46, 91, 1.0f, c->addr[0] ? UI_TEXT : UI_DIM, 0, c->addr[0] ? a : "NOT TYPED YET");
        font_draw(46, 108, 1.0f, UI_DIM, 0, "NAME");
        font_draw(46, 119, 1.0f, UI_TEXT, 0, c->name);
        font_draw(200, 108, 1.0f, UI_DIM, 0, "JOIN CODE");
        font_draw(200, 119, 1.0f, c->code[0] ? UI_TEXT : UI_DIM, 0, c->code[0] ? c->code : "NONE");
        if (g_lb.msg[0]) font_draw(200, 138, 1.0f, UI_BAD, FONT_CENTER, g_lb.msg);
        else font_draw(200, 138, 1.0f, UI_DIM, FONT_CENTER, "ASK THE SERVER OWNER FOR THE CODE");
        break;
    case LB_LIST:
        lb_servers_draw_top();
        break;
    case LB_LOCAL:
        top_panel_lines("ONE PLAYER HOSTS, UP TO THREE FIND", "THE GAME. KEEP THE 3DS CLOSE TOGETHER.", "WI-FI IS OFF WHILE YOU PLAY LOCALLY.");
        if (g_lb.msg[0]) font_draw(200, 160, 1.0f, UI_BAD, FONT_CENTER, g_lb.msg);
        break;
    case LB_FIND:
        ui_panel(50, 80, 300, 64);
        if (g_lb.scanning) {
            dots(a, sizeof a, "SEARCHING");
            font_draw(200, 104, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, a);
        } else if (g_lb.scanFailed) {
            font_draw(200, 88, 1.0f, UI_BAD, FONT_CENTER, "COULD NOT SEARCH");
            wrap2(200, 104, UI_TEXT, FONT_CENTER, g_lb.scanErr, 48);
        } else {
            snprintf(b, sizeof b, netuds_scan_count() == 1 ? "%d GAME FOUND" : "%d GAMES FOUND", netuds_scan_count());
            font_draw(200, 100, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, b);
            font_draw(200, 124, 1.0f, UI_DIM, FONT_CENTER, netuds_scan_count() ? "TAP A GAME TO JOIN IT" : "ASK ANOTHER PLAYER TO HOST");
        }
        if (g_lb.msg[0]) font_draw(200, 160, 1.0f, UI_BAD, FONT_CENTER, g_lb.msg);
        break;
    default:
        top_players();
        break;
    }
    menu_fps_overlay(1);
    menu_top_planet(30.0f);
}

// ---- bottom screen ----
static void bottom_find(void) {
    int n = g_lb.scanning ? 0 : netuds_scan_count(), i;
    char a[48];
    for (i = 0; i < LB_ROWS && g_lb.off + i < n; i++) {
        NetUdsGame g;
        int k = g_lb.off + i, bad;
        float y = lb_game_y(i);
        uint32_t col;
        if (netuds_scan_get(k, &g) < 0) break;
        bad = !g.compatible || g.nodes >= g.maxNodes;
        col = bad ? UI_DIM : k == g_lb.sel ? UI_ACCENT : UI_TEXT;
        ui_button(LB_X, y, LB_W, LB_ROW_H, -1, NULL, bad ? UI_DISABLED : k == g_lb.sel ? UI_ON : 0);
        font_draw(LB_X + 10, y + LB_ROW_H * 0.5f, 1.0f, col, FONT_VCENTER | FONT_BIG, g.name);
        if (!g.compatible) snprintf(a, sizeof a, g.version > NET_PROTO_VER ? "NEWER VERSION" : "OLD VERSION");
        else if (g.nodes >= g.maxNodes) snprintf(a, sizeof a, "FULL");
        else snprintf(a, sizeof a, "%d OF %d", g.nodes, g.maxNodes);
        font_draw(LB_X + LB_W - 8, y + LB_ROW_H * 0.5f, 1.0f, bad ? UI_BAD : UI_DIM, FONT_RIGHT | FONT_VCENTER, a);
    }
    if (n > LB_ROWS) {
        snprintf(a, sizeof a, "%d-%d OF %d", g_lb.off + 1, g_lb.off + LB_ROWS > n ? n : g_lb.off + LB_ROWS, n);
        font_draw(BOT_W / 2, lb_game_y(LB_ROWS) - 2, 1.0f, UI_DIM, FONT_CENTER, a);
    } else if (g_lb.scanning) {
        dots(a, sizeof a, "SEARCHING");
        font_draw(BOT_W / 2, 90, 1.0f, UI_DIM, FONT_CENTER | FONT_BIG, a);
    } else if (n == 0) {
        font_draw(BOT_W / 2, 84, 1.0f, UI_DIM, FONT_CENTER | FONT_BIG, g_lb.scanFailed ? "NO WIRELESS" : "NO GAMES FOUND");
    }
    const float rx = uiopt_mx(LB_X, 140);
    ui_button(rx, LB_BACK_Y, 140, LB_BACK_H, -1, NULL, g_lb.scanning ? UI_DISABLED : 0);
    font_draw(rx + 70, LB_BACK_Y + 17, 1.0f, g_lb.scanning ? UI_DIM : UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "REFRESH");
    back_button(LB_X + 152, 140, 0, "BACK");
}

static void bottom_lobby(void) {
    const char *prob = netgame_problem();
    char a[64];
    if (!netgame_joined()) {
        ui_panel(LB_X, 44, LB_W, 120);
        if (prob[0]) {
            font_draw(BOT_W / 2, 66, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG, "PROBLEM");
            wrap2(BOT_W / 2, 92, UI_TEXT, FONT_CENTER, prob, 40);
            font_draw(BOT_W / 2, 132, 1.0f, UI_DIM, FONT_CENTER, "STILL TRYING UNLESS YOU CANCEL");
        } else {
            dots(a, sizeof a, netgame_mode() == NG_HOST ? "STARTING" : "CONNECTING");
            font_draw(BOT_W / 2, 72, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, a);
            if (netgame_mode() == NG_SERVER) {
                lb_fit(a, sizeof a, g_ng.hostport, 44);
                font_draw(BOT_W / 2, 104, 1.0f, UI_TEXT, FONT_CENTER, a);
            } else if (netgame_mode() == NG_GUEST) {
                snprintf(a, sizeof a, "JOINING %s", g_ng.peerName);
                font_draw(BOT_W / 2, 104, 1.0f, UI_TEXT, FONT_CENTER, a);
            } else {
                font_draw(BOT_W / 2, 104, 1.0f, UI_TEXT, FONT_CENTER, "LOCAL WIRELESS GAME");
            }
        }
        ui_button(LB_X, LB_BACK_Y, LB_W, LB_BACK_H, -1, NULL, 0);
        font_draw(BOT_W / 2, LB_BACK_Y + 17, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "CANCEL");
        return;
    }
    {   // joined
        NetStatus st;
        const char *fresh;
        uint32_t col;
        int i, others = 0;
        netgame_status(&st);
        for (i = 1; i <= NET_PLAYERS; i++) others += i != st.player && st.who[i].connected;
        fresh = netteam_line(&col);
        ui_panel(LB_X, 40, LB_W, 100);
        font_draw(BOT_W / 2, 52, 1.0f, UI_GOOD, FONT_CENTER | FONT_BIG, "JOINED");
        snprintf(a, sizeof a, "YOU ARE %s - PAD %d", st.who[st.player].name, st.pad + 1);
        font_draw(BOT_W / 2, 76, 1.0f, UI_TEXT, FONT_CENTER, a);
        if (others) snprintf(a, sizeof a, others == 1 ? "WITH %d OTHER PLAYER" : "WITH %d OTHER PLAYERS", others);
        else snprintf(a, sizeof a, "WAITING FOR OTHER PLAYERS");
        font_draw(BOT_W / 2, 90, 1.0f, UI_TEXT, FONT_CENTER, a);
        if (prob[0]) font_draw(BOT_W / 2, 116, 1.0f, UI_BAD, FONT_CENTER, prob);
        else if (fresh[0]) font_draw(BOT_W / 2, 116, 1.0f, col, FONT_CENTER, fresh);
        else font_draw(BOT_W / 2, 116, 1.0f, UI_DIM, FONT_CENTER, "BUILD AND FLY TOGETHER");
        big_button(150, 38, g_lb.sel == 0, "GO TO BUILDER", SPR_UI_LAUNCH);
        const float tx = uiopt_mx(LB_X, 140), lx = uiopt_mx(LB_X + 152, 140);   // TEAM, LEAVE
        ui_button(tx, LB_BACK_Y, 140, LB_BACK_H, -1, NULL, g_lb.sel == 1 ? UI_ON : 0);
        font_draw(tx + 70, LB_BACK_Y + 17, 1.0f, g_lb.sel == 1 ? UI_ACCENT : UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "TEAM");
        ui_button(lx, LB_BACK_Y, 140, LB_BACK_H, -1, NULL, g_lb.sel == 2 ? UI_ON : 0);
        font_draw(lx + 70, LB_BACK_Y + 17, 1.0f, g_lb.sel == 2 ? UI_ACCENT : UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "LEAVE");
    }
}

static void bottom_confirm(void) {
    draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
    ui_panel(20, 80, 280, 110);
    int del = g_lb.page == LB_LIST;
    font_draw(160, 100, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, del ? "DELETE IT?" : "LEAVE THE GAME?");
    font_draw(160, 124, 1.0f, UI_DIM, FONT_CENTER, del ? "THE SERVER LEAVES YOUR LIST" : "YOUR CRAFTS STAY FOR YOU TO COME BACK");
    ui_button(30, 140, 120, 40, -1, NULL, 0);
    ui_button(170, 140, 120, 40, -1, NULL, 0);
    font_draw(90, 160, 1.0f, UI_BAD, FONT_CENTER | FONT_VCENTER | FONT_BIG, del ? "DELETE" : "LEAVE");
    font_draw(230, 160, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, del ? "KEEP" : "STAY");
}

void netlobby_draw_bottom(void) {
    NgCfg *c = netgame_cfg();
    const char *hint = "D-PAD MOVE  A SELECT  B BACK";
    if (g_lb.page == LB_LOBBY && netgame_joined() && netteam_page()) { netteam_draw(); return; }
    menu_bottom_bg(g_lb.t);
    menu_bottom_heading(s_titles[g_lb.page]);
    switch (g_lb.page) {
    case LB_HOME:
        big_button(lb_home_y(0), 44, g_lb.sel == 0, "JOIN SERVER", SPR_UI_CAT_COUPLING);
        big_button(lb_home_y(1), 44, g_lb.sel == 1, "LOCAL PLAY", SPR_UI_CAT_COMMAND);
        big_button(lb_home_y(2), 44, g_lb.sel == 2, "BACK", SPR_UI_BACK);
        break;
    case LB_SERVER:
        form_row(lb_form_y(0), g_lb.sel == 0, "ADDRESS (HOST:PORT)", c->addr, "TAP TO TYPE");
        form_row(lb_form_y(1), g_lb.sel == 1, "YOUR NAME", c->name, "TAP TO TYPE");
        form_row(lb_form_y(2), g_lb.sel == 2, "JOIN CODE (CAN BE EMPTY)", c->code, "NONE");
        ui_button(LB_X, lb_form_y(3), LB_W, LB_BACK_H, -1, NULL, g_lb.sel == 3 ? UI_ON : 0);
        font_draw(BOT_W / 2, lb_form_y(3) + 17, 1.0f, g_lb.sel == 3 ? UI_ACCENT : UI_TEXT,
                  FONT_CENTER | FONT_VCENTER | FONT_BIG, "CONNECT");
        back_button(LB_X, LB_BACK_W, g_lb.sel == 4, "BACK");
        const float sx = uiopt_mx(LB_X + LB_LIST_DX, LB_LIST_W);
        ui_button(sx, LB_BACK_Y, LB_LIST_W, LB_BACK_H, -1, NULL, g_lb.sel == 5 ? UI_ON : 0);
        font_draw(sx + LB_LIST_W * 0.5f, LB_BACK_Y + 17, 1.0f, g_lb.sel == 5 ? UI_ACCENT : UI_TEXT,
                  FONT_CENTER | FONT_VCENTER, "SAVED SERVERS");
        hint = "D-PAD MOVE  A TYPE / CONNECT  B BACK";
        break;
    case LB_LOCAL:
        form_row(lb_local_y(0), g_lb.sel == 0, "YOUR NAME", c->name, "TAP TO TYPE");
        big_button(lb_local_y(1), 44, g_lb.sel == 1, "HOST A GAME", SPR_UI_LAUNCH);
        big_button(lb_local_y(2), 44, g_lb.sel == 2, "FIND A GAME", SPR_UI_ZOOM_IN);
        back_button(LB_X, 120, g_lb.sel == 3, "BACK");
        break;
    case LB_LIST:
        lb_servers_draw();
        hint = "A PICK  X ADD  Y DELETE  B BACK";
        break;
    case LB_FIND:
        bottom_find();
        hint = "A JOIN  X REFRESH  B BACK";
        break;
    default:
        bottom_lobby();
        hint = netgame_joined() ? "D-PAD MOVE  A SELECT  B LEAVE" : "A OR B CANCEL";
        break;
    }
    if (g_lb.msg[0] && g_lb.page != LB_FIND && g_lb.page != LB_LIST && g_lb.page != LB_SERVER && g_lb.page != LB_LOCAL)
        font_draw(BOT_W / 2, 176, 1.0f, UI_BAD, FONT_CENTER, g_lb.msg);
    font_draw(BOT_W - 8, 230, 1.0f, UI_DIM, FONT_RIGHT, hint);
    if (g_lb.confirm) bottom_confirm();
}
