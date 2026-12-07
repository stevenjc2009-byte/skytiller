// mapview_dock.c - the DOCK autopilot panel on the map's bottom screen (DEBUG MENU >
// AUTOPILOT ON adds a DOCK button): two lists, A = the craft that flies (tap one to take
// control of it) and B = the target, each row greyed with a plain reason when it cannot
// take part (sim/dockap.h). START flies the run (flight_ap.h), CANCEL stops it.
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include "mapview_int.h"
#include "mapview_fmt.h"
#include "mapview_rules.h"
#include "ui_fit.h"
#include "../platform/input.h"
#include "debugmenu.h"
#include "flight_ap.h"
#include "netplay.h"
#include "worldsave_fmt.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/dock.h"
#include "../sim/dockap.h"
#include "../ui/ui.h"

#define ROWS 4
#define RH 22.0f
#define LW 141.0f
#define LY 48.0f
#define LXA 8.0f
#define LXB 167.0f

static int s_open, s_selB = -1, s_req = -1;   // panel open, target uid, START asked (craft index)
static int s_top[2], s_drag = -1, s_dy, s_moved, s_lastY;
static const float k_btn[3][4] = { { 4, 186, 100, 30 }, { 108, 186, 100, 30 }, { 212, 186, 104, 30 } };

int mv_auto_offered(void) { return g_game.settings.debugMenu && debugmenu_autopilot(); }
int mv_dock_open(void) { return s_open; }
void mv_dock_show(int on) { s_open = on; s_drag = -1; if (!on) s_selB = -1; }

static int listed(const World *w, int i) {
    return mv_craft_ok(w, i) && !mvr_is_hulk(&w->crafts[i]);   // ships only; the CRAFTS list shows (and dims) the hulks
}

static int rows_of(const World *w, int list, int *idx) {
    int n = 0, i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (listed(w, i) && (list == 0 || i != w->active)) idx[n++] = i;
    return n;
}

// Why craft i cannot be A (list 0) or B (list 1); NULL = fine.
static const char *why(const World *w, int list, int i) {
    return list == 0 ? dockap_why_a(w, i) : dockap_why_b(w, w->active, i);
}

static int uid_index(const World *w, int uid) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (listed(w, i) && w->crafts[i].uid == uid) return i;
    return -1;
}

static float list_x(int list) { return list ? LXB : LXA; }
// START, CANCEL, BACK: mirrored when LEFT-HANDED (the two lists stay).
static float btn_x(int k) { return uiopt_mx(k_btn[k][0], k_btn[k][2]); }

static void clamp_top(int list, int n) {
    if (s_top[list] > n - ROWS) s_top[list] = n - ROWS;
    if (s_top[list] < 0) s_top[list] = 0;
}

static void pick(World *w, int list, int i) {
    if (list == 0) {
        if (i != w->active && !why(w, 0, i)) netplay_fly(w, i);   // A: take control of it
    } else s_selB = w->crafts[i].uid;
}

void mv_dock_update(World *w) {
    int tx = (int)input_touch_x(), ty = (int)input_touch_y(), list, idx[WORLD_MAX_CRAFTS], n, bi;
    const char *wa, *wb;
    if (!s_open) return;
    bi = uid_index(w, s_selB);
    if (bi < 0 || bi == w->active) s_selB = -1;
    for (list = 0; list < 2; list++) {
        n = rows_of(w, list, idx);
        clamp_top(list, n);
        if (input_touch_down() && tx >= (int)list_x(list) && tx < (int)(list_x(list) + LW + 6.0f) &&
            ty >= (int)LY && ty < (int)(LY + RH * ROWS)) {
            s_drag = list; s_moved = 0; s_dy = s_lastY = ty;
        }
    }
    if (s_drag >= 0 && input_touch_held()) {
        int d = (ty - s_dy) / (int)RH;
        s_lastY = ty;
        if (d != 0) {
            n = rows_of(w, s_drag, idx);
            s_top[s_drag] -= d;
            s_dy += d * (int)RH;
            s_moved = 1;
            clamp_top(s_drag, n);
        }
    } else if (s_drag >= 0) {
        int r = (int)(((float)s_lastY - LY) / RH);
        n = rows_of(w, s_drag, idx);
        if (!s_moved && r >= 0 && r < ROWS && s_top[s_drag] + r < n) pick(w, s_drag, idx[s_top[s_drag] + r]);
        s_drag = -1;
    }
    wa = dockap_why_a(w, w->active);
    bi = uid_index(w, s_selB);
    wb = bi >= 0 ? dockap_why_b(w, w->active, bi) : "NO TARGET";
    if (ui_tap(btn_x(0), k_btn[0][1], k_btn[0][2], k_btn[0][3]) && !wa && !wb && !flight_ap_running()) s_req = bi;
    if (ui_tap(btn_x(1), k_btn[1][1], k_btn[1][2], k_btn[1][3])) {
        if (flight_ap_running()) flight_ap_stop(1);
        else s_selB = -1;
    }
    if (ui_tap(btn_x(2), k_btn[2][1], k_btn[2][2], k_btn[2][3])) mv_dock_show(0);
}

int mapview_dock_request(void) {
    int r = s_req;
    s_req = -1;
    return r;
}

static void draw_list(const World *w, int list) {
    int idx[WORLD_MAX_CRAFTS], n = rows_of(w, list, idx), r;
    float x = list_x(list);
    char b[24], rs[32];
    ui_panel(x - 4.0f, 34.0f, LW + 12.0f, 106.0f);
    font_draw(x + 2.0f, 37.0f, 1.0f, UI_ACCENT, 0, list ? "B: THE TARGET" : "A: THE FLYER");
    for (r = 0; r < ROWS && s_top[list] + r < n; r++) {
        int i = idx[s_top[list] + r];
        const Craft *c = &w->crafts[i];
        const char *why_ = why(w, list, i);
        int sel = list == 0 ? i == w->active : c->uid == s_selB;
        float y = LY + RH * (float)r;
        if (sel) draw_rect(x - 1.0f, y, LW + 2.0f, RH - 1.0f, RGBA(255, 168, 64, 55));
        wsfmt_display_name(b, 14, c->name, "CRAFT");   // 13 characters, as before
        font_draw(x + 4.0f, y + 2.0f, 1.0f, why_ ? UI_DIM : sel ? UI_ACCENT : UI_TEXT, 0, b);
        if (mv_craft_ok(w, w->active) && i != w->active) {
            mv_fmt_dist(b, sizeof b, v2d_len(v2d_sub(c->pos, w->crafts[w->active].pos)));
            font_draw(x + LW - 2.0f, y + 2.0f, 1.0f, UI_DIM, FONT_RIGHT, b);
        } else if (i == w->active) font_draw(x + LW - 2.0f, y + 2.0f, 1.0f, UI_ACCENT, FONT_RIGHT, "ACTIVE");
        {   // the flyer is docked with its only port: say DOCKED in green, not a red refusal
            int dk = list == 0 && i == w->active && why_ && dock_pairs(c) > 0 && strcmp(why_, "NO FREE DOCKING PORT") == 0;
            // the reason ends before the scroll bar (x + LW + 1): "THIS IS THE FLYING CRAFT" was 144 px and ran into it
            uif_clip(rs, (int)sizeof rs, dk ? "DOCKED" : why_ ? why_ : "READY", uif_letters(LW - 4.0f));
            font_draw(x + 4.0f, y + 12.0f, 1.0f, dk ? UI_GOOD : why_ ? RGB(205, 120, 105) : UI_GOOD, 0, rs);
        }
        if (why_) draw_rect(x - 1.0f, y, LW + 2.0f, RH - 1.0f, RGBA(6, 8, 14, 90));
    }
    if (n == 0) font_draw(x + LW * 0.5f, LY + 30.0f, 1.0f, UI_DIM, FONT_CENTER, "NO CRAFT");
    if (n > ROWS) {
        float h = RH * (float)ROWS, th = h * (float)ROWS / (float)n;
        draw_rect(x + LW + 1.0f, LY, 3.0f, h, RGBA(255, 255, 255, 30));
        draw_rect(x + LW + 1.0f, LY + h * (float)s_top[list] / (float)n, 3.0f, th, RGBA(255, 190, 110, 170));
    }
}

void mv_dock_draw_bottom(const World *w) {
    const char *wa = dockap_why_a(w, w->active), *wb;
    const Craft *a = mv_craft_ok(w, w->active) ? &w->crafts[w->active] : NULL;
    int bi = uid_index(w, s_selB), run = flight_ap_running();
    char b[48];
    wb = bi >= 0 ? dockap_why_b(w, w->active, bi) : "PICK A TARGET";
    draw_rect(0.0f, 0.0f, MV_W, MV_H, RGB(10, 12, 18));
    font_draw(160.0f, 8.0f, 2.0f, UI_ACCENT, FONT_CENTER, "DOCKING AUTOPILOT");
    draw_list(w, 0);
    draw_list(w, 1);
    ui_panel(4.0f, 142.0f, 312.0f, 40.0f);
    {
        char na[16], nb[16];
        wsfmt_display_name(na, (int)sizeof na, a ? a->name : NULL, "---");
        wsfmt_display_name(nb, (int)sizeof nb, bi >= 0 ? w->crafts[bi].name : NULL, "---");
        snprintf(b, sizeof b, "%.13s  TO  %.13s", na, nb);
    }
    font_draw(10.0f, 146.0f, 1.0f, UI_TEXT, 0, b);
    {   // just docked with its only port: say so, not a red refusal
        int docked = wa && a && dock_pairs(a) > 0 && strcmp(wa, "NO FREE DOCKING PORT") == 0;
        if (run && flight_ap_dock()) snprintf(b, sizeof b, "%s", flight_ap_status());
        else if (docked) snprintf(b, sizeof b, "DOCKED. UNDOCK TO DOCK AGAIN");
        else if (wa) snprintf(b, sizeof b, "FLYER: %s", wa);
        else snprintf(b, sizeof b, "%s", wb ? wb : "READY: PRESS START");
        font_draw(10.0f, 158.0f, 1.0f, run && flight_ap_dock() ? UI_ACCENT : docked ? UI_GOOD : (wa || wb) ? UI_BAD : UI_GOOD, 0, b);
    }
    ui_button(btn_x(0), k_btn[0][1], k_btn[0][2], k_btn[0][3], -1, run && flight_ap_dock() ? "DOCKING" : "START",
              run && flight_ap_dock() ? UI_ON : (wa || wb) ? UI_DISABLED : 0);
    ui_button(btn_x(1), k_btn[1][1], k_btn[1][2], k_btn[1][3], -1, "CANCEL", 0);
    ui_button(btn_x(2), k_btn[2][1], k_btn[2][2], k_btn[2][3], -1, "BACK", 0);
    font_draw(160.0f, 226.0f, 1.0f, UI_DIM, FONT_CENTER, "TAP A CRAFT   DRAG: SCROLL   B: BACK");
}
