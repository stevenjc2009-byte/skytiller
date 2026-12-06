// flight_ap.c - the debug "FLY HERE AUTOMATICALLY" autopilot in the flight scene: the glue
// between sim/autopilot.h (which decides the controls) and the flight scene (keys, HUD).
// Started from the map (NAVIGATE TO: FLY HERE, LAND HERE; AUTO BURN; DOCK) when DEBUG MENU > AUTOPILOT is ON.
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight_ap.h"
#include "builder_logic.h"
#include "hud_layout.h"
#include "flight.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../sim/autopilot.h"
#include "../sim/bodies.h"
#include "../sim/orbit.h"
#include "../ui/ui.h"

#define AP_SHOW_AFTER 6.0     // s the last status stays up after the run ends
#define AP_STICK 0.25f        // circle pad deflection that counts as the player steering

static Autopilot s_ap;
static ApControl s_k;
static int s_target = -1, s_lastPhase = -1, s_node, s_dock, s_land;
static double s_endT = -1e9;  // wall time the run ended (status stays a few s)
static char s_status[48];

static const char *const k_phase[] = { "IDLE", "ASCENT", "PLAN", "WAIT", "BURN", "COAST",
                                       "MCC_SOLVE", "MCC_BURN", "CAPTURE", "DONE", "ABORT", "NODE", "DOCK", "LAND" };

static void upper(char *d, int n, const char *s) {
    int i;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    d[i] = '\0';
}

int flight_ap_running(void) { return ap_running(&s_ap); }
int flight_ap_target(void) { return ap_running(&s_ap) && !s_node && !s_land ? s_target : -1; }
int flight_ap_node(void) { return ap_running(&s_ap) && s_node; }
int flight_ap_dock(void) { return ap_running(&s_ap) && s_dock; }
int flight_ap_land(void) { return ap_running(&s_ap) && s_land; }
const char *flight_ap_status(void) { return s_status; }

int flight_ap_start(World *w, int body) {
    char nm[16], buf[48];
    s_lastPhase = -1;
    s_endT = -1e9;
    if (!ap_start(&s_ap, w, body)) {
        snprintf(buf, sizeof buf, "AUTOPILOT: %s", s_ap.why);
        flight_msg(buf, UI_BAD);
        log_printf("ap: refused target=%d why='%s'", body, s_ap.why);
        s_ap.phase = AP_IDLE;
        return 0;
    }
    s_target = body;
    s_node = s_dock = s_land = 0;
    upper(nm, (int)sizeof nm, g_bodies[body].name);
    snprintf(s_status, sizeof s_status, "STARTING");
    snprintf(buf, sizeof buf, "AUTOPILOT: FLYING TO %s", nm);
    flight_msg(buf, UI_GOOD);
    log_printf("ap: start target=%s t=%.1f", g_bodies[body].name, w->time);
    return 1;
}

int flight_ap_start_nodes(World *w, const MnvBurn *list, int n) {
    char buf[48];
    s_lastPhase = -1;
    s_endT = -1e9;
    if (!ap_start_nodes(&s_ap, w, list, n)) {
        snprintf(buf, sizeof buf, "AUTOPILOT: %s", s_ap.why);
        flight_msg(buf, UI_BAD);
        log_printf("ap: node refused why='%s'", s_ap.why);
        s_ap.phase = AP_IDLE;
        return 0;
    }
    s_target = -1;
    s_node = 1;
    s_dock = s_land = 0;
    snprintf(s_status, sizeof s_status, "STARTING");
    flight_msg(s_ap.nNodes > 1 ? "AUTOPILOT: FLYING THE NODES" : "AUTOPILOT: FLYING THE NODE", UI_GOOD);
    log_printf("ap: start node t_in=%.0f dv=%.1f t=%.1f n=%d", s_ap.tm - w->time, s_ap.dvPlanned, w->time, s_ap.nNodes);
    return 1;
}

int flight_ap_start_dock(World *w, int bIdx) {
    char buf[48];
    s_lastPhase = -1;
    s_endT = -1e9;
    if (!ap_start_dock(&s_ap, w, bIdx)) {
        snprintf(buf, sizeof buf, "AUTOPILOT: %s", s_ap.why);
        flight_msg(buf, UI_BAD);
        log_printf("ap: dock refused why='%s'", s_ap.why);
        s_ap.phase = AP_IDLE;
        return 0;
    }
    s_target = -1;
    s_node = s_land = 0;
    s_dock = 1;
    snprintf(s_status, sizeof s_status, "STARTING");
    flight_msg("AUTOPILOT: DOCKING", UI_GOOD);
    log_printf("ap: start dock b=%d t=%.1f", bIdx, w->time);
    return 1;
}

int flight_ap_start_land(World *w) {
    char nm[16], buf[48];
    s_lastPhase = -1;
    s_endT = -1e9;
    if (!ap_start_land(&s_ap, w)) {
        snprintf(buf, sizeof buf, "AUTOPILOT: %s", s_ap.why);
        flight_msg(buf, UI_BAD);
        log_printf("ap: land refused why='%s'", s_ap.why);
        s_ap.phase = AP_IDLE;
        return 0;
    }
    s_target = s_ap.target;
    s_node = s_dock = 0;
    s_land = 1;
    upper(nm, (int)sizeof nm, g_bodies[s_target].name);
    snprintf(s_status, sizeof s_status, "STARTING");
    snprintf(buf, sizeof buf, "AUTOPILOT: LANDING ON %s", nm);
    flight_msg(buf, UI_GOOD);
    log_printf("ap: start land %s t=%.1f", g_bodies[s_target].name, w->time);
    return 1;
}

void flight_ap_stop(int toast) {
    if (!ap_running(&s_ap)) return;
    ap_stop(&s_ap);
    s_endT = -1e9;   // the player took over: no status left up
    if (toast) flight_msg("AUTOPILOT OFF", UI_ACCENT);
    log_printf(toast ? "ap: stopped by the player" : "ap: stopped (flight left or reset)");
}

int flight_ap_check_input(int mapOpen, float px, float py) {
    const World *w = &g_game.world;
    const Craft *c;
    u32 keys = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT;
    int used;
    if (!ap_running(&s_ap)) return 0;
    if (mapOpen) return 1;   // the map leaves the ship alone
    c = w->active >= 0 && w->active < WORLD_MAX_CRAFTS ? &w->crafts[w->active] : NULL;
    if (c && c->rcsOn) keys |= KEY_L | KEY_R;   // L / R turn the nose with RCS on
    used = input_pressed(keys) || fabsf(px) > AP_STICK || fabsf(py) > AP_STICK ||
           input_touch_down();   // the flight bottom screen is the control panel
    if (used) flight_ap_stop(1);
    return ap_running(&s_ap);
}

void flight_ap_step(World *w, float dt) {
    const Craft *c;
    if (!ap_running(&s_ap)) return;
    ap_update(&s_ap, w, (double)dt, &s_k);
    ap_apply(w, &s_k);
    snprintf(s_status, sizeof s_status, "%s", s_k.status);
    if ((int)s_ap.phase != s_lastPhase) {
        s_lastPhase = (int)s_ap.phase;
        c = w->active >= 0 ? &w->crafts[w->active] : NULL;
        log_printf("ap: phase %s '%s' t=%.0f soi=%s", k_phase[s_lastPhase], s_k.status, w->time,
                   c ? g_bodies[c->soi].name : "-");
    }
    if (s_k.done || s_k.failed) {
        s_endT = timing_seconds();
        flight_msg(s_k.status, s_k.done ? UI_GOOD : UI_BAD);
        log_printf("ap: %s '%s' dv used %.0f planned %.0f t=%.0f", s_k.done ? "DONE" : "ABORT", s_k.status,
                   s_ap.dvUsed, s_ap.dvPlanned, w->time);
    }
}

int flight_ap_status_shown(void) {
    return ap_running(&s_ap) || timing_seconds() - s_endT <= AP_SHOW_AFTER;
}

void flight_ap_draw_status(float y) {
    char nm[16], head[32], line[2][32];
    const char *s = s_status;
    int n = 0, running = ap_running(&s_ap);
    float h;
    if (!flight_ap_status_shown()) return;
    // the status in at most two lines of 21 characters (the panel is 136 px)
    while (*s && n < 2) {
        const char *rest;
        int cut = bl_wrap(s, 21, &rest);   // the last line is never one word alone
        snprintf(line[n++], sizeof line[0], "%.*s", cut, s);
        s = rest;
    }
    upper(nm, (int)sizeof nm, g_bodies[s_target >= 0 ? s_target : 0].name);
    snprintf(head, sizeof head, "AUTOPILOT > %s", s_land ? "LAND" : s_dock ? "DOCK" : s_node ? "NODE" : nm);
    h = 16.0f + 10.0f * (float)n;
    ui_panel((float)HUD_AP_X, y, (float)HUD_AP_W, h);
    font_draw(9.0f, y + 4.0f, 1.0f, running ? UI_ACCENT : UI_DIM, FONT_LEFT, head);
    if (n > 0) font_draw(9.0f, y + 15.0f, 1.0f, s_ap.phase == AP_ABORT ? UI_BAD : UI_TEXT, FONT_LEFT, line[0]);
    if (n > 1) font_draw(9.0f, y + 25.0f, 1.0f, s_ap.phase == AP_ABORT ? UI_BAD : UI_TEXT, FONT_LEFT, line[1]);
}

void flight_ap_log_state(const World *w) {
    const Craft *c = w->active >= 0 && w->active < WORLD_MAX_CRAFTS && w->crafts[w->active].alive
                   ? &w->crafts[w->active] : NULL;
    Orbit o;
    double R, pe = -1.0, apo = -1.0;
    if (c) {
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time)), v = v2d_sub(c->vel, body_vel(c->soi, w->time));
        R = g_bodies[c->soi].radius;
        if (orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, r, v, w->time) == 0) {
            pe = o.rp - R;
            apo = isfinite(o.ra) ? o.ra - R : -1.0;
        }
    }
    log_printf("apstate: phase=%s status='%s' target=%s soi=%s pe=%.0f ap=%.0f warp=%d thr=%.2f t=%.0f",
               k_phase[s_ap.phase], s_status, s_land ? "land" : s_dock ? "dock" : s_node ? "node" : s_target >= 0 ? g_bodies[s_target].name : "-",
               c ? g_bodies[c->soi].name : "-", pe, apo, w->warpIndex, c ? (double)c->throttle : 0.0, w->time);
}
