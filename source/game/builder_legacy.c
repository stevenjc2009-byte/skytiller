// builder_legacy.c - the LEGACY tab: debug-menu gate, warning popup, and the fairing auto-fit (2026-12-07). Tapping the LEGACY tab (only
// there while the debug menu is on) says what is in it. Same look as builder_confirm.c: dimmed
// screen, panel, one button. Bottom screen only.
#include <3ds.h>

#include "builder.h"
#include "game.h"
#include "../sim/blueprint_edit.h"
#include "../sim/fairing.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define LG_BTN_X 100.0f
#define LG_BTN_Y 158.0f
#define LG_BTN_W 120.0f
#define LG_BTN_H 32.0f

static int s_open;

// LEGACY parts + tab only while the debug menu is on (the same flag as the debug menu itself).
void bld_legacy_gate(void) {
    bl_set_legacy(g_game.settings.debugMenu);
    if (!bl_cat_visible(g_bld.cat)) g_bld.cat = 0;
}

// The fairing: the player only places a disc; its two shell halves are derived from the stack above it
// after every edit (fairing.c fairing_autofit). Runs each frame, does nothing once fitted. Skipped
// while a part is off the design (the design is incomplete then) and while GO is counting down.
void bld_fit_fairings(void) {
    Craft *bp = &g_game.blueprint;
    int n0 = bp->nparts;
    if (g_bld.carrying || g_bld.goT > 0.0f || bp->nparts == 0) return;
    if (fairing_autofit(bp) == 0) return;
    if (g_bld.manualStages) bpe_stage_new_from(bp, n0);   // a new half gets a stage like a placed part
    if (bp->nparts < n0 || g_bld.sel >= bp->nparts) g_bld.sel = -1;   // halves were removed: indices shifted
    bld_after_edit();
    log_printf("builder: fairing fitted, %d parts", bp->nparts);
}

void bld_legacy_popup_open(void) {
    s_open = 1;
    log_printf("builder: LEGACY tab warning up");
}

int bld_legacy_popup_is_open(void) { return s_open; }

int bld_legacy_popup_update(void) {
    if (!s_open) return 0;
    if (input_pressed(KEY_A) || input_pressed(KEY_B) || ui_tap(LG_BTN_X, LG_BTN_Y, LG_BTN_W, LG_BTN_H))
        s_open = 0;
    return 1;
}

void bld_legacy_popup_draw(void) {
    if (!s_open) return;
    draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
    ui_panel(10, 40, 300, 156);
    font_draw(160, 52, 1.0f, RGB(206, 160, 255), FONT_CENTER | FONT_BIG, "LEGACY PARTS");
    font_draw(160, 82, 1.0f, UI_TEXT, FONT_CENTER, "THESE MAY NOT WORK AS INTENDED.");
    font_draw(160, 98, 1.0f, UI_TEXT, FONT_CENTER, "THEY ARE KEPT FOR FUN AND ARE");
    font_draw(160, 110, 1.0f, UI_TEXT, FONT_CENTER, "NOT MAINTAINED.");
    font_draw(160, 134, 1.0f, UI_DIM, FONT_CENTER, "SHOWN ONLY WHILE THE DEBUG MENU IS ON.");
    ui_button(LG_BTN_X, LG_BTN_Y, LG_BTN_W, LG_BTN_H, -1, "OK", 0);
}
