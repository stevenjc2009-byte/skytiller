// hud_bottom.c - bottom-screen flight controls (touch, 320x240). The top screen is the
// rocket view; everything you press, and the resource gauges, live here.
//
// Layout (one table of rectangles shared by update() and draw()). The table is the
// right-handed layout; LEFT-HANDED mirrors every rectangle (left_of), never what is in it:
//   left edge  throttle slider, full height (JET button while on EVA)
//   row A      STAGE (with the next stage's part icons) | SAS on/off | ABORT | RCS on/off
//   row B      six SAS hold modes: HOLD PRO RETRO R-IN R-OUT UP (the selected one is lit)
//   gauges     STAGE fuel (JET fuel on EVA) | FUEL | MONO, then POWER (+/- flow) | ORE
//              (ORE only when the craft has ore bins)
//   two tabs   CONTROL: WARP - / +, MAP, PAUSE, EVA (BOARD + FLAG on EVA), VIEW, ZOOM - / +
//              SYSTEMS: CHUTE, LEGS, SOLAR, LIGHTS, DRILL, REFINERY, FUEL CELL - only the
//              ones the craft carries; lit while on / deployed (CHUTE: ARMED, then CUT = tap to cut it loose)
//
// Keys in flight (flight.c, flight_controls):
//   A         stage (EVA: jetpack)
//   X / B     throttle up / down; Y+X full, Y+B cut (EVA: B board, Y plant flag)
//   circle    rotate (EVA: walk). With RCS on: translate (up = along the nose, right = right)
//   L / R     zoom. With RCS on: L / R turn the nose left / right (zoom on the touch buttons)
//   D-pad     up SAS on/off, left / right warp, down camera target
//   Y + D-pad up / down   next / previous SAS mode (turns SAS on)
//   SELECT    map, START pause
#include <stdio.h>
#include <string.h>
#include "hud_bottom_int.h"
#include "hud_xfer.h"
#include "flight_fmt.h"
#include "netplay.h"
#include "netteam.h"
#include "undock_pick.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../render/craftdraw.h"
#include "../sim/resources.h"
#include "../ui/ui.h"

typedef struct { float x, y, w, h; } Rect;

static const Rect R_SLIDER = { 4.0f, 4.0f, 36.0f, 232.0f };
// row A
static const Rect R_STAGE = { 44.0f, 4.0f, 152.0f, 40.0f };
static const Rect R_SAS = { 200.0f, 4.0f, 37.0f, 40.0f };
static const Rect R_ABORT = { 239.5f, 4.0f, 37.0f, 40.0f };
static const Rect R_RCS = { 279.0f, 4.0f, 37.0f, 40.0f };
// row B: SAS modes, x = MODE_X0 + i * MODE_STEP
#define MODE_X0 44.0f
#define MODE_STEP 45.8f
#define MODE_Y 48.0f
#define MODE_W 43.0f
#define MODE_H 38.0f
static const Rect R_GAUGES = { 44.0f, 90.0f, 272.0f, 42.0f };
// tabs
static const Rect R_TAB[2] = { { 44.0f, 136.0f, 46.0f, 48.0f }, { 44.0f, 188.0f, 46.0f, 48.0f } };
static const Rect R_TAB3[3] = { { 44.0f, 136.0f, 46.0f, 32.0f }, { 44.0f, 170.0f, 46.0f, 32.0f },
                                { 44.0f, 204.0f, 46.0f, 32.0f } };   // multiplayer: CONTROL, SYSTEMS, TEAM
// CONTROL tab
static const Rect R_WARPDN = { 94.0f, 136.0f, 36.0f, 48.0f };
#define WARP_TEXT_X 153.0f   // readout between the warp buttons (x 132..174)
static const Rect R_WARPUP = { 176.0f, 136.0f, 36.0f, 48.0f };
static const Rect R_MAP = { 214.0f, 136.0f, 50.0f, 48.0f };
static const Rect R_PAUSE = { 266.0f, 136.0f, 50.0f, 48.0f };
static const Rect R_EVA = { 94.0f, 188.0f, 80.0f, 48.0f };     // rocket: EVA
static const Rect R_EVA2 = { 94.0f, 188.0f, 46.0f, 48.0f };    // rocket with several pods: EVA + POD
static const Rect R_POD = { 142.0f, 188.0f, 32.0f, 48.0f };
static const Rect R_BOARD = { 94.0f, 188.0f, 39.0f, 48.0f };   // astronaut: BOARD + FLAG
static const Rect R_FLAG = { 135.0f, 188.0f, 39.0f, 48.0f };
static const Rect R_VIEW = { 176.0f, 188.0f, 44.0f, 48.0f };
static const Rect R_ZOUT = { 222.0f, 188.0f, 46.0f, 48.0f };
static const Rect R_ZIN = { 270.0f, 188.0f, 46.0f, 48.0f };
// SYSTEMS tab: 4 x 2 slots
#define SYS_X0 94.0f
#define SYS_STEP 56.0f
#define SYS_W 54.0f

#define TRACK_TOP 42.0f   // knob (24 px) at 100% still clears the THR / % readout (ends y 29)
#define TRACK_BOT 222.0f

static float left_of(const Rect *r) { return uiopt_mx(r->x, r->w); }   // where it is for this hand
static bool tap(const Rect *r) { return ui_tap(left_of(r), r->y, r->w, r->h); }
static bool held(const Rect *r) { return ui_touching(left_of(r), r->y, r->w, r->h); }
static void button(const Rect *r, int icon, const char *label, int flags) {
    ui_button(left_of(r), r->y, r->w, r->h, icon, label, flags);
}
static uint32_t btn_col(int flags) {   // same text colour rule as ui_button
    return (flags & UI_DISABLED) ? UI_DIM : ((flags & UI_ON) ? UI_ACCENT : UI_TEXT);
}

static Rect mode_rect(int i) {
    Rect r = { MODE_X0 + (float)i * MODE_STEP, MODE_Y, MODE_W, MODE_H };
    return r;
}

static Rect sys_rect(int i) {
    Rect r = { SYS_X0 + (float)(i % 4) * SYS_STEP, i < 4 ? 136.0f : 188.0f, SYS_W, 48.0f };
    return r;
}

void hud_bottom_rect(int which, float out[4]) {
    Rect r = which == HR_SLIDER ? R_SLIDER : which == HR_STAGE ? R_STAGE :
             which == HR_PROGRADE ? mode_rect(SAS_PROGRADE) : which == HR_RETRO ? mode_rect(SAS_RETROGRADE) :
             which == HR_WARP_UP ? R_WARPUP : which == HR_WARP_DOWN ? R_WARPDN : R_TAB[0];
    out[0] = left_of(&r);
    out[1] = r.y;
    out[2] = r.w;
    out[3] = r.h;
}

static Craft *active(void) {
    return flight_active_ok() ? &g_game.world.crafts[g_game.world.active] : NULL;
}

void hud_bottom_update(void) {
    Craft *c = active();
    int i;
    const Rect *tab = g_game.online ? R_TAB3 : R_TAB;
    g_fl.jetTouch = 0;   // before the early returns: a page that took the screen under a JET finger must not keep the jetpack lit
    if (netteam_page()) { netteam_update(); return; }
    if (undock_pick_open()) { undock_pick_update(); return; }
    if (netplay_riding() >= 0) { netplay_ride_update(); return; }
    if (tap(&tab[0])) g_fl.bottomTab = 0;
    if (tap(&tab[1])) g_fl.bottomTab = 1;
    if (g_game.online && tap(&R_TAB3[2])) { netteam_show(NTM_MAIN); return; }
    netteam_ask_update(left_of(&R_GAUGES), R_GAUGES.y, R_GAUGES.w, R_GAUGES.h);
    if (c) {
        if (tap(&R_SAS)) flight_act_sas();
        for (i = 0; i < SAS_MODE_COUNT; i++) {
            Rect r = mode_rect(i);
            if (tap(&r)) flight_act_sas_mode(i);
        }
        if (c->kind == CRAFT_ROCKET && tap(&R_RCS)) flight_act_rcs();
    }
    if (g_fl.bottomTab == 0) {
        if (tap(&R_MAP)) flight_act_map();
        if (tap(&R_PAUSE)) {
            g_fl.paused = 1;
            g_fl.pauseSel = 0;
            return;
        }
        if (tap(&R_WARPDN)) flight_act_warp(-1);
        if (tap(&R_WARPUP)) flight_act_warp(1);
        if (tap(&R_VIEW)) flight_cycle_target();
        if (held(&R_ZOUT)) g_fl.zoomTarget /= 1.0f + 2.0f / 60.0f;
        if (held(&R_ZIN)) g_fl.zoomTarget *= 1.0f + 2.0f / 60.0f;
        g_fl.zoomTarget = clampf(g_fl.zoomTarget, FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
    }
    if (!c) return;
    if (c->kind == CRAFT_ASTRONAUT) {
        g_fl.jetTouch = held(&R_SLIDER);
        if (g_fl.bottomTab == 0) {
            if (tap(&R_BOARD)) flight_act_board();
            if (tap(&R_FLAG)) flight_act_flag();
        }
        return;
    }
    if (held(&R_SLIDER)) {
        float t = (TRACK_BOT - (float)ui_touch_y()) / (TRACK_BOT - TRACK_TOP);
        c->throttle = clampf(t, 0.0f, 1.0f);
    }
    if (tap(&R_STAGE)) flight_act_stage();
    if (tap(&R_ABORT)) flight_act_abort();
    if (g_fl.bottomTab == 0) {
        if (world_pod_count(c) > 1) {
            if (tap(&R_POD)) flight_act_eva_pod();
            if (tap(&R_EVA2)) flight_act_eva();
        } else if (tap(&R_EVA)) {
            flight_act_eva();
        }
    } else {
        HudSysItem it[HUD_SYS_MAX];
        int n;
        if (hud_xfer_update(c)) return;   // TRANSFER FUEL submenu open: it owns the SYSTEMS area
        n = hud_sys_list(c, it);
        for (i = 0; i < n; i++) {
            Rect r = sys_rect(i);
            if (tap(&r)) {
                hud_sys_press(&it[i]);
                break;   // the list may change (a chute opens, a part is gone)
            }
        }
    }
}

static void draw_slider(const Craft *c) {
    const Rect *r = &R_SLIDER;
    float x = left_of(r), cx = x + r->w * 0.5f, ky;
    char buf[8];
    if (c && c->kind == CRAFT_ASTRONAUT) {
        button(r, SPR_UI_ARROW_UP, "JET", g_fl.jetTouch ? UI_ON : 0);   // lit while held
        return;
    }
    ui_panel(x, r->y, r->w, r->h);
    draw_rect(cx - 3.0f, TRACK_TOP, 6.0f, TRACK_BOT - TRACK_TOP, RGBA(0, 0, 0, 150));
    if (c && c->throttle > 0.0f) {
        float h = (TRACK_BOT - TRACK_TOP) * c->throttle;
        draw_rect(cx - 2.0f, TRACK_BOT - h, 4.0f, h, UI_ACCENT);
    }
    ky = TRACK_BOT - (TRACK_BOT - TRACK_TOP) * (c ? c->throttle : 0.0f);
    draw_sprite(SHEET_UI, SPR_UI_KNOB, cx, ky, 0.5f, 0.5f, 0.0f, 1.0f, 1.0f,
                c ? COL_WHITE : RGBA(255, 255, 255, 90), false);
    snprintf(buf, sizeof buf, "%d%%", c ? (int)(c->throttle * 100.0f + 0.5f) : 0);
    font_draw(cx, r->y + 6.0f, 1.0f, UI_DIM, FONT_CENTER, "THR");
    font_draw(cx, r->y + 17.0f, 1.0f, UI_TEXT, FONT_CENTER, buf);
}

// STAGE button: icon + label on the left, the next stage's part icons (max 3) on the right.
static void draw_stage(const Craft *c) {
    const Rect *r = &R_STAGE;
    int rocket = c && c->kind == CRAFT_ROCKET, flags = rocket ? 0 : UI_DISABLED;
    int defs[3], n = 0, i, k, live;
    float x = left_of(r), nx = x + 82.0f;
    char buf[20];
    uint32_t col = btn_col(flags);
    button(r, -1, NULL, flags);
    draw_sprite(SHEET_UI, SPR_UI_STAGE, x + 21.0f, r->y + r->h * 0.5f, 0.5f, 0.5f, 0.0f,
                1.0f, 1.0f, col, false);
    font_draw(x + 40.0f, r->y + r->h * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, "STAGE");
    draw_line(nx - 5.0f, r->y + 6.0f, nx - 5.0f, r->y + r->h - 6.0f, 1.0f, UI_PANEL_EDGE);
    if (!rocket) {
        font_draw(nx, r->y + r->h * 0.5f, 1.0f, UI_DIM, FONT_LEFT | FONT_VCENTER,
                  c && c->kind == CRAFT_ASTRONAUT ? "ON EVA" : "-");
        return;
    }
    live = craft_next_live_stage(c);   // a stage emptied by a separation is not shown
    if (live < 0) {
        font_draw(nx, r->y + 10.0f, 1.0f, UI_DIM, FONT_LEFT, "NO MORE");
        font_draw(nx, r->y + 22.0f, 1.0f, UI_DIM, FONT_LEFT, "STAGES");
        return;
    }
    snprintf(buf, sizeof buf, "NEXT %d", live + 1);
    font_draw(nx, r->y + 4.0f, 1.0f, UI_DIM, FONT_LEFT, buf);
    for (i = 0; i < c->nparts && n < 3; i++) {
        if (c->parts[i].stage != live || (c->parts[i].state & PS_DESTROYED)) continue;
        for (k = 0; k < n && defs[k] != c->parts[i].def; k++) {}
        if (k == n) defs[n++] = c->parts[i].def;
    }
    for (i = 0; i < n; i++)
        craftdraw_part_icon(defs[i], nx + (float)i * 22.0f, r->y + 14.0f, 20.0f, 23.0f);
}

// Icon (scaled sprite or picture fn) above a short label: SAS and RCS in row A.
static void draw_toggle_ab(const Rect *r, int sprite, const char *label, int flags) {
    uint32_t col = btn_col(flags);
    float cx = left_of(r) + r->w * 0.5f;
    button(r, -1, NULL, flags);
    if (sprite >= 0)
        draw_sprite(SHEET_UI, sprite, cx, r->y + 15.0f, 0.5f, 0.5f, 0.0f,
                    0.75f, 0.75f, col, false);
    else
        hud_rcs_icon(cx, r->y + 15.0f, col);
    font_draw(cx, r->y + 28.0f, 1.0f, col, FONT_CENTER, label);
}

static void draw_modes(const Craft *c) {
    int i;
    for (i = 0; i < SAS_MODE_COUNT; i++) {
        Rect r = mode_rect(i);
        int flags = !c ? UI_DISABLED : (c->sas && c->sasMode == i ? UI_ON : 0);
        float cx = left_of(&r) + r.w * 0.5f;
        button(&r, -1, NULL, flags);
        hud_mode_icon(i, cx, r.y + 15.0f, !c);
        font_draw(cx, r.y + 28.0f, 1.0f, btn_col(flags), FONT_CENTER,
                  flight_sas_name(i, 1));
    }
}

static void draw_control_tab(const Craft *c) {
    const World *w = &g_game.world;
    int rocket = c && c->kind == CRAFT_ROCKET, astro = c && c->kind == CRAFT_ASTRONAUT;
    int base = netplay_warp_base(w), waits = netplay_warp_waiting();   // multiplayer: asked for more than is in force
    char buf[24];
    button(&R_WARPDN, SPR_UI_WARP_DOWN, NULL, base > 0 ? 0 : UI_DISABLED);
    button(&R_WARPUP, SPR_UI_WARP_UP, NULL, base < world_warp_count - 1 ? 0 : UI_DISABLED);
    ffmt_warp(buf, (int)sizeof buf, w->warpIndex);
    font_draw(uiopt_mx(WARP_TEXT_X, 0.0f), 151.0f, 1.0f, waits ? UI_ACCENT : UI_DIM, FONT_CENTER, waits ? "WAIT" : "WARP");
    font_draw(uiopt_mx(WARP_TEXT_X, 0.0f), 163.0f, 1.0f, w->warpIndex ? UI_ACCENT : UI_TEXT, FONT_CENTER,
              w->warpIndex ? buf + 5 : "1x");  // "50x" without the "WARP " prefix
    button(&R_MAP, SPR_UI_MAP, "MAP", g_fl.mapOpen ? UI_ON : 0);
    button(&R_PAUSE, SPR_UI_PAUSE, g_game.online ? "MENU" : "PAUSE", 0);
    if (astro) {
        button(&R_BOARD, SPR_UI_BOARD, "BOARD", flight_board_near() ? 0 : UI_DISABLED);
        button(&R_FLAG, SPR_UI_FLAG, "FLAG", c->grounded ? 0 : UI_DISABLED);
    } else {
        int ok = rocket && c->crew > 0 ? 0 : UI_DISABLED;
        if (rocket && world_pod_count(c) > 1) {   // POD picks which pod the astronaut leaves from
            char pb[16];
            snprintf(pb, sizeof pb, "P%d", g_fl.evaPodSel % world_pod_count(c) + 1);
            button(&R_EVA2, SPR_UI_EVA, "EVA", ok);
            button(&R_POD, -1, pb, 0);
        } else {
            button(&R_EVA, SPR_UI_EVA, "EVA", ok);
        }
    }
    button(&R_VIEW, SPR_UI_ARROW_RIGHT, "VIEW", 0);
    button(&R_ZOUT, SPR_UI_ZOOM_OUT, "ZOOM", 0);
    button(&R_ZIN, SPR_UI_ZOOM_IN, "ZOOM", 0);
}

static void draw_systems_tab(const Craft *c) {
    HudSysItem it[HUD_SYS_MAX];
    int n, i;
    if (hud_xfer_draw(c)) return;   // TRANSFER FUEL submenu open
    n = hud_sys_list(c, it);
    if (n == 0) {
        font_draw(uiopt_mx(205.0f, 0.0f), 186.0f, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER,
                  c && c->kind == CRAFT_ASTRONAUT ? "ON EVA" : "NOTHING TO SWITCH");
        return;
    }
    for (i = 0; i < n; i++) {
        Rect r = sys_rect(i);
        int st = hud_sys_state(c, it[i].d->kind), flags = st ? UI_ON : 0;
        const char *label = it[i].d->name, *why;
        char fuel[16];
        if (st == 2) label = "ARMED";
        if (st == 3) label = "CUT";   // chute open: tapping it cuts it loose
        if (it[i].d->kind == PK_TANK) { hud_sys_fuel_label(c, fuel, (int)sizeof fuel); label = fuel; }
        why = st ? res_why(c, it[i].d->kind) : NULL;   // on but idle: say why, in red
        if (why) label = strlen(why) <= 9 ? why : "IDLE";
        if (it[i].d->icon >= 0) {
            button(&r, it[i].d->icon, label, flags);
            continue;
        }
        button(&r, -1, NULL, flags);   // the part's own picture above the label
        float x = left_of(&r);
        craftdraw_part_icon(it[i].def, x + 11.0f, r.y + 4.0f, r.w - 22.0f, 29.0f);
        font_draw(x + r.w * 0.5f, r.y + 37.0f, 1.0f, why ? UI_BAD : btn_col(flags), FONT_CENTER, label);
    }
}

void hud_bottom_draw(void) {
    const Craft *c = active();
    int rocket = c && c->kind == CRAFT_ROCKET;
    if (netteam_page()) { netteam_draw(); return; }
    if (undock_pick_open()) { undock_pick_draw(); return; }
    if (netplay_riding() >= 0) { netplay_ride_draw(); return; }
    draw_slider(c);
    draw_stage(c);
    draw_toggle_ab(&R_SAS, SPR_UI_SAS, "SAS", (c && c->sas) ? UI_ON : (c ? 0 : UI_DISABLED));
    draw_toggle_ab(&R_RCS, -1, "RCS", (rocket && c->rcsOn) ? UI_ON : (rocket ? 0 : UI_DISABLED));
    flight_abort_draw(left_of(&R_ABORT), R_ABORT.y, R_ABORT.w, R_ABORT.h);
    draw_modes(c);
    if (!netteam_ask_draw(left_of(&R_GAUGES), R_GAUGES.y, R_GAUGES.w, R_GAUGES.h))
        hud_draw_gauges(c, left_of(&R_GAUGES), R_GAUGES.y, R_GAUGES.w, R_GAUGES.h);
    if (g_game.online) {
        button(&R_TAB3[0], -1, "CONTROL", g_fl.bottomTab == 0 ? UI_ON : 0);
        button(&R_TAB3[1], -1, "SYSTEMS", g_fl.bottomTab == 1 ? UI_ON : 0);
        button(&R_TAB3[2], -1, "TEAM", 0);
    } else {
        button(&R_TAB[0], SPR_UI_PLAY, "CONTROL", g_fl.bottomTab == 0 ? UI_ON : 0);
        button(&R_TAB[1], SPR_UI_SETTINGS, "SYSTEMS", g_fl.bottomTab == 1 ? UI_ON : 0);
    }
    if (g_fl.bottomTab == 0) draw_control_tab(c);
    else draw_systems_tab(c);
}

#ifdef AUTOTEST
#include "../platform/autotest.h"
#include "../platform/log.h"
// `cmd fui`: the bottom-screen control state, for tools/emu/fui_*.txt.
static bool fui_cmd(const char *t) {
    const Craft *c = active();
    ResTotals r;
    HudSysItem it[HUD_SYS_MAX];
    int n, i;
    if (strcmp(t, "fui") != 0) return false;
    if (!c) { log_printf("fui: no craft tab=%d", g_fl.bottomTab); return true; }
    res_totals(c, &r);
    // log lines are cut at LOG_LINE_LEN (96): one short line per group
    log_printf("fui: tab=%d sas=%d sasMode=%d(%s) rcsOn=%d inv=%d", g_fl.bottomTab, c->sas,
               c->sasMode, flight_sas_name(c->sasMode, 0), c->rcsOn, g_game.settings.invertRotate);
    log_printf("fui: rcsX=%.2f rcsY=%.2f rot=%.2f thr=%.2f", (double)c->rcsX, (double)c->rcsY,
               (double)c->rotInput + 0.0, (double)c->throttle);
    log_printf("fui: fuel=%.0f/%.0f mono=%.0f/%.0f ore=%.0f/%.0f", (double)r.fuel, (double)r.fuelMax,
               (double)r.mono, (double)r.monoMax, (double)r.ore, (double)r.oreMax);
    log_printf("fui: ec=%.1f/%.0f in=%.2f out=%.2f", (double)r.ec, (double)r.ecMax, (double)r.ecIn,
               (double)r.ecOut);
    n = hud_sys_list(c, it);
    for (i = 0; i < n; i++) {
        const char *why = res_why(c, it[i].d->kind);
        log_printf("fui: sys %s=%d%s%s", it[i].d->name, hud_sys_state(c, it[i].d->kind),
                   why ? " " : "", why ? why : "");
    }
    return true;
}
__attribute__((constructor)) static void fui_hook(void) { autotest_set_cmd_handler(fui_cmd); }
#endif
