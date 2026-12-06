// netlobby_servers.c - lobby page LIST: the saved servers (ngcfg.h). Tap one to pick it, tap the picked one
// to go to its form; ADD, DELETE, BACK. The built-in server is first and stays.
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../ui/ui.h"
#include "game/netgame_int.h"
#include "game/netlobby_int.h"
#include "../core/uiopt.h"

#define ROW_H 23.0f
#define BTN_W 92.0f

static float row_y(int i) { return 36.0f + 25.5f * (float)i; }
static float btn_x(int i) { return uiopt_mx(LB_X + 100.0f * (float)i, BTN_W); }

static void say(const char *s) { snprintf(g_lb.msg, sizeof g_lb.msg, "%s", s); }

static void put(const char *addr, const char *code) {
    NgCfg *c = netgame_cfg();
    if (ngcfg_srv_edit(c, addr, code) < 0) say("THE LIST IS FULL - DELETE A SERVER FIRST");
    else netgame_cfg_save();
}

void lb_edit_addr(void) {
    NgCfg *c = netgame_cfg();
    char t[NGCFG_ADDR_LEN];
    snprintf(t, sizeof t, "%s", c->addr);
    if (lb_edit(t, sizeof t, "HOST OR HOST:PORT", NGCFG_ADDR_LEN - 1, 1, ngcfg_clean_addr)) put(t, c->code);
}

void lb_edit_code(void) {
    NgCfg *c = netgame_cfg();
    char t[NET_CODE_LEN];
    snprintf(t, sizeof t, "%s", c->code);
    if (lb_edit(t, sizeof t, "JOIN CODE (CAN BE EMPTY)", NET_CODE_LEN - 1, 1, ngcfg_clean_code)) put(c->addr, t);
}

static void add(void) {
    NgCfg *c = netgame_cfg();
    int was = c->pick;
    if (ngcfg_srv_add(c) < 0) { say("THE LIST IS FULL - DELETE A SERVER FIRST"); return; }
    lb_edit_addr();
    if (c->addr[0]) { lb_go(LB_SERVER); return; }
    ngcfg_srv_tidy(c);                  // nothing typed
    ngcfg_srv_pick(c, was);
}

static void back(void) {
    ngcfg_srv_tidy(netgame_cfg());
    netgame_cfg_save();
    lb_go(LB_SERVER);
}

static void pick(int i) {
    NgCfg *c = netgame_cfg();
    g_lb.sel = i;
    g_lb.msg[0] = 0;
    if (c->pick == i) { back(); return; }
    ngcfg_srv_pick(c, i);
    netgame_cfg_save();
}

static void del(void) {
    NgCfg *c = netgame_cfg();
    if (c->pick < 0) return;
    if (ngcfg_srv_fixed(c, c->pick)) { say("THE BUILT-IN SERVER STAYS"); return; }
    g_lb.msg[0] = 0;
    g_lb.confirm = 1;
}

void lb_servers_update(void) {
    NgCfg *c = netgame_cfg();
    int i;
    if (g_lb.confirm) {
        if (input_pressed(KEY_A) || ui_tap(30, 140, 120, 40)) {
            ngcfg_srv_del(c, c->pick);
            netgame_cfg_save();
            g_lb.confirm = 0;
            g_lb.sel = c->pick > 0 ? c->pick : 0;
        } else if (input_pressed(KEY_B) || ui_tap(170, 140, 120, 40)) g_lb.confirm = 0;
        return;
    }
    if (c->nsrv > 0) {
        if (input_repeat(KEY_DUP, 20, 8)) g_lb.sel = (g_lb.sel + c->nsrv - 1) % c->nsrv;
        if (input_repeat(KEY_DDOWN, 20, 8)) g_lb.sel = (g_lb.sel + 1) % c->nsrv;
        if (input_pressed(KEY_A)) { pick(g_lb.sel); return; }
        for (i = 0; i < c->nsrv; i++)
            if (ui_tap(LB_X, row_y(i), LB_W, ROW_H)) { pick(i); return; }
    }
    if (input_pressed(KEY_X) || ui_tap(btn_x(0), LB_BACK_Y, BTN_W, LB_BACK_H)) { add(); return; }
    if (input_pressed(KEY_Y) || ui_tap(btn_x(1), LB_BACK_Y, BTN_W, LB_BACK_H)) { del(); return; }
    if (input_pressed(KEY_B) || ui_tap(btn_x(2), LB_BACK_Y, BTN_W, LB_BACK_H)) back();
}

void lb_servers_draw_top(void) {
    NgCfg *c = netgame_cfg();
    char a[64];
    ui_panel(30, 70, 340, 84);
    font_draw(46, 80, 1.0f, UI_DIM, 0, "PICKED");
    if (c->pick >= 0 && c->addr[0]) lb_fit(a, sizeof a, c->addr, 44);
    else snprintf(a, sizeof a, "NONE");
    font_draw(46, 91, 1.0f, UI_TEXT, 0, a);
    font_draw(46, 108, 1.0f, UI_DIM, 0, "JOIN CODE");
    font_draw(46, 119, 1.0f, UI_TEXT, 0, c->code[0] ? c->code : "NONE");
    if (g_lb.msg[0]) font_draw(200, 138, 1.0f, UI_BAD, FONT_CENTER, g_lb.msg);
    else font_draw(200, 138, 1.0f, UI_DIM, FONT_CENTER, "TAP A SERVER TO PICK IT, AGAIN TO GO TO IT");
}

void lb_servers_draw(void) {
    static const char *const k_btn[3] = { "ADD", "DELETE", "BACK" };
    NgCfg *c = netgame_cfg();
    char a[64];
    int i;
    for (i = 0; i < c->nsrv; i++) {
        int on = i == c->pick;
        const char *tag = ngcfg_srv_fixed(c, i) ? "BUILT-IN" : on ? "PICKED" : "";
        lb_fit(a, sizeof a, c->srv[i].addr[0] ? c->srv[i].addr : "NOT TYPED YET", 37);
        ui_button(LB_X, row_y(i), LB_W, ROW_H, -1, NULL, on ? UI_ON : 0);
        if (i == g_lb.sel) draw_rect(LB_X + 2, row_y(i) + 4, 3, ROW_H - 8, UI_ACCENT);
        font_draw(LB_X + 10, row_y(i) + ROW_H * 0.5f, 1.0f, on ? UI_ACCENT : UI_TEXT, FONT_VCENTER, a);
        font_draw(LB_X + LB_W - 8, row_y(i) + ROW_H * 0.5f, 1.0f, on ? UI_ACCENT : UI_DIM, FONT_RIGHT | FONT_VCENTER, tag);
    }
    if (!c->nsrv) font_draw(BOT_W / 2, 90, 1.0f, UI_DIM, FONT_CENTER | FONT_BIG, "NO SERVERS YET");
    for (i = 0; i < 3; i++) {
        int off = i == 1 && (c->pick < 0 || ngcfg_srv_fixed(c, c->pick));
        ui_button(btn_x(i), LB_BACK_Y, BTN_W, LB_BACK_H, -1, NULL, off ? UI_DISABLED : 0);
        font_draw(btn_x(i) + BTN_W * 0.5f, LB_BACK_Y + 17, 1.0f, off ? UI_DIM : UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, k_btn[i]);
    }
}
