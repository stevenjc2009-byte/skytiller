// debugmenu.c - DEBUG MENU: teleport the active craft to every body (orbit / land) and show
// a whole-planet picture. Reached from the flight pause menu once Settings > DEBUG MENU is ON.
// debug_teleport() is also what the autotest command `tp BODY orbit|land|view` calls.
#include <3ds.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "debugmenu.h"
#include "debugmenu_int.h"
#include "debugmenu_msg.h"
#include "debugmenu_sel.h"
#include "debugmenu_net.h"
#include "flight.h"
#include "netgame.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../net/ngteam.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../render/planetdraw.h"
#include "../render/rings.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/world.h"
#include "../ui/ui.h"
#include "../core/uiopt.h"

static int s_open, s_photo;   // menu up / whole-planet picture up (both only while paused)
static int s_body = BODY_EARTH, s_mode = DBG_ORBIT;
_Static_assert((int)DBG_ORBIT == (int)DBGS_ORBIT && (int)DBG_LAND == (int)DBGS_LAND && (int)DBG_VIEW == (int)DBGS_VIEW && (int)DBG_MODES == (int)DBGS_MODES,
               "debugmenu_sel.h mirrors the DBG_* modes");
static int s_photoBody;   // body shown in the picture
static int s_autopilot;   // AUTOPILOT toggle: the map's NAVIGATE TO offers FLY HERE AUTOMATICALLY
static char s_msg[40];
static int s_clearAsk;   // CLEAR ALL DEBRIS asked "CLEAR n DEBRIS?": n, 0 = not asked (any other tap cancels)
static uint32_t s_msgCol;

// What the session looks like to the debug commands (debugmenu_net.h decides what is allowed there).
static DbgNet net_ctx(void) {
    DbgNet n = { g_game.online, 0, 0 };
    const NetSync *s = g_game.online ? netgame_sync() : NULL;
    if (s) {
        const NetRace *q = netsync_race(s);
        NetStatus st;
        int me;
        netgame_status(&st);
        me = st.state == NS_ON ? st.player : 0;
        n.railsLocked = netgame_engines_locked();
        n.raceMine = ng_race_mine(q, me);
    }
    return n;
}

static const char *refusal(int cmd, int turningOn) {
    DbgNet n = net_ctx();
    return dbg_refusal(&g_game.world, cmd, turningOn, &n);
}

int debug_teleport(int body, int mode, char *msg, int msgLen) {
    Craft *c = debug_active_craft();
    msg[0] = '\0';
    if (body < 0 || body >= BODY_COUNT) { snprintf(msg, (size_t)msgLen, "NO SUCH BODY"); return -1; }
    if (!c) { snprintf(msg, (size_t)msgLen, "NO ACTIVE CRAFT"); return -1; }
    {   // multiplayer: not another player's craft, not in rails warp or my race; the reason goes on the screen
        const char *why = refusal(DBGC_TELEPORT, 0);
        if (why) { snprintf(msg, (size_t)msgLen, "%s", why); return -1; }
    }
    if (mode == DBG_LAND && !g_bodies[body].hasSurface) {
        snprintf(msg, (size_t)msgLen, "NO SURFACE ON %s", g_bodies[body].name);
        return -1;
    }
    if (mode == DBG_LAND) debug_put_land(c, body, msg, msgLen);
    else debug_put_orbit(c, body);
    s_open = 0;
    s_photo = 0;
    g_fl.paused = 0;
    g_fl.heldMask = input_held();   // a key still down from the menu must not fly the craft
    if (mode == DBG_VIEW) {
        s_photo = 1;
        s_photoBody = body;
        g_fl.paused = 1;            // the picture holds still until B / START
    }
    log_printf("debug: teleport %s %s soi=%s", g_bodies[body].name,
               mode == DBG_LAND ? "land" : mode == DBG_VIEW ? "view" : "orbit", g_bodies[c->soi].name);
    return 0;
}

// ---------- menu ----------

static const char *const k_modeName[DBG_MODES] = { "ORBIT", "LAND", "VIEW" };

#define PI_D 3.14159265358979323846
#define LIST_X 6.0f
#define LIST_W 71.0f         // two columns of LIST_ROWS bodies
#define LIST_Y 22.0f
#define LIST_H 23.0f
#define LIST_ROWS 9
_Static_assert(BODY_COUNT <= 2 * LIST_ROWS && 22 + 23 * LIST_ROWS <= 232, "the body list does not fit the screen");
#define ACT_X uiopt_mx(156.0f, ACT_W)   // left-handed: actions on the left, bodies on the right
#define ACT_W 158.0f
#define ACT_Y 24.0f
#define ACT_H 24.0f
#define ACT_GAP 3.0f
#define TOG_Y 106.0f        // AUTOPILOT / CLEAR ALL DEBRIS
#define TOG2_Y 135.0f       // FUEL / HEAT (my own craft only, off at start, not saved)
#define TOG_W 77.0f
#define TOG_H 26.0f
#define HELP_Y 164.0f
#define MSG_Y 191.0f
#define BACK_Y 200.0f
#define BACK_H 28.0f

static float list_x(int i) { return uiopt_mx(LIST_X, 2.0f * LIST_W + 1.0f) + (float)(i / LIST_ROWS) * (LIST_W + 1.0f); }
static float list_y(int i) { return LIST_Y + (float)(i % LIST_ROWS) * LIST_H; }
static float act_y(int i) { return ACT_Y + (float)i * (ACT_H + ACT_GAP); }

static void set_msg(const char *m, uint32_t col) {
    snprintf(s_msg, sizeof s_msg, "%s", m);
    s_msgCol = col;
    s_clearAsk = 0;
}

static void upper(char *dst, int n, const char *src) {
    int i;
    for (i = 0; i < n - 1 && src[i]; i++) dst[i] = (char)toupper((unsigned char)src[i]);
    dst[i] = '\0';
}

// The picked body; the picked mode moves off LAND when this body has no surface (LAND is greyed there).
static void set_body(int b) {
    s_body = b;
    s_mode = dbgs_fix_mode(s_mode, g_bodies[b].hasSurface);
}

void debugmenu_open(void) {
    s_open = 1;
    s_photo = 0;
    s_msg[0] = '\0';
    s_clearAsk = 0;
    if (debug_active_craft()) set_body(debug_active_craft()->soi);
    log_printf("debug: menu open");
}

void debugmenu_close(void) { s_open = s_photo = 0; }
int debugmenu_autopilot(void) { return s_autopilot; }
void debugmenu_set_autopilot(int on) { s_autopilot = on ? 1 : 0; }
int debugmenu_active(void) { return g_fl.paused && (s_open || s_photo); }
int debugmenu_photo(void) { return g_fl.paused && s_photo; }

static void leave_to_pause(void) { s_open = s_photo = 0; }   // the pause menu is back

static void run_mode(int mode) {
    char m[40];
    s_mode = mode;
    if (debug_teleport(s_body, mode, m, (int)sizeof m) != 0) { set_msg(m, UI_BAD); return; }
    if (m[0]) flight_msg(m, UI_ACCENT);
    else {
        char nm[16], buf[40];
        upper(nm, (int)sizeof nm, g_bodies[s_body].name);
        snprintf(buf, sizeof buf, "%s: %s", nm, k_modeName[mode]);
        flight_msg(buf, UI_GOOD);
    }
    if (mode == DBG_VIEW) s_open = 1;   // B in the picture returns to this list
}

void debugmenu_update(void) {
    int i;
    if (s_photo) {
        if (input_pressed(KEY_B | KEY_A | KEY_START) || input_touch_up()) {
            s_photo = 0;
            if (!s_open) { g_fl.paused = 0; g_fl.heldMask = input_held(); }
        }
        return;
    }
    if (input_pressed(KEY_START)) { leave_to_pause(); g_fl.paused = 0; g_fl.heldMask = input_held(); return; }
    if (input_pressed(KEY_B) || ui_tap(ACT_X, BACK_Y, ACT_W, BACK_H)) { leave_to_pause(); return; }
    if (input_repeat(KEY_DDOWN, 20, 6)) set_body((s_body + 1) % BODY_COUNT);
    if (input_repeat(KEY_DUP, 20, 6)) set_body((s_body + BODY_COUNT - 1) % BODY_COUNT);
    if (input_pressed(KEY_DRIGHT)) s_mode = dbgs_step_mode(s_mode, 1, g_bodies[s_body].hasSurface);
    if (input_pressed(KEY_DLEFT)) s_mode = dbgs_step_mode(s_mode, -1, g_bodies[s_body].hasSurface);
    if (input_pressed(KEY_A)) { run_mode(s_mode); return; }
    for (i = 0; i < BODY_COUNT; i++)
        if (ui_tap(list_x(i), list_y(i), LIST_W, LIST_H)) { set_body(i); s_msg[0] = '\0'; s_clearAsk = 0; }
    for (i = 0; i < DBG_MODES; i++)
        if (ui_tap(ACT_X, act_y(i), ACT_W, ACT_H)) { s_mode = i; run_mode(i); return; }
    if (ui_tap(ACT_X + TOG_W + 4.0f, TOG_Y, TOG_W, TOG_H)) {   // CLEAR ALL DEBRIS: asks with the count, the next tap takes
        char m[40];
        int tally[DC_COUNT], n = dbg_debris_tally(&g_game.world, tally), asked = s_clearAsk;
        if (n > 0 && asked != n) {   // first tap, or the count changed since: ask again
            snprintf(m, sizeof m, "CLEAR %d DEBRIS? TAP AGAIN", n);
            set_msg(m, UI_ACCENT);
            s_clearAsk = n;
        } else {
            n = n > 0 ? dbg_clear_debris(&g_game.world) : 0;   // my own debris only, never another player's, never KEEP
            snprintf(m, sizeof m, n ? "CLEARED %d DEBRIS" : "NO DEBRIS TO CLEAR", n);
            set_msg(m, n ? UI_GOOD : UI_DIM);
            if (n) log_printf("debug: cleared %d debris", n);
        }
    }
    if (ui_tap(ACT_X, TOG_Y, TOG_W, TOG_H)) {
        s_autopilot = !s_autopilot;
        set_msg(s_autopilot ? "MAP: FLY HERE OFFERED" : "AUTOPILOT OFF", UI_GOOD);
        log_printf("debug: autopilot %s", s_autopilot ? "on" : "off");
    }
    for (i = 0; i < 2; i++)   // FUEL: INFINITE / HEAT: NO DAMAGE
        if (ui_tap(ACT_X + (float)i * (TOG_W + 4.0f), TOG2_Y, TOG_W, TOG_H)) {
            int bit = i ? CHEAT_HEAT : CHEAT_FUEL, on;
            const char *why = refusal(i ? DBGC_HEAT : DBGC_FUEL, !(g_game.world.dbgCheat & bit));
            if (why) { set_msg(why, UI_BAD); continue; }
            g_game.world.dbgCheat ^= bit;
            on = (g_game.world.dbgCheat & bit) != 0;
            set_msg(i ? (on ? "HEAT DOES NO DAMAGE" : "HEAT DAMAGE ON") : (on ? "FUEL NEVER RUNS OUT" : "FUEL RUNS OUT"), UI_GOOD);
            log_printf("debug: %s %s", i ? "no heat damage" : "infinite fuel", on ? "on" : "off");
        }
}

// Two-line toggle: name on top, state below (accent when on).
static void toggle(float x, float y, const char *name, const char *state, int on) {
    ui_button(x, y, TOG_W, TOG_H, -1, NULL, on ? UI_ON : 0);
    font_draw(x + TOG_W * 0.5f, y + 4.0f, 1.0f, UI_TEXT, FONT_CENTER, name);
    font_draw(x + TOG_W * 0.5f, y + 14.0f, 1.0f, on ? UI_ACCENT : UI_DIM, FONT_CENTER, state);
}

void debugmenu_draw_top(void) {
    const Body *b = &g_bodies[s_body];
    char nm[16];
    upper(nm, (int)sizeof nm, b->name);
    draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, RGBA(0, 0, 0, 120));
    ui_panel(70.0f, 70.0f, 260.0f, 100.0f);
    font_draw(200.0f, 80.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, "DEBUG MENU");
    font_drawf(200.0f, 102.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "%s", nm);
    font_drawf(200.0f, 124.0f, 1.0f, UI_DIM, FONT_CENTER, "RADIUS %.0f KM  GRAVITY %.2f G", b->radius / 1000.0,
               body_surface_g(s_body) / 9.81);
    font_drawf(200.0f, 136.0f, 1.0f, UI_DIM, FONT_CENTER, "AIR %.0f KM  ORBIT %.0f KM UP", b->atmoHeight / 1000.0,
               debug_orbit_alt(s_body) / 1000.0);
    font_draw(200.0f, 150.0f, 1.0f, b->hasSurface ? UI_GOOD : UI_BAD, FONT_CENTER,
              b->hasSurface ? "HAS A SURFACE" : "NO SURFACE: ORBIT AND VIEW ONLY");
    if (g_game.online) font_draw(200.0f, 160.0f, 1.0f, UI_DIM, FONT_CENTER, "ONLINE: YOUR CRAFTS ONLY");
}

void debugmenu_draw_bottom(void) {
    int i;
    draw_rect(0.0f, 0.0f, (float)BOT_W, 240.0f, RGB(14, 16, 20));
    font_draw(list_x(0), 8.0f, 1.0f, UI_ACCENT, FONT_LEFT | FONT_VCENTER, "DEBUG: TELEPORT");
    const char *teleWhy = refusal(DBGC_TELEPORT, 0);   // online: why teleporting is off right now (shown below)
    for (i = 0; i < BODY_COUNT; i++) {
        float x = list_x(i), y = list_y(i), cy = y + (LIST_H - 1.0f) * 0.5f;
        char nm[16];
        const Rgb8 *m = &g_bodies[i].mapColor;
        uint32_t col = i == s_body ? UI_ACCENT : UI_TEXT;
        upper(nm, (int)sizeof nm, g_bodies[i].name);
        int look = dbgs_row_look(i == s_body, ui_touching(x, y, LIST_W, LIST_H));   // picked > finger down > plain (as ui_button)
        draw_panel(x, y, LIST_W, LIST_H - 1.0f, look == 2 ? RGBA(84, 62, 34, 225) : look == 1 ? RGBA(70, 78, 88, 230) : UI_PANEL_FILL,
                   look == 2 ? UI_ACCENT : UI_PANEL_EDGE);
        draw_rect(x + 4.0f, cy - 3.5f, 7.0f, 7.0f, RGB(m->r, m->g, m->b));
        font_draw(x + 15.0f, cy, 1.0f, col, FONT_LEFT | FONT_VCENTER, nm);
    }
    for (i = 0; i < DBG_MODES; i++) {
        int off = (i == DBG_LAND && !g_bodies[s_body].hasSurface) || teleWhy;
        int lit = i == s_mode && !off;   // a greyed button is never also drawn as the picked one
        ui_button(ACT_X, act_y(i), ACT_W, ACT_H, -1, NULL, (lit ? UI_ON : 0) | (off ? UI_DISABLED : 0));
        font_draw(ACT_X + ACT_W * 0.5f, act_y(i) + ACT_H * 0.5f, 1.0f,
                  off ? UI_DIM : (lit ? UI_ACCENT : UI_TEXT), FONT_CENTER | FONT_VCENTER | FONT_BIG,
                  k_modeName[i]);
    }
    int ch = g_game.world.dbgCheat;
    toggle(ACT_X, TOG_Y, "AUTOPILOT", s_autopilot ? "ON" : "OFF", s_autopilot);
    if (s_clearAsk) {
        char nm[12];
        snprintf(nm, sizeof nm, "CLEAR %d?", s_clearAsk);
        toggle(ACT_X + TOG_W + 4.0f, TOG_Y, nm, "TAP AGAIN", 1);
    } else toggle(ACT_X + TOG_W + 4.0f, TOG_Y, "CLEAR ALL", "DEBRIS", 0);
    toggle(ACT_X, TOG2_Y, "FUEL", ch & CHEAT_FUEL ? "INFINITE" : "NORMAL", ch & CHEAT_FUEL);
    toggle(ACT_X + TOG_W + 4.0f, TOG2_Y, "HEAT", ch & CHEAT_HEAT ? "NO DAMAGE" : "NORMAL", ch & CHEAT_HEAT);
    static const char *const k_help[3] = { "ORBIT: CIRCULAR, SUNLIT", "LAND: UPRIGHT, AT REST", "VIEW: WHOLE PLANET" };
    char shown[64];   // the message, broken in two when it is wider than the button column (dbgm_wrap)
    const char *txt = s_msg[0] ? s_msg : teleWhy;
    int lines = txt ? dbgm_wrap(shown, (int)sizeof shown, txt, (int)(ACT_W / 6.0f)) : 0;
    for (i = 0; i < (lines > 1 ? 2 : 3); i++) font_draw(ACT_X, HELP_Y + 9.0f * (float)i, 1.0f, UI_DIM, FONT_LEFT, k_help[i]);
    if (lines) font_draw(ACT_X + ACT_W * 0.5f, MSG_Y - 9.0f * (float)(lines - 1), 1.0f, s_msg[0] ? s_msgCol : UI_BAD, FONT_CENTER, shown);
    ui_button(ACT_X, BACK_Y, ACT_W, BACK_H, -1, NULL, 0);
    font_draw(ACT_X + ACT_W * 0.5f, BACK_Y + BACK_H * 0.5f, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "BACK");
    font_draw(uiopt_left() ? 4.0f : BOT_W - 4.0f, 232.0f, 1.0f, UI_DIM, uiopt_left() ? FONT_LEFT : FONT_RIGHT,
              "A GO  B BACK");
}

// ---------- whole-planet picture ----------

// The camera hangs above the planet (outside its air, so the sky is black) with the planet centred
// and sized to ~100 px radius; the Sun sits up-and-left. The craft shows as a marker.
void debugmenu_draw_photo(void) {
    const World *w = &g_game.world;
    const Body *b = &g_bodies[s_photoBody];
    Camera cam;
    double ext = b->radius + b->atmoHeight, D = 1.5 * b->radius + b->atmoHeight;
    double ang = debug_sun_angle(s_photoBody) + 0.7, rings = rings_outer(s_photoBody);
    Vec2d bp = body_pos(s_photoBody, w->time), up;
    const Craft *c = debug_active_craft();
    char nm[16];
    if (rings > 0.0) ang = PI_D * 0.5;   // rings lie level, edge to edge
    cam.scale = (float)(rings > 0.0 ? 180.0 / rings : 100.0 / ext);
    up = v2d(cos(ang), sin(ang));
    cam.pos = v2d_add(bp, v2d_scale(up, D));
    cam.rot = (float)(ang - PI_D * 0.5);
    cam.cx = TOP_W * 0.5f;
    cam.cy = TOP_H * 0.5f - (float)(D * (double)cam.scale);   // the planet centre lands mid-screen
    planetdraw_world(&cam, w->time, s_photoBody, (float)TOP_W, (float)TOP_H);
    if (c && c->soi == s_photoBody) {
        Vec2f p = camera_to_screen(&cam, c->pos);
        draw_circle(p.x, p.y, 3.0f, RGBA(0, 0, 0, 200));
        draw_circle(p.x, p.y, 2.0f, UI_ACCENT);
    }
    upper(nm, (int)sizeof nm, b->name);
    font_draw(6.0f, 6.0f, 1.0f, UI_DIM, FONT_LEFT, nm);
}
