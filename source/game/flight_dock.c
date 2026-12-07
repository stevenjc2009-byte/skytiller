// flight_dock.c - docking actions (GAME-3) shared by the SYSTEMS tab and the autotest
// commands: UNDOCK the active craft at its docked port pair, and move one crew member to
// another pod with a free seat (CREW).
#include <stdio.h>
#include "flight.h"
#include "hud_xfer.h"
#include "netplay.h"
#include "undock_pick.h"
#include "../platform/log.h"
#include "../sim/dock.h"
#include "../sim/dock_fuel.h"
#include "../sim/dock_ships.h"
#include "../sim/dock_xfer.h"
#include "../sim/simint.h"
#include "../ui/ui.h"

int flight_can_transfer(const Craft *c) {
    int i, pods = 0, seats = 0;
    if (!c || c->kind != CRAFT_ROCKET || c->crew <= 0) return 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].crew == 0) continue;
        pods++;
        seats += g_parts[p->def].crew;
    }
    // Seats fill in part order, so with two pods and a seat to spare some occupied pod can
    // always hand one over to a different pod.
    return pods >= 2 && c->crew < seats;
}

int flight_is_docked(const Craft *c) {
    return c && c->kind == CRAFT_ROCKET && dock_pairs(c) > 0;
}

void flight_act_undock(void) {
    World *w = &g_game.world;
    int other;
    if (!flight_active_ok()) return;
    if (netplay_locked()) { netplay_set_warp(w, 0); return; }
    if (undock_pick_start(w->active)) return;   // multiplayer, three or more ships: choose the pair
    other = world_undock(w, w->active, -1);
    if (other < 0) {
        flight_msg(other == DOCK_NO_ROOM ? "WORLD FULL: CANNOT UNDOCK" : "NOT DOCKED", UI_DIM);
        log_printf("flight: undock refused");
        return;
    }
    flight_msg("UNDOCKED", UI_GOOD);
    log_printf("flight: undocked, active %d other %d", w->active, other);
}

// Off -> into this ship -> out of it -> off. A way with nothing to give or no room is left out.
void flight_act_fuel(void) {
    World *w = &g_game.world;
    Craft *c;
    double fuel[3], room[3];
    char buf[40];
    const char *why = "NO FUEL TO MOVE";
    int dir, k, side[CRAFT_MAX_PARTS];
    if (!flight_active_ok()) return;
    if (netplay_locked()) { netplay_set_warp(w, 0); return; }
    c = &w->crafts[w->active];
    if (!dock_fuel_sides(c, side)) { flight_msg("NOT DOCKED", UI_DIM); return; }
    for (k = 1; k <= 2; k++) dock_fuel_side(c, k, &fuel[k], &room[k]);
    for (dir = c->fuelMove == FMOVE_OFF ? FMOVE_IN : c->fuelMove == FMOVE_IN ? FMOVE_OUT : FMOVE_OFF;
         dir != FMOVE_OFF; dir = dir == FMOVE_IN ? FMOVE_OUT : FMOVE_OFF) {
        int from = dir == FMOVE_IN ? 2 : 1;
        if (fuel[from] < FMOVE_MIN_KG) continue;
        if (room[3 - from] < FMOVE_MIN_KG) { why = "TANKS FULL"; continue; }
        if (dock_fuel_blocked(c, dir, w->net.player)) { why = "NOT YOUR FUEL"; continue; }
        break;
    }
    if (dir == FMOVE_OFF) flight_msg(c->fuelMove ? "FUEL STOPPED" : why, c->fuelMove ? UI_TEXT : UI_DIM);
    c->fuelMove = dir;
    if (dir == FMOVE_IN) snprintf(buf, sizeof buf, "FUEL IN FROM %s", dock_ships_far_name(c, side));
    if (dir == FMOVE_OUT) snprintf(buf, sizeof buf, "FUEL OUT TO %s", dock_ships_far_name(c, side));
    if (dir != FMOVE_OFF) flight_msg(buf, UI_GOOD);
    log_printf("flight: fuel move %d", dir);
}

// A tap on the TRANSFER FUEL submenu (hud_xfer.c): CURRENT -> DOCKED, DOCKED -> CURRENT (the running one
// again stops it), STOP, BACK. Returns 1 when the submenu should close.
int flight_act_xfer(int btn) {
    World *w = &g_game.world;
    Craft *c;
    const char *why;
    char buf[40];
    int side[CRAFT_MAX_PARTS], prev, close;
    if (btn == XFER_BTN_BACK || !flight_active_ok()) return 1;
    if (netplay_locked()) { netplay_set_warp(w, 0); return 0; }
    c = &w->crafts[w->active];
    if (!dock_fuel_sides(c, side)) { flight_msg("NOT DOCKED", UI_DIM); return 1; }
    prev = c->fuelMove;
    close = dock_xfer_press(c, btn, w->net.player, &why);
    if (why) flight_msg(why, UI_DIM);
    else if (c->fuelMove == FMOVE_OFF && prev != FMOVE_OFF) flight_msg("FUEL STOPPED", UI_TEXT);
    else if (c->fuelMove != FMOVE_OFF) {
        snprintf(buf, sizeof buf, c->fuelMove == FMOVE_IN ? "FUEL IN FROM %s" : "FUEL OUT TO %s", dock_ships_far_name(c, side));
        flight_msg(buf, UI_GOOD);
    }
    log_printf("flight: fuel xfer button %d -> move %d", btn, c->fuelMove);
    return close;
}

void flight_act_transfer(void) {
    World *w = &g_game.world;
    Craft *c;
    char buf[40];
    int pods, from, to, k, nth = 0;
    if (!flight_active_ok()) return;
    c = &w->crafts[w->active];
    pods = world_pod_count(c);
    if (pods > 0 && g_fl.evaPodSel >= pods) g_fl.evaPodSel = 0;
    from = pods > 0 ? world_pod_nth(c, g_fl.evaPodSel) : -1;
    to = world_crew_transfer(w, w->active, from);
    if (to < 0) {
        flight_msg(c->crew > 0 ? "NO FREE SEAT" : "NO CREW ON BOARD", UI_DIM);
        log_printf("flight: transfer refused");
        return;
    }
    for (k = 0; k < pods; k++)
        if (world_pod_nth(c, k) == to) nth = k;
    snprintf(buf, sizeof buf, "CREW TO POD %d OF %d", nth + 1, pods);
    flight_msg(buf, UI_GOOD);
    log_printf("flight: transfer -> part %d (pod %d of %d)", to, nth + 1, pods);
}
