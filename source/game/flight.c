// flight.c - the in-flight scene: per-step controls, world step, events, and the
// draw dispatch (flight view / map view / pause overlay). Actions: flight_act.c,
// camera + world: flight_view.c, HUD: hud.c + hud_bottom.c.
#include <3ds.h>
#include <math.h>
#include <string.h>
#include "flight.h"
#include "flight_ap.h"
#include "flight_fmt.h"
#include "debugmenu.h"
#include "scene.h"
#include "mapview.h"
#include "worldsave.h"
#include "../gfx/draw.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../render/fx.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#pragma weak mapview_update
#pragma weak mapview_draw_top
#pragma weak mapview_draw_bottom
#pragma weak mapview_fly_request
#pragma weak mapview_node_request

FlightState g_fl;

void flight_msg(const char *text, uint32_t col) {
    int i, slot = -1;
    for (i = 0; i < FLIGHT_MSGS; i++)  // same text already showing: just refresh it
        if (g_fl.msg[i].t > 0.0f && strcmp(g_fl.msg[i].text, text) == 0) slot = i;
    if (slot < 0) {
        for (i = FLIGHT_MSGS - 1; i > 0; i--) g_fl.msg[i] = g_fl.msg[i - 1];
        slot = 0;
    }
    strncpy(g_fl.msg[slot].text, text, sizeof g_fl.msg[slot].text - 1);
    g_fl.msg[slot].text[sizeof g_fl.msg[slot].text - 1] = 0;
    g_fl.msg[slot].t = 3.0f;
    g_fl.msg[slot].col = col;
}

void flight_msg_drop(const char *text) {
    int i, n = 0;
    for (i = 0; i < FLIGHT_MSGS; i++)
        if (!(g_fl.msg[i].t > 0.0f && strcmp(g_fl.msg[i].text, text) == 0)) g_fl.msg[n++] = g_fl.msg[i];
    for (; n < FLIGHT_MSGS; n++) g_fl.msg[n].t = 0.0f;
}

int flight_active_ok(void) {
    const World *w = &g_game.world;
    const Craft *c;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return 0;
    c = &w->crafts[w->active];
    return c->alive && !c->destroyedFlag && c->kind != CRAFT_DEBRIS;
}

void flight_reset_state(void) {
    World *w = &g_game.world;
    flight_ap_stop(0);
    memset(&g_fl, 0, sizeof g_fl);
    camera_init(&g_fl.cam, TOP_W * 0.5f, TOP_H * 0.5f);
    g_fl.destroyedT = -1.0f;
    g_fl.stagedNum = -1;
    if (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) {
        g_fl.activeUid = w->crafts[w->active].uid;
        g_fl.wasGrounded = w->crafts[w->active].grounded;
    }
    flight_view_fit_zoom();
    flight_autosave_reset();
    g_fl.zoom = g_fl.zoomTarget;
    g_fl.heldMask = input_held();   // the key that launched / loaded must not fly the rocket
}

// Held this step, and pressed since flight started (not left over from a menu).
static int fl_held(uint32_t key) {
    return input_is_held(key) && !(g_fl.heldMask & key);
}

static void flight_enter(void *arg) {
    char msg[48];
    (void)arg;
    if (!g_game.flightActive && game_launch(msg, (int)sizeof msg) != 0) {
        log_printf("flight: cannot launch: %s", msg);
        scene_set_by_name("builder", NULL);
        return;
    }
    flight_reset_state();
    gfx_set_clear_colors(COL_BLACK, RGB(14, 16, 20));
    log_printf("flight: enter craft '%s' active=%d", flight_active_ok() ?
               g_game.world.crafts[g_game.world.active].name : "-", g_game.world.active);
    worldsave_prefetch_slots();   // slot states read off the frame: the first SAVE opens no files
}

static void flight_leave(void) {
    flight_ap_stop(0);
    debugmenu_close();
    g_fl.mapOpen = 0;
    g_fl.paused = 0;
}

// Log line when the RCS translate input changes (emulator scripts check it).
static void flight_log_rcs(const Craft *c) {
    static int lastX = 0, lastY = 0;
    int qx = (int)(c->rcsX * 4.0f), qy = (int)(c->rcsY * 4.0f);   // quarter steps
    if (qx == lastX && qy == lastY) return;
    lastX = qx;
    lastY = qy;
    log_printf("flight: rcs translate x=%.2f y=%.2f", (double)c->rcsX, (double)c->rcsY);
}

// Keys (and the circle pad) for one fixed step. Key map: see the top of hud_bottom.c.
static void flight_controls(float dt) {
    World *w = &g_game.world;
    Craft *c = flight_active_ok() ? &w->crafts[w->active] : NULL;
    g_fl.heldMask &= input_held();   // a key let go counts again
    float cx = input_cpad_x(), t0 = c ? c->throttle : 0.0f;
    int ap = flight_ap_check_input(g_fl.mapOpen);   // autopilot flying: it writes the controls
    if (input_pressed(KEY_SELECT)) flight_act_map();
    if (!ap && input_pressed(KEY_DRIGHT)) flight_act_warp(1);
    if (!ap && input_pressed(KEY_DLEFT)) flight_act_warp(-1);
    int ymod = c && c->kind == CRAFT_ROCKET && fl_held(KEY_Y);   // Y + D-pad up/down: SAS mode
    if (input_pressed(KEY_DUP)) { if (ymod) flight_act_sas_cycle(1); else flight_act_sas(); }
    if (input_pressed(KEY_DDOWN)) {
        if (ymod) flight_act_sas_cycle(-1);
        else if (!g_fl.mapOpen) flight_cycle_target();
    }
    if (c && c->kind == CRAFT_ASTRONAUT) {
        c->evaWalkDir = c->grounded ? flight_walk_dir(cx) : 0;
        c->evaClimb = flight_rcs_axis(input_cpad_y());   // +1 = up a ladder (eva.c grabs within 0.5 m)
        c->rotInput = c->grounded ? 0.0f : flight_rot_input(cx, g_game.settings.invertRotate);
        c->throttle = (fl_held(KEY_A) || g_fl.jetTouch) ? 1.0f : 0.0f;
        if (input_pressed(KEY_B)) flight_act_board();
        if (input_pressed(KEY_Y)) flight_act_flag();
    } else if (c && !ap) {
        float nt = flight_throttle_step(c->throttle, fl_held(KEY_X), fl_held(KEY_B),
                                        fl_held(KEY_Y), dt);
        if (c->rcsOn) {   // circle pad translates; L / R turn the nose (no key zoom then)
            c->rcsX = flight_rcs_axis(cx);
            c->rcsY = flight_rcs_axis(input_cpad_y());
            c->rotInput = g_fl.mapOpen ? 0.0f
                        : flight_lr_rot(fl_held(KEY_L), fl_held(KEY_R), g_game.settings.invertRotate);
        } else {
            c->rcsX = c->rcsY = 0.0f;
            c->rotInput = flight_rot_input(cx, g_game.settings.invertRotate);
        }
        flight_log_rcs(c);
        c->evaWalkDir = 0;
        c->throttle = nt;
        if (input_pressed(KEY_A)) flight_act_stage();
    }
    if (g_fl.mapOpen) {
        g_fl.jetTouch = 0;   // the touch screen shows the map: no finger on JET
        if (mapview_update) mapview_update(w, dt);
        if (mapview_fly_request) {   // NAVIGATE TO > FLY HERE AUTOMATICALLY
            int fb = mapview_fly_request();
            if (fb >= 0) flight_ap_start(w, fb);
        }
        if (mapview_node_request) {   // maneuver node editor > AUTO BURN
            double tn;
            Vec2d dv;
            if (mapview_node_request(&tn, &dv)) flight_ap_start_node(w, tn, dv);
        }
    } else {
        int keyZoom = !(c && c->kind == CRAFT_ROCKET && c->rcsOn);   // RCS on: L / R rotate
        if (keyZoom && input_is_held(KEY_L)) g_fl.zoomTarget /= 1.0f + 2.0f * dt;
        if (keyZoom && input_is_held(KEY_R)) g_fl.zoomTarget *= 1.0f + 2.0f * dt;
        g_fl.zoomTarget = clampf(g_fl.zoomTarget, FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
        hud_bottom_update();
    }
    // Throttle raised by any input (keys, touch slider, jetpack): leave rails warp.
    if (c && c->throttle > t0 && w->warpIndex > WORLD_PHYS_WARP_MAX) {
        w->warpIndex = 0;
        flight_msg("WARP STOPPED", UI_ACCENT);
    }
}

static void flight_events(World *w) {
    char buf[40];
    int i;
    for (i = 0; i < w->nevents; i++) {
        const WorldEvent *e = &w->events[i];
        uint32_t col = UI_TEXT;
        if (e->type == EV_SOI_CHANGE && e->craft == w->active) flight_autosave_request();
        if (e->type == EV_CHUTE_OPEN && e->craft == w->active) {  // canopy ~10 m above: fit it
            float z = 60.0f / (w->crafts[w->active].halfExtent + 10.0f);
            if (g_fl.zoomTarget > z) g_fl.zoomTarget = clampf(z, FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
        }
        if (!flight_event_text(w, e, g_fl.stagedNum, buf, (int)sizeof buf)) continue;
        if (e->type == EV_EXPLODE || e->type == EV_BURNUP || e->type == EV_CHUTE_RIP) col = UI_BAD;
        if (e->type == EV_LANDED || e->type == EV_FLAG || e->type == EV_GOAL) col = UI_GOOD;
        if (e->type == EV_WARP_STOP) col = UI_ACCENT;
        if (e->type == EV_CREW_LOST || e->type == EV_ION_STOP) col = UI_BAD;
        flight_msg(buf, col);
        log_printf("flight: event %d '%s' t=%.1f", (int)e->type, buf, w->time);
    }
}

// After the world step: active-craft switches, crash detection, liftoff, g-force.
static void flight_after_step(float dt) {
    World *w = &g_game.world;
    Craft *c;
    Vec2d r, v;
    double dtw;
    if (!flight_active_ok()) {
        if (g_fl.destroyedT < 0.0f) {
            g_fl.destroyedT = 0.0f;
            g_fl.mapOpen = 0;
            g_fl.pauseSel = 0;   // a stale pause choice must not pre-select MAIN MENU
            flight_msg("CRASHED", UI_BAD);
            log_printf("flight: CRAFT DESTROYED t=%.1f", w->time);
        } else {
            g_fl.destroyedT += dt;
        }
        return;
    }
    g_fl.destroyedT = -1.0f;
    c = &w->crafts[w->active];
    if (c->uid != g_fl.activeUid) {  // EVA / board / map control switch
        g_fl.activeUid = c->uid;
        g_fl.camUid = 0;
        g_fl.prevValid = 0;
        flight_view_fit_zoom();
    }
    if (g_fl.wasGrounded && !c->grounded && c->thrustNow > 0.0f && c->kind == CRAFT_ROCKET) {
        flight_msg("LIFTOFF", UI_GOOD);
        log_printf("flight: liftoff t=%.1f", w->time);
    }
    g_fl.wasGrounded = c->grounded;
    r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    dtw = w->time - g_fl.prevT;
    if (w->warpIndex > WORLD_PHYS_WARP_MAX || c->onRails) {
        g_fl.gforce = 0.0f;
        g_fl.prevValid = 0;
    } else if (g_fl.prevValid && dtw > 1e-6 && g_fl.prevSoi == c->soi) {
        double rl = v2d_len(r), gm = g_bodies[c->soi].gm;
        Vec2d a = v2d_scale(v2d_sub(v, g_fl.prevV), 1.0 / dtw);
        Vec2d grav = v2d_scale(r, -gm / (rl * rl * rl));
        float g = (float)(v2d_len(v2d_sub(a, grav)) / 9.81);
        float k = clampf(dt * 5.0f, 0.0f, 1.0f);
        if (g > 99.0f) g = 99.0f;
        g_fl.gforce += (g - g_fl.gforce) * k;
    }
    g_fl.prevV = v;
    g_fl.prevT = w->time;
    g_fl.prevSoi = c->soi;
    g_fl.prevValid = 1;
}

static void flight_update(float dt) {
    World *w = &g_game.world;
    int i;
    ui_update();
    g_fl.stagedNum = -1;
    if (g_fl.paused) {
        if (debugmenu_active()) debugmenu_update();
        else flight_pause_update();
        return;
    }
    if (input_pressed(KEY_START) && g_fl.destroyedT < 0.0f) {
        g_fl.paused = 1;
        g_fl.pauseSel = 0;
        g_fl.jetTouch = 0;
        log_printf("flight: paused");
        return;
    }
    if (g_fl.destroyedT >= 0.0f) {
        flight_destroyed_update();
    } else {
        flight_controls(dt);
    }
    flight_ap_step(w, dt);   // autopilot controls (after the keys, before the step)
    world_step(w, (double)dt);
    fx_emit(w, dt);
    fx_on_events(w);
    flight_events(w);
    w->nevents = 0;
    flight_autosave_step(dt);
    fx_update(dt);
    flight_after_step(dt);
    flight_view_update(dt);
    for (i = 0; i < FLIGHT_MSGS; i++)
        if (g_fl.msg[i].t > 0.0f) g_fl.msg[i].t -= dt;
}

static void flight_draw_top(void) {
    const World *w = &g_game.world;
    if (debugmenu_photo()) {
        debugmenu_draw_photo();
    } else if (g_fl.mapOpen && mapview_draw_top) {
        mapview_draw_top(w);
        hud_draw_messages();
        flight_ap_draw_status();
    } else {
        flight_view_draw();
        hud_draw_top();
        if (flight_active_ok()) flight_ap_draw_status();
    }
    if (debugmenu_active()) { if (!debugmenu_photo()) debugmenu_draw_top(); }
    else if (g_fl.paused || flight_destroyed_panel()) flight_pause_draw_top();
    if (g_game.settings.showFps) timing_draw_overlay(202.0f - TIMING_OVERLAY_W * 0.5f, 4.0f);
}

static void flight_draw_bottom(void) {
    const World *w = &g_game.world;
    if (debugmenu_active()) debugmenu_draw_bottom();
    else if (g_fl.paused || flight_destroyed_panel()) flight_pause_draw_bottom();
    else if (g_fl.mapOpen && mapview_draw_bottom) mapview_draw_bottom(w);
    else hud_bottom_draw();
    if (++g_fl.frames % 240 == 0) {
        int i, n = 0;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive;
        log_printf("flight: fps %.1f cpu %.1f ms objs %d dropped %d crafts %d fx %d map %d",
                   (double)timing_fps(), (double)timing_cpu_ms(), draw_count(), draw_dropped(), n,
                   fx_count(), g_fl.mapOpen);
    }
}

const Scene scene_flight = { "flight", flight_enter, flight_leave, flight_update,
                             flight_draw_top, flight_draw_bottom };
