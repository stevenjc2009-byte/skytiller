// builder.c - scene "builder": the rocket builder. Input and gestures here;
// edits in builder_edit.c, drawing in builder_top.c / builder_bot.c.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "builder.h"
#include "builder_confirm.h"
#include "builder_qr.h"
#include "game.h"
#include "scene.h"
#include "../sim/bodies.h"
#include "../sim/blueprint.h"
#include "../sim/blueprint_edit.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define MOVE_PX 6


static int tap_rect(void (*rect)(int, float *, float *, float *, float *), int k) {
    float x, y, w, h;
    rect(k, &x, &y, &w, &h);
    return ui_tap(x, y, w, h);
}
static int in_rect(void (*rect)(int, float *, float *, float *, float *), int k, int px, int py) {
    float x, y, w, h;
    rect(k, &x, &y, &w, &h);
    return (float)px >= x && (float)px < x + w && (float)py >= y && (float)py < y + h;
}
static int on_view_button(int px, int py) {
    float x, y, w, h;
    bld_menu_btn_rect(&x, &y, &w, &h);
    if ((float)px >= x && (float)px < x + w && (float)py >= y && (float)py < y + h) return 1;
    bld_paint_btn_rect(&x, &y, &w, &h);
    if ((float)px >= x && (float)px < x + w && (float)py >= y && (float)py < y + h) return 1;
    return in_rect(bld_zoom_rect, 0, px, py) || in_rect(bld_zoom_rect, 1, px, py) ||
           in_rect(bld_bar_rect, 3, px, py) || in_rect(bld_bar_rect, 4, px, py) ||   // UNDO REDO
           in_rect(bld_bar_rect, 5, px, py) || in_rect(bld_bar_rect, 6, px, py);
}
static int over_view_x(int x) {
    const float vx = bl_view_x();
    return (float)x >= vx && (float)x < vx + BL_VIEW_W;
}
static int in_view(int x, int y) {
    if (!over_view_x(x) || y < BL_VIEW_Y || y >= BL_VIEW_Y + BL_VIEW_H) return 0;
    return !on_view_button(x, y);
}
static int in_stage_list(int x, int y) {
    const float lx = bl_left_x();
    return g_bld.stageMode && (float)x >= lx && (float)x < lx + BL_LEFT_W && y >= 0 && y < BL_SLIST_H;
}

static void touch_to_local(int tx, int ty, float *lx, float *ly) {
    Vec2d w = camera_to_world(&g_bld.botCam, (float)tx, (float)ty);
    *lx = (float)w.x;
    *ly = (float)w.y;
}


static void update_keys(float dt) {
    if (input_pressed(KEY_B)) {
        if (g_bld.picked >= 0) { g_bld.picked = -1; g_bld.ghostOn = 0; }
        else bld_select(-1);
    }
    if (input_pressed(KEY_A) && g_bld.picked >= 0) {
        if (!g_bld.ghostOn && g_game.blueprint.nparts == 0) bld_ghost_at(0.0f, 0.0f);
        bld_drop();
    }
    if (input_pressed(KEY_Y)) bld_toggle_sym();
    if (input_pressed(KEY_START)) bld_open_modal(BM_MENU);
    if (input_pressed(KEY_DUP)) bld_stage_selected(1);
    if (input_pressed(KEY_DDOWN)) bld_stage_selected(-1);
    if (!bld_size_open()) {   // D-pad left / right: UNDO / REDO, but with the size rows up they resize
        if (input_pressed(KEY_DLEFT)) bld_undo();
        if (input_pressed(KEY_DRIGHT)) bld_redo();
    }
    // L/R zoom and circle pad pan act on the top view
    if (input_is_held(KEY_L)) g_bld.topZoom /= 1.0f + 1.5f * dt;
    if (input_is_held(KEY_R)) g_bld.topZoom *= 1.0f + 1.5f * dt;
    if (g_bld.topZoom < 0.3f) g_bld.topZoom = 0.3f;
    if (g_bld.topZoom > 6.0f) g_bld.topZoom = 6.0f;
    float sp = 160.0f * dt / g_bld.topCam.scale;
    g_bld.topPanX += input_cpad_x() * sp;
    g_bld.topPanY += input_cpad_y() * sp;
}

static void update_buttons(void) {
    float x, y, w, h;
    if (!g_bld.stageMode && !bld_paint_mode()) {
        for (int c = 0; c < CAT_COUNT; c++) {
            if (!bl_cat_visible(c)) continue;   // LEGACY has no tab unless the debug menu is on
            bl_tab_rect(c, &x, &y, &w, &h);
            if (ui_tap(x, y, w, h)) {
                g_bld.cat = c;
                g_bld.scroll = 0.0f;
                g_bld.hover = -1;
                if (c == CAT_LEGACY) bld_legacy_popup_open();
            }
        }
    }
    if (tap_rect(bld_zoom_rect, 0)) g_bld.botZoom *= 1.4f;
    if (tap_rect(bld_zoom_rect, 1)) g_bld.botZoom /= 1.4f;
    if (g_bld.botZoom < 0.4f) g_bld.botZoom = 0.4f;
    if (g_bld.botZoom > 5.0f) g_bld.botZoom = 5.0f;
    bld_menu_btn_rect(&x, &y, &w, &h);
    if (ui_tap(x, y, w, h)) bld_open_modal(BM_MENU);
    bld_paint_update();
    if (tap_rect(bld_bar_rect, 5)) {
        bld_paint_set(0);
        g_bld.stageMode = !g_bld.stageMode;
        g_bld.selStage = -1;
        g_bld.sScroll = 0.0f;
        log_printf("builder: stage mode %d (%d stages)", g_bld.stageMode, g_bld.nStages);
    }
    if (g_bld.stageMode) {
        if (tap_rect(bld_strip_rect, 3)) bld_stage_add();
        if (tap_rect(bld_strip_rect, 4) && g_bld.selStage >= 0) bld_stage_del();
    }
    if (!g_bld.stageMode) {   // the strip under the part list: SYM and MARKS toggles, FLIP
        if (tap_rect(bld_strip_rect, 0)) bld_toggle_sym();
        if (tap_rect(bld_strip_rect, 1)) g_bld.marks = !g_bld.marks;
        if (bld_menu_enabled(BMI_FLIP) && tap_rect(bld_strip_rect, 2)) bld_flip_selected();
    }
    if (tap_rect(bld_bar_rect, 3)) bld_undo();
    if (tap_rect(bld_bar_rect, 4)) bld_redo();
    if (tap_rect(bld_bar_rect, 6)) bld_go();
}

static int s_rowPushed;   // this stage-row drag already took its undo snapshot

// Stage list: tap selects a row, drag scrolls, press-and-hold then drag reorders.
static void update_stage_touch(int ty, float dt) {
    Craft *bp = &g_game.blueprint;
    if (input_touch_held()) {
        if (!g_bld.rowDrag && !g_bld.moved && g_bld.rowDown >= 0) {
            g_bld.rowHoldT += dt;
            if (g_bld.rowHoldT >= BLD_HOLD_S) {
                g_bld.rowDrag = 1;
                s_rowPushed = 0;
                g_bld.selStage = g_bld.rowDown;
                log_printf("builder: stage row %d held, dragging", g_bld.rowDown + 1);
            }
        }
        if (g_bld.rowDrag) {
            int to = bl_stage_drag_target((float)ty, g_bld.sScroll, g_bld.nStages);
            if (to >= 0 && to != g_bld.selStage) {
                if (!s_rowPushed) s_rowPushed = bld_undo_push();   // once per drag
                bpe_stage_move(bp, g_bld.selStage, to);
                log_printf("builder: stage %d moved to %d", g_bld.selStage + 1, to + 1);
                g_bld.selStage = to;
                g_bld.manualStages = 1;
                bld_after_edit();
            }
        } else if (g_bld.moved) {
            float m = bl_stage_max_scroll(g_bld.nStages);
            g_bld.sScroll -= (float)input_touch_dy();
            if (g_bld.sScroll > m) g_bld.sScroll = m;
            if (g_bld.sScroll < 0.0f) g_bld.sScroll = 0.0f;
        }
        return;
    }
    if (g_bld.rowDrag) {   // let go of a dragged row
        g_bld.rowDrag = 0;
        return;
    }
    if (!g_bld.moved) {    // tap: select that stage (below the rows: none)
        g_bld.selStage = g_bld.rowDown;
        log_printf("builder: stage %d selected", g_bld.selStage + 1);
    }
}

// The stylus at (tx,ty) while a placed part is carried: over the picker = delete zone.
void bld_carry_move(int tx, int ty) {
    float lx, ly;
    touch_to_local(tx, ty, &lx, &ly);
    g_bld.overDel = bl_in_delete_zone((float)tx, (float)ty);
    if (g_bld.carryWhole) {
        g_bld.ghostOn = !g_bld.overDel;   // red: it cannot go anywhere else
        g_bld.gValid = 0;
        g_bld.gSx = g_bld.gx = lx;
        g_bld.gSy = g_bld.gy = ly;
    } else if (g_bld.overDel || !over_view_x(tx) || ty >= BL_VIEW_Y + BL_VIEW_H) {
        g_bld.ghostOn = 0;
    } else {
        bld_carry_ghost(lx, ly);
    }
}

// Part list, build view, stage list. A part only leaves the list by pressing on its row and
// dragging it out SIDEWAYS in the same touch (a vertical drag scrolls the list, a tap only selects
// it and shows its numbers); a touch that starts on the build view only pans, or takes the part
// under the stylus off the craft: nothing is ever placed by a tap or a pan.
static void update_touch(float dt) {
    int tx = input_touch_x(), ty = input_touch_y();
    int ids[P_COUNT];
    int n = bl_cat_parts(g_bld.cat, ids, P_COUNT);
    if (input_touch_down()) {
        g_bld.downX = tx;
        g_bld.downY = ty;
        g_bld.moved = 0;
        g_bld.dragFromGrid = 0;
        g_bld.gridMode = BLG_UNDECIDED;
        g_bld.viewTouch = 0;
        g_bld.rowTouch = 0;
        g_bld.rowDrag = 0;
        g_bld.rowHoldT = 0.0f;
        g_bld.partTouch = -1;
        g_bld.tagTouch = 0;
        if ((g_bld.sizeTouch = bld_size_hit(tx, ty)) != 0) return;   // the size panel's buttons
        int cell = g_bld.stageMode || bld_paint_mode() ? -1 : bl_grid_hit((float)tx, (float)ty, g_bld.scroll, n);
        if (in_stage_list(tx, ty)) {
            g_bld.rowTouch = 1;
            g_bld.rowDown = bl_stage_row_hit((float)ty, g_bld.sScroll, g_bld.nStages);
        } else if (cell >= 0) {   // select + show the numbers; nothing is in hand yet
            g_bld.hover = ids[cell];
            g_bld.picked = -1;
            g_bld.ghostOn = 0;
            g_bld.dragFromGrid = 1;
            bld_select(-1);
        } else if (in_view(tx, ty)) {
            g_bld.viewTouch = 1;
            float px, py;
            touch_to_local(tx, ty, &px, &py);
            g_bld.partTouch = bld_tag_hit(tx, ty);
            g_bld.tagTouch = g_bld.partTouch >= 0;
            if (!g_bld.tagTouch) g_bld.partTouch = bld_pick(px, py);
        }
    }
    if (!input_touch_held() && !input_touch_up()) return;
    if (g_bld.sizeTouch) return;
    if (abs(tx - g_bld.downX) > MOVE_PX || abs(ty - g_bld.downY) > MOVE_PX) g_bld.moved = 1;
    if (g_bld.rowTouch) {
        update_stage_touch(ty, dt);
        return;
    }
    int inView = over_view_x(tx) && ty < BL_VIEW_Y + BL_VIEW_H;
    float lx, ly;
    touch_to_local(tx, ty, &lx, &ly);
    if (g_bld.carrying) {   // a placed part on the stylus: over the picker = delete
        bld_carry_move(tx, ty);
        if (input_touch_up()) bld_carry_end(1);
        return;
    }
    if (g_bld.dragFromGrid) {
        if (g_bld.gridMode == BLG_UNDECIDED && input_touch_held())
            g_bld.gridMode = bl_grid_gesture(tx - g_bld.downX, ty - g_bld.downY);
        if (g_bld.gridMode == BLG_PULL) {   // dragged out of the list: the part follows the stylus
            g_bld.picked = g_bld.hover;
            if (inView) bld_ghost_at(lx, ly);
            else g_bld.ghostOn = 0;
            if (input_touch_up()) {         // placed only where it was let go, in the view
                if (inView && g_bld.ghostOn) bld_drop();
                g_bld.picked = -1;
                g_bld.ghostOn = 0;
            }
            return;
        }
        g_bld.ghostOn = 0;
        if (g_bld.gridMode == BLG_SCROLL && input_touch_held())
            g_bld.scroll = bl_grid_clamp_scroll(g_bld.scroll - (float)input_touch_dy(), n);
        if (input_touch_up())   // let go: rest on whole rows so every shown cell is drawn and tappable
            g_bld.scroll = bl_grid_snap_scroll(g_bld.scroll, n);
        return;
    }
    if (!g_bld.viewTouch) return;
    if (input_touch_held() && g_bld.moved) {
        if (g_bld.partTouch >= 0) {   // dragging a placed part: take it off the design
            int part = g_bld.partTouch;
            g_bld.partTouch = -1;
            if (g_bld.tagTouch) bld_carry_piece(part);
            else bld_carry_start(part);
            return;
        }
        // drag on empty space: pan the placement view (never places anything)
        g_bld.botPanX -= (float)input_touch_dx() / g_bld.botCam.scale;
        g_bld.botPanY += (float)input_touch_dy() / g_bld.botCam.scale;
    }
    if (input_touch_up() && !g_bld.moved) {
        float px, py;
        if (g_bld.tagTouch) {
            bld_tag_tapped();
            return;
        }
        touch_to_local(g_bld.downX, g_bld.downY, &px, &py);
        int part = bld_pick(px, py);
        if (part >= 0) g_bld.hover = -1;
        if (g_bld.stageMode && g_bld.selStage >= 0 && part >= 0) bld_stage_tap(part);
        else bld_select(part);
    }
}

static void builder_enter(void *arg) {
    (void)arg;
    static int once;
    if (!once) {
        once = 1;
        memset(&g_bld, 0, sizeof g_bld);
        g_bld.sym = 1;
        g_bld.marks = 1;
        bld_reset_view();
        bld_register_cmds();
        bld_scan_slots();   // the only full scan: saves refresh their own slot
    }
    g_bld.picked = g_bld.hover = g_bld.sel = -1;
    g_bld.ghostOn = 0;
    g_bld.modal = BM_NONE;
    g_bld.carrying = g_bld.carryWhole = g_bld.overDel = 0;
    g_bld.partTouch = -1;
    g_bld.viewTouch = g_bld.sizeTouch = g_bld.tagTouch = 0;   // a touch that began before the scene was left is over
    g_bld.dragFromGrid = g_bld.gridMode = g_bld.moved = 0;
    g_bld.stageMode = 0;
    bld_paint_set(0);
    g_bld.selStage = -1;
    g_bld.nStages = 0;
    g_bld.sScroll = 0.0f;
    g_bld.rowTouch = g_bld.rowDrag = 0;
    g_bld.goT = 0.0f;
    g_bld.goWarned = 0;
    g_bld.gEarth = (float)body_surface_g(BODY_EARTH);
#ifdef AUTOTEST   // emulator scripts expect an empty builder, unless one asks ("cmd bp_autosave 1")
    int bld_autosave_restore_on(void);   // builder_io.c
    int restore = bld_autosave_restore_on();
#else
    int restore = 1;
#endif
    if (restore && g_game.blueprint.nparts == 0 && bld_autosave_load())
        bld_toast("RESTORED YOUR LAST DESIGN", 0);
    bld_legacy_gate();            // before the first picker draw: the debug menu may have changed since
    bld_undo_enter();         // a design other than the one left behind starts a new history
    g_bld.manualStages = 0;   // re-derived for whatever design is here now (a loaded flight)
    if (g_game.blueprint.nparts > 0) {
        // A design keeps its own stages: if they differ from the automatic plan the
        // player made them, so do not overwrite.
        static Craft tmp;
        tmp = g_game.blueprint;
        blueprint_layout(&tmp);
        blueprint_autostage(&tmp);
        for (int i = 0; i < tmp.nparts; i++)
            if (tmp.parts[i].stage != g_game.blueprint.parts[i].stage) g_bld.manualStages = 1;
    }
    bld_after_edit();
    log_printf("builder: enter, %d parts, g=%.2f", g_game.blueprint.nparts, (double)g_bld.gEarth);
}

static void builder_leave(void) {
    if (g_bld.carrying) bld_carry_end(0);   // never autosave a design with a part off it
    bld_undo_seal();
    bld_qr_close();                         // camera off
    bld_autosave_save();
}

static void builder_draw_bottom(void) {
    bld_legacy_gate();
    bld_qr_draw_bottom();
    bld_legacy_popup_draw();
}

static void builder_update(float dt) {
    ui_update();
    bld_legacy_gate();
    if (g_bld.msgT > 0.0f) g_bld.msgT -= dt;
    if (bld_confirm_update()) return;   // "REPLACE CURRENT FLIGHT?" is up (builder_confirm.c)
    if (bld_legacy_popup_update()) return;   // the LEGACY tab warning is up (builder_legacy.c)
    bld_fit_fairings();
    if (bld_qr_update(dt)) return;      // a QR view is up (builder_qr.c)
    if (g_bld.goT > 0.0f) {             // GO pressed: the no-stage warning shows, then launch
        bld_go_update(dt);
        return;
    }
    if (g_bld.modal != BM_NONE) {
        bld_update_modal();
    } else if (g_bld.carrying) {
        update_touch(dt);   // buttons and keys wait until the dragged part is let go
    } else {
        update_keys(dt);
        bld_size_update();
        update_buttons();
        update_touch(dt);
    }
    bld_update_cameras();
}

const Scene scene_builder = {
    .name = "builder",
    .enter = builder_enter,
    .leave = builder_leave,
    .update = builder_update,
    .draw_top = bld_qr_draw_top,              // bld_draw_top unless a QR view is up
    .draw_bottom = builder_draw_bottom,       // bld_qr_draw_bottom (confirm dialog + QR views) + the LEGACY warning
};
