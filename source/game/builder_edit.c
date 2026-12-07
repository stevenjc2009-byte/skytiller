// builder_edit.c - builder edits (attach, select, delete, stages), cameras, stats.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "builder.h"
#include "builder_site.h"
#include "game.h"
#include "scene.h"
#include "../sim/blueprint.h"
#include "../sim/bld_pure.h"
#include "../sim/blueprint_adapt.h"
#include "../sim/blueprint_edit.h"
#include "../sim/blueprint_join.h"
#include "../core/siteui.h"
#include "../sim/design_info.h"
#include "../sim/launchsite.h"
#include "../sim/part_flip.h"
#include "../platform/log.h"

Builder g_bld;

#define TOP_AREA_X 4.0f       // craft area on the top screen (left of the stats
#define TOP_AREA_W 224.0f     // panels, builder_stats.c)
#define SNAP_PX 36.0f         // snap reach in screen pixels (plus half the part size)

void bld_toast(const char *text, int bad) {
    snprintf(g_bld.msg, sizeof g_bld.msg, "%s", text);
    g_bld.msgT = 3.0f;
    g_bld.msgBad = bad;
}

void bld_reset_view(void) {
    g_bld.topZoom = g_bld.botZoom = 1.0f;
    g_bld.topPanX = g_bld.topPanY = g_bld.botPanX = g_bld.botPanY = 0.0f;
}

static void bounds(float *x0, float *y0, float *x1, float *y1) {
    if (g_game.blueprint.nparts == 0) {
        *x0 = *y0 = -1.5f;
        *x1 = *y1 = 1.5f;
        return;
    }
    craft_bounds(&g_game.blueprint, x0, y0, x1, y1);
}

void bld_update_cameras(void) {
    float x0, y0, x1, y1, cx, cy, s;
    bounds(&x0, &y0, &x1, &y1);
    camera_init(&g_bld.topCam, TOP_AREA_X + TOP_AREA_W * 0.5f, 116.0f);
    bl_fit(x0, y0, x1, y1, TOP_AREA_W, 200.0f, 1.0f, 1.0f, 28.0f, &cx, &cy, &s);
    g_bld.topCam.scale = s * g_bld.topZoom;
    g_bld.topCam.pos = v2d((double)(cx + g_bld.topPanX), (double)(cy + g_bld.topPanY));

    if (g_bld.carrying) return;   // the view holds still while a part is dragged off it
    camera_init(&g_bld.botCam, bl_view_x() + BL_VIEW_W * 0.5f, BL_VIEW_Y + BL_FIT_H * 0.5f);
    bl_view_fit(x0, y0, x1, y1, &cx, &cy, &s);
    g_bld.botCam.scale = s * g_bld.botZoom;
    g_bld.botCam.pos = v2d((double)(cx + g_bld.botPanX), (double)(cy + g_bld.botPanY));
}

void bld_recompute_stats(void) {
    static Craft s_main;   // the main piece only: parked and gap pieces are not part of the rocket yet
    Craft *bp = &g_game.blueprint;
    float x0, y0, x1, y1;
    if (bpj_pieces(bp, NULL) > 1) {
        bpe_main_copy(bp, &s_main);
        bp = &s_main;
    }
    g_bld.mass = 0.0f;
    for (int i = 0; i < bp->nparts; i++) g_bld.mass += part_mass(&bp->parts[i]);
    craft_bounds(bp, &x0, &y0, &x1, &y1);
    g_bld.height = bp->nparts ? y1 - y0 : 0.0f;
    g_bld.nst = bp->nparts ? craft_stage_stats2(bp, g_bld.gEarth, g_bld.dv, g_bld.dvSl,
                                                g_bld.twr, BLD_MAX_STAGES) : 0;
    g_bld.dvTotal = 0.0f;
    for (int s = 0; s < g_bld.nst; s++) g_bld.dvTotal += g_bld.dv[s];
    g_bld.legGap = design_leg_gap(bp);
    bl_res_stats(bp, &g_bld.res);   // res_build_stats (resources.h) + part counts
}

void bld_after_edit(void) {
    Craft *bp = &g_game.blueprint;
    bld_settle();
    if (!g_bld.manualStages) {
        blueprint_autostage(bp);
        g_bld.nStages = craft_max_stage(bp) + 1;
    } else {   // keep the player's stages, empty ones too (compacted on launch, bld_launch)
        g_bld.nStages = bpe_stage_rows(bp, g_bld.nStages);
    }
    if (g_bld.selStage >= g_bld.nStages) g_bld.selStage = -1;
    float ms = bl_stage_max_scroll(g_bld.nStages);
    if (g_bld.sScroll > ms) g_bld.sScroll = ms;
    if (g_bld.sel >= bp->nparts) g_bld.sel = -1;
    bld_recompute_stats();
    bld_update_cameras();
}

// What a part dragged from the list is, as a held craft (catalogue size): for putting it down loose.
static const Craft *fresh_held(int def) {
    static Craft s_fresh;
    static int s_def = -1;
    if (s_def != def) s_def = bpe_fresh(&s_fresh, def) ? def : -1;
    return s_def == def ? &s_fresh : NULL;
}

static float snap_radius(int def) {
    const PartDef *d = &g_parts[def];
    return SNAP_PX / g_bld.botCam.scale + 0.5f * (d->w > d->h ? d->w : d->h);
}

void bld_ghost_at(float lx, float ly) {
    const Craft *bp = &g_game.blueprint;
    int def = g_bld.picked;
    g_bld.ghostOn = def >= 0;
    g_bld.gx = lx;
    g_bld.gy = ly;
    g_bld.gValid = g_bld.gFree = 0;
    g_bld.gFlip = 0;
    g_bld.gSx = lx;
    g_bld.gSy = ly;
    if (def < 0) return;
    if (bp->nparts == 0) {   // the first part becomes the root at the origin
        g_bld.gValid = 1;
        g_bld.gParent = -1;
        g_bld.gSx = g_bld.gSy = 0.0f;
        return;
    }
    if (bp->nparts >= CRAFT_MAX_PARTS) return;
    float radius = snap_radius(def);
    int par, att;
    float off, x, y;
    const Craft *held = bld_held();
    blueprint_place_like(held ? &held->parts[0] : NULL);   // a resized tank keeps its size
    int found = blueprint_find_attach(bp, def, lx, ly, radius, &par, &att, &off) &&
                bl_snap_pos(bp, def, par, att, off, &x, &y, &g_bld.gFlip);
    blueprint_place_like(NULL);
    if (!found) {   // no node near: a part from the list may be put down loose (a piece of its own)
        const Craft *fresh = g_bld.carrying ? NULL : fresh_held(def);
        if (fresh && bpe_can_park(bp, fresh, lx, ly)) {
            g_bld.gFree = 1;
            g_bld.gSx = lx;
            g_bld.gSy = ly;
        }
        return;
    }
    g_bld.gValid = 1;
    g_bld.gParent = par;
    g_bld.gAttach = att;
    g_bld.gOff = off;
    g_bld.gSx = x;
    g_bld.gSy = y;
}

int bld_drop(void) {
    Craft *bp = &g_game.blueprint;
    int def = g_bld.picked, idx, n0 = bp->nparts;
    if (def < 0 || !g_bld.ghostOn) return 0;
    if (!g_bld.gValid && g_bld.gFree && !g_bld.carrying && bp->nparts > 0) {   // loose, anywhere clear
        const Craft *fresh = fresh_held(def);
        int pushedP = bld_undo_push();
        idx = fresh ? bpe_park(bp, fresh, g_bld.gSx, g_bld.gSy) : -1;
        if (idx < 0) {
            if (pushedP) bld_undo_discard();
            bld_toast("NO ROOM THERE", 1);
            return 0;
        }
        if (g_bld.manualStages) bpe_stage_new_from(bp, n0);
        g_bld.picked = -1;
        g_bld.ghostOn = 0;
        bld_after_edit();   // joins it when it touches a node
        log_printf("builder: parked %s -> %d parts, %d pieces", g_parts[def].sprite, bp->nparts, bpj_pieces(bp, NULL));
        return 1;
    }
    if (!g_bld.gValid) {
        const char *why = bp->nparts >= CRAFT_MAX_PARTS ? NULL
                        : blueprint_side_refusal(bp, def, g_bld.gx, g_bld.gy, snap_radius(def));
        bld_toast(bp->nparts >= CRAFT_MAX_PARTS ? "PART LIMIT REACHED" : why ? why : "NO FREE NODE THERE", 1);
        return 0;
    }
    int pushed = bld_undo_push();
    if (bp->nparts == 0) {
        idx = blueprint_place_root(bp, def);
    } else {
        idx = blueprint_attach(bp, def, g_bld.gParent, g_bld.gAttach, g_bld.gOff, g_bld.sym);
    }
    if (idx < 0) {
        if (pushed) bld_undo_discard();   // nothing changed: no undo step
        bld_toast("NO ROOM THERE", 1);
        return 0;
    }
    int matched = bpa_adapt_from(bp, n0);   // a fresh tank takes the width of the joint it sits on
    if (g_bld.manualStages) bpe_stage_new_from(bp, n0);   // new stageable parts: a stage before the chutes
    g_bld.picked = -1;
    g_bld.ghostOn = 0;
    bld_after_edit();
    // The preview showed a mirrored twin: say so when it did not fit.
    if (g_bld.sym && n0 > 0 && (g_bld.gAttach == ATT_SIDE_L || g_bld.gAttach == ATT_SIDE_R) &&
        bp->nparts - n0 == 1)
        bld_toast("NO ROOM FOR THE TWIN", 1);
    else if (matched)
        bld_toast("TANK WIDTH MATCHED TO THE JOINT", 0);
    log_printf("builder: attached %s -> %d parts%s", g_parts[def].sprite, bp->nparts, matched ? " (width matched)" : "");
    return 1;
}

#define PICK_MIN_PX 10.0f     // every part counts as at least 10 px wide and tall for a touch
#define PICK_SLOP_PX 8.0f     // else the nearest part within this many px

int bld_pick(float lx, float ly) {
    float s = g_bld.botCam.scale;
    int i = blueprint_pick_min(&g_game.blueprint, lx, ly, PICK_MIN_PX * 0.5f / s);
    return i >= 0 ? i : blueprint_pick_slop(&g_game.blueprint, lx, ly, PICK_SLOP_PX / s);
}

void bld_select(int part) {
    g_bld.sel = (part >= 0 && part < g_game.blueprint.nparts) ? part : -1;
}

static int mirror_of(int i) { return bpe_twin(&g_game.blueprint, i); }   // symmetry twin, -1 none

void bld_stage_selected(int delta) {
    Craft *bp = &g_game.blueprint;
    int i = g_bld.sel;
    if (i < 0 || !g_parts[bp->parts[i].def].stageable) {
        if (i >= 0) bld_toast("THIS PART HAS NO STAGE", 1);
        return;
    }
    int m = g_bld.sym ? mirror_of(i) : -1;
    int s = bp->parts[i].stage < 0 ? 0 : bp->parts[i].stage + delta;
    if (s < 0) s = 0;
    bld_undo_push();
    blueprint_set_stage(bp, i, s);
    if (m >= 0) blueprint_set_stage(bp, m, bp->parts[i].stage);
    g_bld.manualStages = 1;
    bld_after_edit();
    log_printf("builder: part %d stage %d (%d stages)", i, bp->parts[i].stage, g_bld.nst);
}

void bld_flip_selected(void) {
    Craft *bp = &g_game.blueprint;
    int i = g_bld.sel;
    if (i < 0) return;
    const char *why = part_flip_refusal(bp->parts[i].def);   // FLIP = up-down, only for plain stack parts
    if (why) {
        bld_toast(why, 1);
        return;
    }
    int m = g_bld.sym ? mirror_of(i) : -1;   // the symmetry twin flips with it, like STAGE
    bld_undo_push();
    bld_flip_pair(bp, i, m);   // the twin gets the same new state, even if the pair was uneven
    bld_after_edit();   // the side surface changes (a fin on a flipped adapter), stats and view follow
    log_printf("builder: flip part %d -> %d, twin %d", i, bp->parts[i].flip, m);
}

void bld_autostage(void) {
    bld_undo_push();
    g_bld.manualStages = 0;
    bld_after_edit();
    bld_toast("STAGES SET AUTOMATICALLY", 0);
}

void bld_clear(void) {
    bld_undo_push();   // CLEAR can be undone: a mis-tap must not lose the whole design
    blueprint_clear(&g_game.blueprint);
    g_game.bpName[0] = 0;
    g_bld.sel = -1;
    g_bld.picked = -1;
    g_bld.ghostOn = 0;
    g_bld.manualStages = 0;
    g_bld.nStages = 0;
    g_bld.selStage = -1;
    bld_reset_view();
    bld_after_edit();
    log_printf("builder: cleared");
}

int bld_confirm_launch(void);   // builder_confirm.c: asks before an unsaved flight is replaced

#define GO_WARN_S 1.2f   // the "N PARTS HAVE NO STAGE" toast shows this long before launch

void bld_go(void) {
    g_bld.goWarned = 0;   // a fresh GO press warns again
    g_bld.goWarnedWide = 0;
    bld_launch();
}

void bld_go_update(float dt) {
    g_bld.goT -= dt;
    if (g_bld.goT > 0.0f) return;
    g_bld.goT = 0.0f;
    bld_launch();   // goWarned is set: straight on
}

int bld_launch(void) {
    char msg[48];
    Craft *bp = &g_game.blueprint;
    if (!blueprint_validate(bp, msg, (int)sizeof msg)) {   // never ask to replace for a refused design
        bld_toast(msg, 1);
        log_printf("builder: launch refused: %s", msg);
        return 0;
    }
    int un = bpe_unstaged(bp);
    if (un > 0 && !g_bld.goWarned) {   // warn, but still launch (after the toast was seen)
        if (un == 1) snprintf(msg, sizeof msg, "1 PART HAS NO STAGE");
        else snprintf(msg, sizeof msg, "%d PARTS HAVE NO STAGE", un);
        bld_toast(msg, 1);
        g_bld.goWarned = 1;
        g_bld.goT = GO_WARN_S;
        log_printf("builder: launch warns: %s", msg);
        return 0;
    }
    if (siteui_too_wide(bld_design_width()) && !g_bld.goWarnedWide) {   // the pads are 100 m apart: 60 m of craft each
        snprintf(msg, sizeof msg, "%.0f M WIDE: PADS TAKE %d M", (double)bld_design_width(), (int)LAUNCHSITE_CRAFT_WIDTH);
        bld_toast(msg, 1);
        g_bld.goWarnedWide = 1;
        g_bld.goT = GO_WARN_S;
        log_printf("builder: launch warns: %s", msg);
        return 0;
    }
    if (!bld_confirm_launch()) return 0;   // "REPLACE CURRENT FLIGHT?" is up
    bl_compact_stages(bp);                 // empty stages would waste a press in flight
    g_bld.nStages = bpe_stage_rows(bp, 0);
    if (g_bld.selStage >= g_bld.nStages) g_bld.selStage = -1;
    if (game_launch(msg, (int)sizeof msg) < 0) {
        bld_toast(msg, 1);
        log_printf("builder: launch refused: %s", msg);
        return 0;
    }
    log_printf("builder: launch ok, %d parts", g_game.blueprint.nparts);
    if (!scene_set_by_name("flight", NULL)) {
        bld_toast("FLIGHT IS NOT READY YET", 1);
        return 0;
    }
    return 1;
}

// ---- STAGES mode edits ----

void bld_stage_add(void) {
    Craft *bp = &g_game.blueprint;
    if (g_bld.nStages >= BLD_STAGE_ROWS_MAX) {
        bld_toast("TOO MANY STAGES", 1);
        return;
    }
    int at = g_bld.selStage >= 0 ? g_bld.selStage + 1 : g_bld.nStages;
    bld_undo_push();
    g_bld.manualStages = 1;
    g_bld.nStages = bpe_stage_insert(bp, g_bld.nStages, at);
    g_bld.selStage = at;
    bld_after_edit();
    float y = (float)(at * BL_SROW_H);   // keep the new row in sight
    if (y < g_bld.sScroll) g_bld.sScroll = y;
    if (y + BL_SROW_H > g_bld.sScroll + BL_SLIST_H) g_bld.sScroll = y + BL_SROW_H - BL_SLIST_H;
    log_printf("builder: stage added at %d -> %d stages", at + 1, g_bld.nStages);
}

void bld_stage_del(void) {
    Craft *bp = &g_game.blueprint;
    int s = g_bld.selStage;
    if (s < 0 || s >= g_bld.nStages) return;
    bld_undo_push();
    g_bld.manualStages = 1;
    g_bld.nStages = bpe_stage_delete(bp, g_bld.nStages, s);
    g_bld.selStage = -1;
    bld_after_edit();
    log_printf("builder: stage %d deleted -> %d stages, %d unstaged", s + 1, g_bld.nStages,
               bpe_unstaged(bp));
}

void bld_stage_tap(int part) {
    Craft *bp = &g_game.blueprint;
    int s = g_bld.selStage;
    if (part < 0 || part >= bp->nparts || s < 0) return;
    int m = g_bld.sym ? mirror_of(part) : -1;
    int pushed = bld_undo_push();
    int r = bpe_stage_toggle(bp, part, s);
    if (r == -2) {
        if (pushed) bld_undo_discard();
        bld_toast("THIS PART HAS NO STAGE", 1);
        return;
    }
    if (m >= 0) bp->parts[m].stage = (int8_t)r;   // the symmetry twin goes with it
    g_bld.manualStages = 1;
    bld_after_edit();
    log_printf("builder: part %d %s stage %d (twin %d)", part, r < 0 ? "out of" : "into", s + 1, m);
}
