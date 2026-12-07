// mapview_panel.c - the few buttons on the map picture and who owns a touch: the pop-up, the
// open list, the buttons, the node's handles, or the map itself (drag moves the view, a tap
// on the orbit line opens the pop-up).
#include <3ds.h>
#include <math.h>
#include <stdlib.h>
#include "mapview_int.h"
#include "mapview_btns.h"
#include "flight.h"
#include "flight_ap.h"
#include "netgame.h"
#include "netplay.h"
#include "netteam.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../ui/ui.h"

#define CHIPS_Y 26            // the node list along the top ends here
#define TAP_MOVE 5            // px a finger may wander and still tap

enum { OWN_NONE, OWN_POPUP, OWN_LIST, OWN_BUTTON, OWN_GIZMO, OWN_MAP, OWN_PLAN };
static int s_own, s_lx, s_ly, s_moved, s_pick;
static int s_zhold, s_zdir;   // frames a finger has been on a ZOOM button, and which one

// k_btn is the right-handed layout; LEFT-HANDED mirrors it. All x uses go through here.
static float btn_x(int b) { return uiopt_mx(k_btn[b][0], k_btn[b][2]); }
static float btn_x1(int b) { return btn_x(b) + k_btn[b][2]; }
// The two ORBIT buttons change places when mirrored: the x range they cover together.
static float orbit_x0(void) { return fminf(btn_x(B_PREV), btn_x(B_NEXT)); }
static float orbit_x1(void) { return fmaxf(btn_x1(B_PREV), btn_x1(B_NEXT)); }

// B_AUTO is FLY HERE while NAVIGATE TO offers it, else the node's AUTO BURN. The ORBIT
// buttons and DOCK (debug menu's autopilot) and multiplayer's WARP TOGETHER make room for the node's handles.
static int shown(const World *w, int b) {
    if (b == B_AUTO) return mv_nav_fly_shown() || mv_node_auto_shown();
    if (b == B_DEL) return g_node.has && g_node.bad && mv_list_which() == MV_LIST_NONE;   // has no handles
    if (b == B_PREV || b == B_NEXT)
        return g_node.has && g_node.editing && (!g_node.via || g_plan.sel > 0) && mvg_bound(&g_node.base) &&
               mv_list_which() == MV_LIST_NONE &&
               !mv_gizmo_over(w, orbit_x0(), k_btn[B_PREV][1], orbit_x1(), MV_BAR_Y);
    if (b == B_DOCK)
        return mv_auto_offered() && mv_list_which() == MV_LIST_NONE &&
               !mv_gizmo_over(w, btn_x(B_DOCK), k_btn[B_DOCK][1], btn_x1(B_DOCK), MV_BAR_Y);
    if (b == B_WARP)
        return netteam_asked(NULL) && mv_list_which() == MV_LIST_NONE &&
               !mv_gizmo_over(w, btn_x(B_WARP), k_btn[B_WARP][1], btn_x1(B_WARP), MV_BAR_Y);
    if (b == B_LAND)
        return mv_nav_land_shown(w) && mv_list_which() == MV_LIST_NONE &&
               !mv_gizmo_over(w, btn_x(B_LAND), k_btn[B_LAND][1], btn_x1(B_LAND), MV_BAR_Y);
    if (b == B_TEAM || b == B_MARK)   // multiplayer only
        return netgame_joined() && !mv_gizmo_over(w, btn_x(b), k_btn[b][1], btn_x1(b), k_btn[b][1] + k_btn[b][3]);
    if (b == B_ZOUT || b == B_ZIN)
        return !mv_gizmo_over(w, btn_x(b), k_btn[b][1], btn_x1(b), k_btn[b][1] + k_btn[b][3]);
    return 1;
}

static int in_btn(const World *w, int b, int x, int y) {
    const float *r = k_btn[b];
    return shown(w, b) && (float)x >= btn_x(b) && (float)x < btn_x1(b) && (float)y >= r[1] && (float)y < r[1] + r[3];
}

static int mv_button(float x, float y, float w, float h) { return s_own == OWN_BUTTON && ui_tap(x, y, w, h); }

static int tap(const World *w, int b) {
    return shown(w, b) && mv_button(btn_x(b), k_btn[b][1], k_btn[b][2], k_btn[b][3]);
}

void mv_panel_reset(void) {
    s_own = OWN_NONE;
    mv_gizmo_reset();
    mv_dock_show(0);
    mv_mark_arm(0);
}

static int owner(const World *w, int x, int y) {
    int i;
    if (mv_popup_hit(x, y)) return OWN_POPUP;
    if (mv_list_hit(x, y)) return OWN_LIST;
    if ((float)y >= MV_BAR_Y) return OWN_BUTTON;
    for (i = 0; i < B_COUNT; i++) if (in_btn(w, i, x, y)) return OWN_BUTTON;
    if (mv_list_which() != MV_LIST_NONE) {   // beside the list: closes it
        mv_list_set(MV_LIST_NONE);
        return OWN_NONE;
    }
    s_pick = mv_plan_hit(w, x, y);
    if (s_pick >= 0 && y < CHIPS_Y) return OWN_PLAN;
    return mv_gizmo_hit(w, x, y) ? OWN_GIZMO : s_pick >= 0 ? OWN_PLAN : OWN_MAP;
}

static void map_tap(World *w, int x, int y) {
    int had = mv_popup_open();
    mv_popup_close();
    if (mv_popup_tap_map(w, x, y) || had) return;
    if (g_node.editing) g_node.editing = 0;   // empty space: handles away, then NAVIGATE TO
    else mv_nav_close();
}

static void buttons(World *w) {
    if (!input_touch_up() || s_own != OWN_BUTTON) return;
    mv_popup_close();
    if (tap(w, B_CRAFTS)) mv_list_set(mv_list_which() == MV_LIST_CRAFTS ? MV_LIST_NONE : MV_LIST_CRAFTS);
    if (tap(w, B_BODIES)) mv_list_set(mv_list_which() == MV_LIST_BODIES ? MV_LIST_NONE : MV_LIST_BODIES);
    if (tap(w, B_FOCUS)) { mv_list_set(MV_LIST_NONE); mv_focus_craft(w); }
    if (tap(w, B_AUTO)) {
        if (mv_nav_fly_shown()) mv_nav_fly_tap();
        else mv_node_auto_tap(w);
    }
    if (tap(w, B_PREV)) mv_node_set_t(w, mv_node_turn(w, -1));
    if (tap(w, B_NEXT)) mv_node_set_t(w, mv_node_turn(w, 1));
    if (tap(w, B_DEL)) { if (flight_ap_node()) flight_ap_stop(1); mv_plan_delete(w); }
    if (tap(w, B_DOCK)) { mv_nav_close(); mv_dock_show(1); }
    if (tap(w, B_WARP)) netteam_warp();
    if (tap(w, B_LAND)) mv_nav_land_tap();
    if (tap(w, B_TEAM)) { mv_mark_arm(0); netteam_show(NTM_MAIN); }
    if (tap(w, B_MARK)) { mv_list_set(MV_LIST_NONE); mv_mark_press(); }
    if (tap(w, B_CLOSE)) flight_act_map();
}

// A finger on a ZOOM button zooms: a step at once, then steadily (the same zoom and limits as L / R).
static void zoom_buttons(World *w, float dt) {
    int tx = input_touch_x(), ty = input_touch_y(), dir = 0;
    if (s_own == OWN_BUTTON && (input_touch_down() || input_touch_held())) {
        if (in_btn(w, B_ZIN, tx, ty)) dir = 1;
        else if (in_btn(w, B_ZOUT, tx, ty)) dir = -1;
    }
    if (dir != s_zdir) s_zhold = 0;
    s_zdir = dir;
    if (dir == 0) return;
    s_zhold++;
    mv_zoom(w, mvz_factor(s_zhold, dt, dir));
}

// B backs out of one thing: MARK, the warp, the DOCK panel, the pop-up, the list, the handles, NAVIGATE TO.
static void back(World *w) {
    if (mv_mark_armed()) mv_mark_arm(0);
    else if (mv_warp_active()) mv_warp_stop(w, "WARP STOPPED");
    else if (w->warpIndex > 0 && !flight_ap_running()) {
        netplay_set_warp(w, 0);
        flight_msg("WARP STOPPED", UI_ACCENT);
    } else if (mv_dock_open()) mv_dock_show(0);
    else if (mv_popup_open()) mv_popup_close();
    else if (mv_list_which() != MV_LIST_NONE) mv_list_set(MV_LIST_NONE);
    else if (g_node.editing) g_node.editing = 0;
    else mv_nav_close();
}

void mv_panel_update(World *w, float dt) {
    int tx = input_touch_x(), ty = input_touch_y();
    mv_nav_update(w);
    mv_node_update(w);
    mv_mark_update();
    if (netteam_page()) {   // the TEAM page has the whole screen
        s_own = OWN_NONE;
        if (input_pressed(KEY_B)) netteam_show(NTM_CLOSED);
        else netteam_update();
        return;
    }
    if (input_pressed(KEY_B)) back(w);
    if (mv_dock_open() && !mv_auto_offered()) mv_dock_show(0);
    if (mv_dock_open()) {   // it has the whole screen
        s_own = OWN_NONE;
        mv_dock_update(w);
        return;
    }
    if (input_touch_down()) {
        s_own = owner(w, tx, ty);
        s_lx = tx; s_ly = ty; s_moved = 0;
    } else if (input_touch_held() && s_own == OWN_MAP) {
        s_moved += abs(tx - s_lx) + abs(ty - s_ly);
        if (s_moved >= TAP_MOVE && (tx != s_lx || ty != s_ly)) mv_pan_px(w, (float)(tx - s_lx), (float)(ty - s_ly));
        s_lx = tx; s_ly = ty;
    }
    mv_popup_update(w, s_own == OWN_POPUP);
    mv_list_update(w, s_own == OWN_LIST);
    mv_gizmo_update(w, s_own == OWN_GIZMO, dt);
    if (input_touch_up() && s_own == OWN_MAP && s_moved < TAP_MOVE) {
        if (mv_mark_armed()) mv_mark_place(w, tx, ty);
        else map_tap(w, tx, ty);
    }
    if (input_touch_up() && s_own == OWN_PLAN && mv_plan_hit(w, tx, ty) == s_pick) {
        mv_popup_close();
        mv_plan_select(s_pick);
    }
    buttons(w);
    zoom_buttons(w, dt);
    if (!input_touch_held()) s_own = OWN_NONE;
}

// ---------- drawing ----------

void mv_panel_block(const World *w) {
    if (shown(w, B_PREV) || shown(w, B_DEL))
        mv_label_block(orbit_x0(), k_btn[B_PREV][1], orbit_x1(), MV_BAR_Y);
    if (shown(w, B_DOCK))
        mv_label_block(btn_x(B_DOCK), k_btn[B_DOCK][1], btn_x1(B_DOCK), MV_BAR_Y);
    if (shown(w, B_WARP))
        mv_label_block(btn_x(B_WARP), k_btn[B_WARP][1], btn_x1(B_WARP), MV_BAR_Y);
    if (shown(w, B_LAND))
        mv_label_block(btn_x(B_LAND), k_btn[B_LAND][1], btn_x1(B_LAND), MV_BAR_Y);
    for (int b = B_TEAM; b <= B_MARK; b++)
        if (shown(w, b)) mv_label_block(btn_x(b), k_btn[b][1], btn_x1(b), k_btn[b][1] + k_btn[b][3]);
    for (int b = B_ZOUT; b <= B_ZIN; b++)
        if (shown(w, b)) mv_label_block(btn_x(b), k_btn[b][1], btn_x1(b), k_btn[b][1] + k_btn[b][3]);
    mv_mark_block();
}

static void icon_button(const World *w, int b, int icon) {
    if (shown(w, b)) ui_button(btn_x(b), k_btn[b][1], k_btn[b][2], k_btn[b][3], icon, NULL, 0);
}

static void button(const World *w, int b, const char *lab, int flags) {
    if (shown(w, b)) ui_button(btn_x(b), k_btn[b][1], k_btn[b][2], k_btn[b][3], -1, lab, flags);
}

void mv_panel_draw(const World *w) {
    int l = mv_list_which();
    char warp[32];
    draw_rect(0.0f, MV_BAR_Y - 2.0f, MV_W, MV_H - MV_BAR_Y + 2.0f, RGBA(8, 10, 16, 235));
    button(w, B_CRAFTS, "CRAFTS", l == MV_LIST_CRAFTS ? UI_ON : 0);
    button(w, B_BODIES, "BODIES", l == MV_LIST_BODIES ? UI_ON : 0);
    button(w, B_FOCUS, "FOCUS CRAFT", mv_craft_ok(w, g_map.sel) ? (g_map.follow >= 0 ? UI_ON : 0) : UI_DISABLED);
    if (mv_nav_fly_shown()) button(w, B_AUTO, mv_nav_flying() ? "FLYING THERE" : "FLY HERE",
                                   mv_nav_flying() ? UI_ON : mv_nav_fly_ok() ? 0 : UI_DISABLED);
    else button(w, B_AUTO, flight_ap_node() ? "AUTOPILOT ON" : "AUTO BURN",
                flight_ap_node() ? UI_ON : mv_node_auto_ok(w) ? 0 : UI_DISABLED);
    button(w, B_CLOSE, "CLOSE", 0);
    button(w, B_PREV, "ORBIT -", 0);
    button(w, B_NEXT, "ORBIT +", 0);
    button(w, B_DEL, "DELETE NODE", 0);
    netteam_ask_label(warp, (int)sizeof warp);
    button(w, B_WARP, warp, UI_ON);
    button(w, B_DOCK, "DOCK", flight_ap_dock() ? UI_ON : 0);
    button(w, B_LAND, flight_ap_land() ? "LANDING" : "LAND HERE", flight_ap_land() ? UI_ON : 0);
    button(w, B_TEAM, "TEAM", 0);
    button(w, B_MARK, "MARK", mv_mark_lit() ? UI_ON : 0);
    icon_button(w, B_ZOUT, SPR_UI_ZOOM_OUT);
    icon_button(w, B_ZIN, SPR_UI_ZOOM_IN);
}
