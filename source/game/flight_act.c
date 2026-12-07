// flight_act.c - flight actions shared by the keys, the touch buttons, the pause
// menu and the autotest commands.
#include <stdio.h>
#include "flight.h"
#include "flight_fmt.h"
#include "scene.h"
#include "mapview.h"
#include "netplay.h"
#include "worldsave.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../sim/launchsite.h"
#include "../sim/resources.h"
#include "../sim/staging.h"
#include "../ui/ui.h"

// Modules that may not be linked yet: the calls are skipped while they are missing.
#pragma weak mapview_open
#pragma weak mapview_close
// Direct chute / leg controls: not in staging.h yet (REQUESTed from the sim agent).
void staging_arm_chutes(World *w, int ci);
void staging_toggle_legs(World *w, int ci);
#pragma weak staging_arm_chutes
#pragma weak staging_toggle_legs

static Craft *active_craft(void) {
    return flight_active_ok() ? &g_game.world.crafts[g_game.world.active] : NULL;
}

void flight_act_stage(void) {
    World *w = &g_game.world;
    Craft *c = active_craft();
    int stage;
    if (!c || c->kind != CRAFT_ROCKET) return;
    if (craft_next_live_stage(c) < 0) {
        flight_msg("NO STAGES LEFT", UI_DIM);
        return;
    }
    if (netplay_locked()) { netplay_set_warp(w, 0); return; }
    stage = craft_next_live_stage(c);
    // On-rails time warp would freeze the new pieces in place: back to 1x first.
    if (w->warpIndex > WORLD_PHYS_WARP_MAX) w->warpIndex = 0;
    world_stage(w);
    g_fl.stagedFlag = 1;
    log_printf("flight: stage %d fired t=%.1f", stage + 1, w->time);
}

void flight_act_warp(int delta) {
    World *w = &g_game.world;
    int want = netplay_warp_base(w) + delta, got;
    char buf[24];
    if (g_game.online && !flight_active_ok()) return;   // nothing of mine flies: no say in the warp
    if (want < 0) want = 0;
    if (want >= world_warp_count) want = world_warp_count - 1;
    if (delta > 0) {
        const char *why = flight_warp_refusal(w, want);
        if (why) {
            flight_msg(why, UI_BAD);
            log_printf("flight: warp %d refused: %s", want, why);
            return;
        }
    }
    got = world_clamp_warp(w, want);
    netplay_set_warp(w, got);
    ffmt_warp(buf, (int)sizeof buf, got);
    log_printf("flight: warp level %d (%s)", got, got ? buf : "1x");
}

void flight_act_sas(void) {
    Craft *c = active_craft();
    if (!c) return;
    c->sas = !c->sas;
    flight_msg(c->sas ? "SAS ON" : "SAS OFF", UI_TEXT);
    log_printf("flight: sas %s mode %s", c->sas ? "on" : "off", flight_sas_name(c->sasMode, 0));
}

// Pick a SAS hold mode; picking one also turns SAS on.
void flight_act_sas_mode(int mode) {
    Craft *c = active_craft();
    char buf[32];
    if (!c) return;
    c->sasMode = flight_sas_cycle(mode, 0);   // clamps junk to HOLD
    c->sas = 1;
    snprintf(buf, sizeof buf, "SAS: %s", flight_sas_name(c->sasMode, 0));
    flight_msg(buf, UI_TEXT);
    log_printf("flight: sas on mode %s (%d)", flight_sas_name(c->sasMode, 0), c->sasMode);
}

void flight_act_sas_cycle(int dir) {
    const Craft *c = active_craft();
    if (c) flight_act_sas_mode(flight_sas_cycle(c->sasMode, dir));
}

void flight_act_rcs(void) {
    Craft *c = active_craft();
    if (!c || c->kind != CRAFT_ROCKET) return;
    c->rcsOn = !c->rcsOn;
    if (!c->rcsOn) c->rcsX = c->rcsY = 0.0f;
    flight_msg(c->rcsOn ? "RCS ON" : "RCS OFF", UI_TEXT);
    log_printf("flight: rcs %s", c->rcsOn ? "on" : "off");
}

// Switch every part of one kind (solar panels, lights, drills, refineries, fuel cells).
void flight_act_toggle(PartKind kind, const char *name) {
    Craft *c = active_craft();
    char why[48] = "", buf[40];
    int st;
    if (!c || c->kind != CRAFT_ROCKET) return;
    st = res_toggle(c, kind, why, (int)sizeof why);
    if (why[0]) {
        flight_msg(why, UI_BAD);
        log_printf("flight: toggle %s refused: %s", name, why);
        return;
    }
    if (st < 0) {
        snprintf(buf, sizeof buf, "NO %s ON THIS CRAFT", name);
        flight_msg(buf, UI_DIM);
        log_printf("flight: toggle %s: none", name);
        return;
    }
    snprintf(buf, sizeof buf, "%s %s", name, st ? "ON" : "OFF");
    flight_msg(buf, UI_TEXT);
    log_printf("flight: toggle %s -> %d", name, st);
}

// Keys, pad and finger still down from the map do nothing in flight until let go.
void flight_map_close(void) {
    if (!g_fl.mapOpen) return;
    g_fl.mapOpen = 0;
    g_fl.heldMask |= input_held();
    ui_drop_touch();
    if (mapview_close) mapview_close(&g_game.world);
}

void flight_act_map(void) {
    if (!mapview_open) {
        flight_msg("MAP NOT AVAILABLE", UI_DIM);
        return;
    }
    if (g_fl.mapOpen) flight_map_close();
    else {
        g_fl.mapOpen = 1;
        mapview_open(&g_game.world);
    }
    log_printf("flight: map %s", g_fl.mapOpen ? "open" : "closed");
}

void flight_act_eva(void) {
    int idx;
    const Craft *c = active_craft();
    if (c && c->crew > 0 && netplay_locked()) { netplay_set_warp(&g_game.world, 0); return; }
    if (c && c->crew > 0 && g_game.world.warpIndex > WORLD_PHYS_WARP_MAX) g_game.world.warpIndex = 0;
    int pods = c ? world_pod_count(c) : 0;
    if (pods > 0 && g_fl.evaPodSel >= pods) g_fl.evaPodSel = 0;
    idx = world_eva_pod(&g_game.world, c && pods > 0 ? world_pod_nth(c, g_fl.evaPodSel) : -1);
    if (idx < 0) {
        flight_msg(c && c->crew > 0 ? "WORLD FULL: CANNOT EXIT" : "NO ONE CAN GET OUT", UI_DIM);   // crew aboard: the world has no room for him
        return;
    }
    flight_msg("EVA", UI_TEXT);
    log_printf("flight: EVA -> craft %d", idx);
}

void flight_act_eva_pod(void) {
    const Craft *c = active_craft();
    int pods = c ? world_pod_count(c) : 0;
    char buf[40];
    if (pods < 2) return;
    g_fl.evaPodSel = (g_fl.evaPodSel + 1) % pods;
    snprintf(buf, sizeof buf, "EVA FROM POD %d OF %d", g_fl.evaPodSel + 1, pods);
    flight_msg(buf, UI_TEXT);
}

int flight_board_near(void) {
    return flight_board_reach(&g_game.world);   // the exact test world_board uses
}

void flight_act_board(void) {
    if (world_board(&g_game.world)) {
        flight_msg("BOARDED", UI_GOOD);
        log_printf("flight: boarded craft %d", g_game.world.active);
    } else if (g_game.world.net.notice != NETN_BOARD) {   // that one is said by netplay_notices
        flight_msg("NO POD IN REACH", UI_DIM);
    }
}

void flight_act_flag(void) {
    const Craft *a = active_craft();
    if (!a || a->kind != CRAFT_ASTRONAUT) return;
    int r = world_plant_flag(&g_game.world);
    if (r < 0) flight_msg("FLAG LIMIT REACHED", UI_BAD);
    else if (r == 0) flight_msg("STAND ON THE GROUND FIRST", UI_DIM);
    else {
        flight_msg_drop("FLAG LIMIT REACHED");
        flight_msg_drop("STAND ON THE GROUND FIRST");
        log_printf("flight: flag planted (%d flags)", g_game.world.nflags);
    }
}

int flight_can_chutes(void) { return staging_arm_chutes && staging_toggle_legs; }

void flight_act_chutes(void) {
    Craft *c = active_craft();
    if (!c || !staging_arm_chutes) return;
    staging_arm_chutes(&g_game.world, g_game.world.active);
    flight_msg("CHUTES ARMED", UI_TEXT);
}

void flight_act_cut_chutes(void) {
    if (!active_craft()) return;
    if (staging_cut_chutes(&g_game.world, g_game.world.active) > 0) {
        flight_msg("CHUTE CUT", UI_TEXT);
        log_printf("flight: chute cut");
    } else {
        flight_msg("NO CHUTE OPEN", UI_DIM);
    }
}

void flight_act_legs(void) {
    Craft *c = active_craft();
    if (!c || !staging_toggle_legs) return;
    staging_toggle_legs(&g_game.world, g_game.world.active);
    c = active_craft();
    if (!c) return;
    int on = 0;
    flight_parts_of(c, PK_LEGS, PS_ACTIVE, &on);
    flight_msg(on ? "LEGS DOWN" : "LEGS UP", UI_TEXT);
    log_printf("flight: legs %s", on ? "down" : "up");
}

int flight_parts_of(const Craft *c, PartKind kind, int stateMask, int *on) {
    int i, n = 0, k = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (g_parts[p->def].kind != kind || (p->state & PS_DESTROYED)) continue;
        n++;
        if (p->state & stateMask) k++;
    }
    if (on) *on = k;
    return n;
}

void flight_act_revert(void) {
    static Craft edited;   // the builder's design stays as the player left it
    char msg[48];
    int rc, pad = g_game.launchPad, site = g_game.launchSite, slot = g_game.launchSlot;
    if (netplay_refuse()) return;
    edited = g_game.blueprint;
    g_game.launchPad = g_game.world.pad ? g_game.world.pad - 1 : 0;   // back to the pad it left from
    g_game.launchSite = g_game.world.site ? g_game.world.site : launchsite_clamp(g_game.world.pad);   // ... the same site and place
    g_game.launchSlot = g_game.world.slot;
    if (g_game.launched.nparts > 0) g_game.blueprint = g_game.launched;
    rc = game_launch(msg, (int)sizeof msg);
    g_game.blueprint = edited;
    g_game.launchPad = pad;
    g_game.launchSite = site;
    g_game.launchSlot = slot;
    if (rc != 0) {
        flight_msg(msg, UI_BAD);
        return;
    }
    flight_reset_state();
    flight_msg("REVERTED TO LAUNCH", UI_TEXT);
    log_printf("flight: revert to launch");
}

void flight_act_scene(const char *name) {
    char buf[40];
    if (scene_set_by_name(name, NULL)) {
        log_printf("flight: -> scene %s", name);
        return;
    }
    snprintf(buf, sizeof buf, "%s NOT AVAILABLE", name);
    flight_msg(buf, UI_DIM);
}

void flight_act_save(void) {
    char buf[40];
    int slot = g_game.worldSlot;
    if (netplay_refuse()) return;
    // A new flight takes the first empty slot; it never overwrites another flight,
    // nor a damaged save file (only DELETE removes that one).
    for (int i = 0; slot < 0 && i < WORLDSAVE_SLOTS; i++)
        if (worldsave_slot_used(i) == 0) slot = i;   // opens, no read: no 143 ms frame
    if (slot < 0) {
        flight_msg("SAVE SLOTS FULL - DELETE ONE", UI_BAD);
        return;
    }
    if (worldsave_save(slot) == 0) {
        g_game.worldSlot = slot;
        snprintf(buf, sizeof buf, "SAVED TO SLOT %d", slot + 1);
        flight_msg(buf, UI_GOOD);
    } else {
        flight_msg("SAVE FAILED", UI_BAD);
    }
    log_printf("flight: save slot %d", slot);
}
