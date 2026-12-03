// flight_dock.c - docking actions (GAME-3) shared by the SYSTEMS tab and the autotest
// commands: UNDOCK the active craft at its docked port pair, and move one crew member to
// another pod with a free seat (CREW).
#include <stdio.h>
#include "flight.h"
#include "netplay.h"
#include "../platform/log.h"
#include "../sim/dock.h"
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
    other = world_undock(w, w->active, -1);
    if (other < 0) {
        flight_msg("NOT DOCKED", UI_DIM);
        log_printf("flight: undock refused");
        return;
    }
    flight_msg("UNDOCKED", UI_GOOD);
    log_printf("flight: undocked, active %d other %d", w->active, other);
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
