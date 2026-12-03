// debugmenu.c - DEBUG MENU: teleport the active craft to every body (orbit / land) and show
// a whole-planet picture. Reached from the flight pause menu once Settings > DEBUG MENU is ON.
// debug_teleport() is also what the autotest command `tp BODY orbit|land|view` calls.
#include <3ds.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "debugmenu.h"
#include "flight.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../render/planetdraw.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/world.h"
#include "../ui/ui.h"
#define PI_D 3.14159265358979323846
#define T_SPAWN 290.0f      // K, cold craft (same as a fresh launch)
#define SLOPE_OK 0.12       // tan of the steepest ground we will happily stand on (~7 degrees)

static int s_open, s_photo;   // menu up / whole-planet picture up (both only while paused)
static int s_body = BODY_EARTH, s_mode = DBG_ORBIT;
static int s_photoBody;   // body shown in the picture
static int s_autopilot;   // AUTOPILOT toggle: the map's NAVIGATE TO offers FLY HERE AUTOMATICALLY
static char s_msg[40];
static uint32_t s_msgCol;

// ---------- teleport ----------

static Craft *active_craft(void) {
    World *w = &g_game.world;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) return NULL;
    return &w->crafts[w->active];
}

// Direction (polar angle on the body) of the Sun: the sub-solar point, so everything is in daylight.
static double sun_angle(int body) {
    Vec2d d;
    if (body == BODY_SUN) return PI_D * 0.5;
    d = v2d_sub(body_pos(BODY_SUN, g_game.world.time), body_pos(body, g_game.world.time));
    return atan2(d.y, d.x);
}

// Height of a stable circular orbit above the mean radius: clear of the air and of the highest
// hills, and well inside the sphere of influence (Phobos / Deimos have a tiny one).
static double orbit_alt(int body) {
    const Body *b = &g_bodies[body];
    double a = b->atmoHeight * 1.15, t = b->terrainAmp * 1.6, alt;
    alt = a > t ? a : t;
    if (alt < 0.02 * b->radius) alt = 0.02 * b->radius;
    alt += 50.0;
    if (b->radius + alt > 0.5 * b->soi) alt = 0.5 * b->soi - b->radius;
    return alt;
}

// Lowest point of the craft below its centre of mass (local y; legs at their feet).
static float lowest_below_com(const Craft *c) {
    float lo = 1e9f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float y = p->y - g_parts[p->def].h * 0.5f;   // legs: the foot when it swings below the part
        if (g_parts[p->def].kind == PK_LEGS && part_leg_foot(p).y < y) y = part_leg_foot(p).y;
        if (y < lo) lo = y;
    }
    return c->com.y - lo;
}

// Lowest ground clearance (m, < 0 = in the ground) of every point collide.c tests: the 4
// corners of each intact part and each deployed leg's foot. r = craft centre - body centre.
static double min_clearance(const Craft *c, int body, Vec2d r) {
    double cs = cos(c->rot), sn = sin(c->rot), lo = 1e30;
    int i, k;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        Vec2f pts[5];
        float cx, cy, pw, ph;
        int np = 0;
        if (p->state & PS_DESTROYED) continue;
        part_rect(p, &cx, &cy, &pw, &ph);
        for (k = 0; k < 4; k++)
            pts[np++] = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * pw, cy + ((k & 2) ? 0.5f : -0.5f) * ph);
        if (g_parts[p->def].kind == PK_LEGS && p->anim > 0.01f) pts[np++] = part_leg_foot(p);
        for (k = 0; k < np; k++) {
            double lx = (double)pts[k].x - (double)c->com.x, ly = (double)pts[k].y - (double)c->com.y;
            Vec2d q = v2d_add(r, v2d(lx * cs - ly * sn, lx * sn + ly * cs));
            double cl = v2d_len(q) - (g_bodies[body].radius + terrain_height(body, atan2(q.y, q.x)));
            if (cl < lo) lo = cl;
        }
    }
    return lo;
}

// Steepest ground slope (tan) under the craft's footprint around polar angle ang.
static double footprint_slope(int body, double ang, double halfW) {
    double d = halfW / g_bodies[body].radius, s, worst = 0.0;
    int i;
    for (i = -1; i <= 1; i++) {
        terrain_height_slope(body, ang + d * (double)i, &s);
        s = fabs(s) / g_bodies[body].radius;
        if (s > worst) worst = s;
    }
    return worst;
}

// Clean state after any teleport, shared by every mode.
static void finish_move(Craft *c, int body, int landed) {
    World *w = &g_game.world;
    int i;
    c->soi = body;
    c->angv = 0.0;
    c->throttle = 0.0f;
    c->rotInput = 0.0f;
    c->evaWalkDir = 0;
    c->onRails = 0;
    c->parked = 0;
    c->grounded = 0;
    c->restFrames = landed ? 100000 : 0;   // landed: already at rest (no "LANDED" notice)
    c->needSplit = 0;
    c->thrustNow = 0.0f;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].temp = T_SPAWN;
        c->parts[i].heatFlux = 0.0f;
        c->parts[i].exposed = 0.0f;
    }
    w->warpIndex = 0;
    w->nevents = 0;
    g_game.savedTime = -1.0;   // the flight changed: leaving it must ask about saving
    g_fl.prevValid = 0;
    g_fl.gforce = 0.0f;
    g_fl.wasGrounded = 0;
    g_fl.destroyedT = -1.0f;
    flight_map_close();
    g_fl.jetTouch = 0;
    g_fl.camUid = 0;            // follow the active craft ...
    g_fl.camLastUid = 0;        // ... straight there: no slide across the system
    g_fl.camOff = v2d(0.0, 0.0);
    g_fl.activeUid = c->uid;
    flight_view_fit_zoom();
    g_fl.zoom = g_fl.zoomTarget;
    fx_clear();
    if (body_soi_at(c->pos, w->time) != body)
        log_printf("debug: WARNING soi mismatch: placed in %s, world says %s", g_bodies[body].name,
                   g_bodies[body_soi_at(c->pos, w->time)].name);
}

static void put_orbit(Craft *c, int body) {
    World *w = &g_game.world;
    double ang = sun_angle(body), R = g_bodies[body].radius + orbit_alt(body);
    double vt = sqrt(g_bodies[body].gm / R);
    Vec2d e = v2d(cos(ang), sin(ang)), t = v2d(-sin(ang), cos(ang));
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_scale(t, vt));
    c->rot = ang;   // nose along +tangent = prograde (counter-clockwise)
    finish_move(c, body, 0);
}

static int put_land(Craft *c, int body, char *msg, int msgLen) {
    World *w = &g_game.world;
    double base = sun_angle(body), best = base, bestS = 1e30, ang, s, h, win;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS) {   // legs out
            c->parts[i].state |= PS_ACTIVE;
            c->parts[i].anim = 1.0f;
        }
    craft_recompute(c);
    // flattest footprint within a window around the sub-solar point (still full daylight there)
    win = 0.06 + 4.0 * (double)c->halfExtent / g_bodies[body].radius;
    if (win > 0.5) win = 0.5;
    for (i = -80; i <= 80; i++) {
        ang = base + win * (double)i / 80.0;
        if (terrain_sea_at(body, ang)) continue;   // dry land only (Earth's sea)
        s = footprint_slope(body, ang, (double)c->halfExtent * 0.6);
        if (s < bestS) { bestS = s; best = ang; }
    }
    h = terrain_height(body, best);
    c->rot = best - PI_D * 0.5;   // nose straight up from the ground
    {
        // Lowest point exactly on the ground: a drop (even 2 cm) left contact for some frames,
        // which reset the rest count (a "LANDED" toast) and on Deimos (g 0.005) took ~3 s.
        Vec2d e = v2d(cos(best), sin(best));
        Vec2d r = v2d_scale(e, g_bodies[body].radius + h + (double)lowest_below_com(c));
        for (i = 0; i < 3; i++) r = v2d_sub(r, v2d_scale(e, min_clearance(c, body, r)));
        c->pos = v2d_add(body_pos(body, w->time), r);
    }
    c->vel = body_vel(body, w->time);
    finish_move(c, body, 1);
    log_printf("debug: land %s ang=%.4f slope=%.3f clear=%.5f", g_bodies[body].name, best, bestS,
               min_clearance(c, body, v2d_sub(c->pos, body_pos(body, w->time))));
    if (bestS > SLOPE_OK) snprintf(msg, (size_t)msgLen, "STEEP GROUND %.0f DEG", atan(bestS) * 180.0 / PI_D);
    return 0;
}

int debug_teleport(int body, int mode, char *msg, int msgLen) {
    Craft *c = active_craft();
    msg[0] = '\0';
    if (body < 0 || body >= BODY_COUNT) { snprintf(msg, (size_t)msgLen, "NO SUCH BODY"); return -1; }
    if (!c) { snprintf(msg, (size_t)msgLen, "NO ACTIVE CRAFT"); return -1; }
    if (mode == DBG_LAND && !g_bodies[body].hasSurface) {
        snprintf(msg, (size_t)msgLen, "NO SURFACE ON %s", g_bodies[body].name);
        return -1;
    }
    if (mode == DBG_LAND) put_land(c, body, msg, msgLen);
    else put_orbit(c, body);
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

#define LIST_X 6.0f
#define LIST_W 142.0f
#define LIST_Y 22.0f
#define LIST_H 16.0f
#define ACT_X 156.0f
#define ACT_W 158.0f
#define ACT_Y 24.0f
#define ACT_H 26.0f
#define ACT_GAP 4.0f
#define TOG_Y 114.0f        // AUTOPILOT toggle
#define TOG_W 77.0f
#define TOG_H 28.0f
#define BACK_Y 192.0f

static float act_y(int i) { return ACT_Y + (float)i * (ACT_H + ACT_GAP); }

static void set_msg(const char *m, uint32_t col) {
    snprintf(s_msg, sizeof s_msg, "%s", m);
    s_msgCol = col;
}

static void upper(char *dst, int n, const char *src) {
    int i;
    for (i = 0; i < n - 1 && src[i]; i++) dst[i] = (char)toupper((unsigned char)src[i]);
    dst[i] = '\0';
}

void debugmenu_open(void) {
    s_open = 1;
    s_photo = 0;
    s_msg[0] = '\0';
    if (active_craft()) s_body = active_craft()->soi;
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
    if (input_pressed(KEY_B) || ui_tap(ACT_X, BACK_Y, ACT_W, 34.0f)) { leave_to_pause(); return; }
    if (input_repeat(KEY_DDOWN, 20, 6)) s_body = (s_body + 1) % BODY_COUNT;
    if (input_repeat(KEY_DUP, 20, 6)) s_body = (s_body + BODY_COUNT - 1) % BODY_COUNT;
    if (input_pressed(KEY_DRIGHT)) s_mode = (s_mode + 1) % DBG_MODES;
    if (input_pressed(KEY_DLEFT)) s_mode = (s_mode + DBG_MODES - 1) % DBG_MODES;
    if (input_pressed(KEY_A)) { run_mode(s_mode); return; }
    for (i = 0; i < BODY_COUNT; i++)
        if (ui_tap(LIST_X, LIST_Y + (float)i * LIST_H, LIST_W, LIST_H)) { s_body = i; s_msg[0] = '\0'; }
    for (i = 0; i < DBG_MODES; i++)
        if (ui_tap(ACT_X, act_y(i), ACT_W, ACT_H)) { s_mode = i; run_mode(i); return; }
    if (ui_tap(ACT_X + TOG_W + 4.0f, TOG_Y, TOG_W, TOG_H)) {   // CLEAN DEBRIS: every debris craft
        char m[40];
        int n = world_clear_debris(&g_game.world);
        snprintf(m, sizeof m, n ? "CLEARED %d DEBRIS" : "NO DEBRIS TO CLEAR", n);
        set_msg(m, n ? UI_GOOD : UI_DIM);
    }
    if (ui_tap(ACT_X, TOG_Y, TOG_W, TOG_H)) {
        s_autopilot = !s_autopilot;
        set_msg(s_autopilot ? "MAP: FLY HERE OFFERED" : "AUTOPILOT OFF", UI_GOOD);
        log_printf("debug: autopilot %s", s_autopilot ? "on" : "off");
    }
}

// Two-line toggle: name on top, state below (accent when on).
static void toggle(float x, const char *name, const char *state, int on) {
    ui_button(x, TOG_Y, TOG_W, TOG_H, -1, NULL, on ? UI_ON : 0);
    font_draw(x + TOG_W * 0.5f, TOG_Y + 5.0f, 1.0f, UI_TEXT, FONT_CENTER, name);
    font_draw(x + TOG_W * 0.5f, TOG_Y + 16.0f, 1.0f, on ? UI_ACCENT : UI_DIM, FONT_CENTER, state);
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
               orbit_alt(s_body) / 1000.0);
    font_draw(200.0f, 150.0f, 1.0f, b->hasSurface ? UI_GOOD : UI_BAD, FONT_CENTER,
              b->hasSurface ? "HAS A SURFACE" : "NO SURFACE: ORBIT AND VIEW ONLY");
}

void debugmenu_draw_bottom(void) {
    int i;
    draw_rect(0.0f, 0.0f, (float)BOT_W, 240.0f, RGB(14, 16, 20));
    font_draw(LIST_X, 8.0f, 1.0f, UI_ACCENT, FONT_LEFT | FONT_VCENTER, "DEBUG: TELEPORT");
    for (i = 0; i < BODY_COUNT; i++) {
        float y = LIST_Y + (float)i * LIST_H;
        char nm[16];
        const Rgb8 *m = &g_bodies[i].mapColor;
        uint32_t col = i == s_body ? UI_ACCENT : UI_TEXT;
        upper(nm, (int)sizeof nm, g_bodies[i].name);
        draw_panel(LIST_X, y, LIST_W, LIST_H - 1.0f, i == s_body ? RGBA(84, 62, 34, 225) : UI_PANEL_FILL,
                   i == s_body ? UI_ACCENT : UI_PANEL_EDGE);
        draw_rect(LIST_X + 4.0f, y + 4.0f, 7.0f, 7.0f, RGB(m->r, m->g, m->b));
        font_draw(LIST_X + 16.0f, y + (LIST_H - 1.0f) * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, nm);
    }
    for (i = 0; i < DBG_MODES; i++) {
        int off = i == DBG_LAND && !g_bodies[s_body].hasSurface;
        ui_button(ACT_X, act_y(i), ACT_W, ACT_H, -1, NULL, (i == s_mode ? UI_ON : 0) | (off ? UI_DISABLED : 0));
        font_draw(ACT_X + ACT_W * 0.5f, act_y(i) + ACT_H * 0.5f, 1.0f,
                  off ? UI_DIM : (i == s_mode ? UI_ACCENT : UI_TEXT), FONT_CENTER | FONT_VCENTER | FONT_BIG,
                  k_modeName[i]);
    }
    toggle(ACT_X, "AUTOPILOT", s_autopilot ? "ON" : "OFF", s_autopilot);
    toggle(ACT_X + TOG_W + 4.0f, "CLEAN", "DEBRIS", 0);
    static const char *const k_help[3] = { "ORBIT: CIRCULAR, SUNLIT", "LAND: UPRIGHT, AT REST", "VIEW: WHOLE PLANET" };
    for (i = 0; i < 3; i++) font_draw(ACT_X, 145.0f + 10.0f * (float)i, 1.0f, UI_DIM, FONT_LEFT, k_help[i]);
    if (s_msg[0]) font_draw(ACT_X + ACT_W * 0.5f, 178.0f, 1.0f, s_msgCol, FONT_CENTER, s_msg);
    ui_button(ACT_X, BACK_Y, ACT_W, 34.0f, -1, NULL, 0);
    font_draw(ACT_X + ACT_W * 0.5f, BACK_Y + 17.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER | FONT_BIG, "BACK");
    font_draw(BOT_W - 4.0f, 232.0f, 1.0f, UI_DIM, FONT_RIGHT, "A GO  B BACK");
}

// ---------- whole-planet picture ----------

// The camera hangs above the planet (outside its air, so the sky is black) with the planet centred
// and sized to ~100 px radius; the Sun sits up-and-left. The craft shows as a marker.
void debugmenu_draw_photo(void) {
    const World *w = &g_game.world;
    const Body *b = &g_bodies[s_photoBody];
    Camera cam;
    double ext = b->radius + b->atmoHeight, D = 1.5 * b->radius + b->atmoHeight;
    double ang = sun_angle(s_photoBody) + 0.7;
    Vec2d bp = body_pos(s_photoBody, w->time), up = v2d(cos(ang), sin(ang));
    const Craft *c = active_craft();
    char nm[16];
    cam.scale = (float)(100.0 / ext);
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
