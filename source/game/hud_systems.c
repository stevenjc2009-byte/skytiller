// hud_systems.c - the SYSTEMS tab of the bottom-screen flight HUD: which switchable parts
// the craft carries, whether they are on, and what a tap does. See hud_bottom.c.
#include <stdio.h>
#include "hud_bottom_int.h"
#include "../gfx/sprites.h"
#include "../sim/dock_fuel.h"
#include "../sim/resources.h"

static const HudSysDef s_sys[] = {
    { PK_CHUTE, "CHUTE", SPR_UI_CHUTE }, { PK_LEGS, "LEGS", SPR_UI_LEGS },
    { PK_WHEEL, "BRAKES", -1 },
    { PK_SOLAR, "SOLAR", -1 },           { PK_LIGHT, "LIGHTS", -1 },
    { PK_DRILL, "DRILL", -1 },           { PK_CONVERTER, "REFINERY", -1 },
    { PK_FUELCELL, "FUEL CELL", -1 },    { PK_ANTENNA, "ANTENNA", -1 },
    { PK_DOCK, "UNDOCK", -1 },           { PK_TANK, "FUEL", -1 },  // only while docked
    { PK_POD, "CREW", -1 },              // only while a seat is free
};
#define SYS_DEFS ((int)(sizeof s_sys / sizeof s_sys[0]))
// SYS_DEFS is over HUD_SYS_MAX (8 slots on the tab). The docking buttons always get theirs: a
// craft carrying nearly every switchable kind loses the last ones of the list before them.
#define SYS_SWITCHES 9   // entries before UNDOCK

// Solar panels count only when they open (tiles and drums always work, nothing to switch).
static int sys_part_ok(const Craft *c, const Part *p, PartKind kind) {
    const PartDef *d = &g_parts[p->def];
    if (d->kind != kind || (p->state & PS_DESTROYED)) return 0;
    if (kind == PK_DOCK) return p->dockWith > 0;
    if (kind == PK_POD) return d->crew > 0 && flight_can_transfer(c);
    if (kind == PK_TANK) return dock_fuel_sides(c, NULL);
    return kind != PK_SOLAR || d->deployLen > 0.0f;
}

int hud_sys_list(const Craft *c, HudSysItem *out) {
    int n = 0, k, i, keep = 0, has[SYS_DEFS];
    if (!c || c->kind != CRAFT_ROCKET) return 0;
    for (k = 0; k < SYS_DEFS; k++) {
        has[k] = -1;
        for (i = 0; i < c->nparts && has[k] < 0; i++)
            if (sys_part_ok(c, &c->parts[i], s_sys[k].kind)) has[k] = i;
        if (k >= SYS_SWITCHES && has[k] >= 0) keep++;
    }
    for (k = 0; k < SYS_DEFS && n < HUD_SYS_MAX; k++) {
        PartKind kind = s_sys[k].kind;
        if (has[k] < 0 || (k < SYS_SWITCHES && n >= HUD_SYS_MAX - keep)) continue;
        if ((kind == PK_CHUTE || kind == PK_LEGS) && !flight_can_chutes()) continue;
        out[n].d = &s_sys[k];
        out[n].def = c->parts[has[k]].def;
        n++;
    }
    return n;
}

// 0 off, 1 on / deployed, 2 chute armed (waiting for air), 3 chute open
int hud_sys_state(const Craft *c, PartKind kind) {
    int on = 0;
    if (kind == PK_CHUTE) {
        flight_parts_of(c, PK_CHUTE, PS_ACTIVE, &on);
        if (on) return 3;
        flight_parts_of(c, PK_CHUTE, PS_ARMED, &on);
        return on ? 2 : 0;
    }
    if (kind == PK_DOCK) return flight_is_docked(c);
    if (kind == PK_POD) return 0;
    if (kind == PK_TANK) return c->fuelMove != FMOVE_OFF;
    if (kind == PK_LEGS) {
        flight_parts_of(c, PK_LEGS, PS_ACTIVE, &on);
        return on > 0;
    }
    flight_parts_of(c, kind, PS_DEPLOYED, &on);
    return on > 0 || res_kind_on(c, kind) > 0;
}

// FUEL button: how full this ship's own tanks are, and which way fuel is going.
void hud_sys_fuel_label(const Craft *c, char *buf, int n) {
    double fuel, room;
    int pct;
    dock_fuel_side(c, 1, &fuel, &room);
    pct = fuel + room > 0.0 ? (int)(100.0 * fuel / (fuel + room) + 0.5) : 0;
    if (c->fuelMove == FMOVE_OFF && pct >= 100) snprintf(buf, (size_t)n, "FUEL MAX");   // 9 characters touch the border
    else snprintf(buf, (size_t)n, "%s %d%%", c->fuelMove == FMOVE_IN ? "IN" : c->fuelMove == FMOVE_OUT ? "OUT" : "FUEL", pct);
}

void hud_sys_press(const HudSysItem *it) {
    if (it->d->kind == PK_CHUTE) {
        if (flight_active_ok() && hud_sys_state(&g_game.world.crafts[g_game.world.active], PK_CHUTE) == 3) flight_act_cut_chutes();   // open: tap cuts it
        else flight_act_chutes();
    }
    else if (it->d->kind == PK_LEGS) flight_act_legs();
    else if (it->d->kind == PK_DOCK) flight_act_undock();
    else if (it->d->kind == PK_POD) flight_act_transfer();
    else if (it->d->kind == PK_TANK) flight_act_fuel();
    else flight_act_toggle(it->d->kind, it->d->name);
}
