// builder_menu.c - the builder's button rectangles (shared with builder_bot.c), the menu
// (top-right button / START) and the save / load / clear / overwrite dialogs. Split out of
// builder.c on 2026-12-02 to keep it under 400 lines.
#include "builder.h"
#include "builder_site.h"
#include "game.h"
#include "netteam.h"
#include "scene.h"
#include "../core/siteui.h"
#include "../core/uiopt.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../sim/part_flip.h"
#include "../sim/terrain.h"
#include "../ui/ui.h"

static int tap_rect(void (*rect)(int, float *, float *, float *, float *), int k) {
    float x, y, w, h;
    rect(k, &x, &y, &w, &h);
    return ui_tap(x, y, w, h);
}

// Bottom-screen button rectangles shared with builder_bot.c (via the same maths).
void bld_bar_rect(int k, float *x, float *y, float *w, float *h) {
    *w = 44.0f;
    *h = (float)BL_BAR_H - 2.0f;
    *x = uiopt_mx(2.0f + (float)k * 45.3f, *w);
    *y = (float)BL_BAR_Y + 1.0f;
}
void bld_strip_rect(int k, float *x, float *y, float *w, float *h) {   // the strip under the part list
    // SYM, MARKS, FLIP (text + 6 px); stage mode: +, -
    static const float k_x[5] = { 2.0f, 52.0f, 96.0f, 2.0f, 67.0f }, k_w[5] = { 48.0f, 42.0f, 34.0f, 63.0f, 63.0f };
    *w = k_w[k];
    *h = (float)BL_BAR_H - 2.0f;
    *x = bl_left_x() + k_x[k];
    *y = (float)BL_BAR_Y + 1.0f;
}
void bld_menu_btn_rect(float *x, float *y, float *w, float *h) {   // view top-right corner
    *w = *h = 22.0f;
    *x = uiopt_mx((float)(BL_VIEW_X + BL_VIEW_W) - 24.0f, *w);
    *y = (float)BL_VIEW_Y + 2.0f;
}
void bld_zoom_rect(int k, float *x, float *y, float *w, float *h) {   // view: 0 + / 1 -, left of the menu
    *w = *h = 22.0f;
    *x = uiopt_mx((float)(BL_VIEW_X + BL_VIEW_W) - 48.0f - (float)k * 24.0f, *w);
    *y = (float)BL_VIEW_Y + 2.0f;
}
void bld_modal_rect(int k, float *x, float *y, float *w, float *h) {
    // k 0..8 = slots (3 x 3 grid, core/saveslots.c), then BLD_MODAL_NO = close/no, BLD_MODAL_YES = yes
    if (k < BLD_SLOTS) {
        SlotRect r;
        saveslots_bld_rect(k, &r);
        *x = r.x; *y = r.y; *w = r.w; *h = r.h;
    } else {
        *w = 70.0f; *h = 26.0f;
        *x = k == BLD_MODAL_NO ? 206.0f : 44.0f;   // aligned to the slot grid edges (44..276)
        *y = 174.0f;
    }
}
// Menu rows BMI_*: 8 alone (the old geometry), 9 in a session (TEAM too) at a tighter pitch, rows never smaller
// (core/siteui.c siteui_menu_rect, tested to fit the panel).
int bld_menu_visible(int k) { return k != BMI_TEAM || g_game.online; }
int bld_menu_rows(void) { return g_game.online ? BMI_COUNT : BMI_COUNT - 1; }
void bld_menu_rect(int k, float *x, float *y, float *w, float *h) {
    SuRect r;
    siteui_menu_rect(k, bld_menu_rows(), &r);
    *x = r.x; *y = r.y; *w = r.w; *h = r.h;
}
int bld_menu_enabled(int k) {
    const Craft *bp = &g_game.blueprint;
    if (k == BMI_CLEAR) return bp->nparts > 0;
    if (k == BMI_FLIP)
        return g_bld.sel >= 0 && g_bld.sel < bp->nparts &&
               part_flip_ok(bp->parts[g_bld.sel].def);   // plain stack parts only (part_flip.h)
    return 1;
}

void bld_open_modal(int m) {
    g_bld.modal = m;   // the slot list is kept current by bld_save_slot, no rescan here
    if (m == BM_MENU) log_printf("builder: menu open");
}

void bld_set_sym(int on) {
    if (g_bld.sym == on) return;
    g_bld.sym = on;
    bld_toast(on ? "SYMMETRY ON" : "SYMMETRY OFF", 0);
}

void bld_toggle_sym(void) { bld_set_sym(!g_bld.sym); }

// The menu (top-right button / START): the old bar's BACK SAVE LOAD CLEAR AUTO, plus FLIP PART and
// RESUME. Symmetry moved to the strip under the part list (2026-12-02).
static void update_menu(void) {
    if (input_pressed(KEY_B) || input_pressed(KEY_START) || tap_rect(bld_menu_rect, BMI_RESUME)) {
        g_bld.modal = BM_NONE;
        log_printf("builder: menu closed");
        return;
    }
    for (int k = 1; k < BMI_COUNT; k++) {
        if (!bld_menu_visible(k) || !bld_menu_enabled(k) || !tap_rect(bld_menu_rect, k)) continue;
        log_printf("builder: menu item %d", k);
        switch (k) {
        case BMI_SAVE: bld_open_modal(BM_SAVE); break;
        case BMI_LOAD: bld_open_modal(BM_LOAD); break;
        case BMI_CLEAR: bld_open_modal(BM_CLEAR); break;
        case BMI_AUTO: g_bld.modal = BM_NONE; bld_autostage(); break;
        case BMI_FLIP: g_bld.modal = BM_NONE; bld_flip_selected(); break;
        case BMI_SITE: bld_site_open(); break;   // CHANGE LAUNCH SITE (alone and online)
        case BMI_TEAM:
            netteam_show(NTM_MAIN);
            g_bld.modal = netteam_page() ? BM_TEAM : BM_NONE;
            break;
        case BMI_QUIT:
            g_bld.modal = BM_NONE;
            if (!scene_set_by_name("menu", NULL)) bld_toast("NO MENU YET", 1);
            break;
        default: break;
        }
        return;
    }
}

void bld_update_modal(void) {
    if (g_bld.modal == BM_MENU) {
        update_menu();
        return;
    }
    if (g_bld.modal == BM_SITE) {
        bld_site_update();
        return;
    }
    if (g_bld.modal == BM_TEAM) {
        if (input_pressed(KEY_B)) netteam_show(NTM_CLOSED);
        if (netteam_page()) netteam_update();
        if (!netteam_page()) g_bld.modal = BM_NONE;
        return;
    }
    if (input_pressed(KEY_B) || tap_rect(bld_modal_rect, BLD_MODAL_NO)) {
        // NO goes back to the list
        g_bld.modal = g_bld.modal == BM_OVERWRITE ? BM_SAVE : g_bld.modal == BM_REPLACE ? BM_LOAD : BM_NONE;
        return;
    }
    if (g_bld.modal == BM_OVERWRITE) {
        if (input_pressed(KEY_A) || tap_rect(bld_modal_rect, BLD_MODAL_YES)) {
            bld_save_slot(g_bld.pendSlot);
            g_bld.modal = BM_NONE;
        }
        return;
    }
    if (g_bld.modal == BM_REPLACE) {
        if (input_pressed(KEY_A) || tap_rect(bld_modal_rect, BLD_MODAL_YES)) {
            bld_load_slot(g_bld.pendSlot);
            g_bld.modal = BM_NONE;
        }
        return;
    }
    if (g_bld.modal == BM_CLEAR) {
        if (input_pressed(KEY_A) || tap_rect(bld_modal_rect, BLD_MODAL_YES)) {
            bld_clear();
            g_bld.modal = BM_NONE;
        }
        return;
    }
    if (g_bld.modal == BM_LOAD) {
        bld_starter_tap();
        if (g_bld.modal != BM_LOAD) return;
    }
    for (int k = 0; k < BLD_SLOTS; k++) {
        if (!tap_rect(bld_modal_rect, k)) continue;
        if (g_bld.modal == BM_SAVE && g_bld.slotParts[k] != -1) {
            g_bld.pendSlot = k;            // a saved design is there: ask first
            g_bld.modal = BM_OVERWRITE;
            return;
        }
        if (g_bld.modal == BM_SAVE) bld_save_slot(k);
        else if (g_bld.slotParts[k] >= 0) {
            if (bld_design_dirty()) {      // unsaved work would be lost: ask first
                g_bld.pendSlot = k;
                g_bld.modal = BM_REPLACE;
                return;
            }
            bld_load_slot(k);
        }
        else if (g_bld.slotParts[k] == BLD_SLOT_DAMAGED) { bld_toast("THAT DESIGN IS DAMAGED", 1); return; }
        else { bld_toast("THAT SLOT IS EMPTY", 1); return; }
        g_bld.modal = BM_NONE;
        return;
    }
}
