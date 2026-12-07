// builder_starters.c - the built-in designs (sim/starters.h) in the LOAD dialog. They are never saved to
// or deleted: SAVE only ever writes one of the nine slots.
#include "builder.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/starters.h"
#include "../ui/ui.h"

void bld_starter_rect(int k, float *x, float *y, float *w, float *h) {   // a row above the slots
    *w = 72.0f;
    *h = 30.0f;
    *x = 44.0f + (float)k * 80.0f;
    *y = 36.0f;
}

void bld_starter_draw(void) {
    for (int k = 0; k < STARTER_COUNT; k++) {
        float x, y, w, h;
        bld_starter_rect(k, &x, &y, &w, &h);
        draw_panel(x, y, w, h, ui_touching(x, y, w, h) ? RGBA(70, 78, 88, 230) : RGBA(40, 60, 84, 225),
                   UI_PANEL_EDGE);
        font_draw(x + w * 0.5f, y + 5.0f, 1.0f, UI_TEXT, FONT_CENTER, starter_name(k));
        font_draw(x + w * 0.5f, y + 17.0f, 1.0f, UI_DIM, FONT_CENTER, "BUILT-IN");
    }
}

void bld_starter_tap(void) {
    for (int k = 0; k < STARTER_COUNT; k++) {
        float x, y, w, h;
        bld_starter_rect(k, &x, &y, &w, &h);
        if (!ui_tap(x, y, w, h)) continue;
        if (bld_design_dirty()) {      // unsaved work would be lost: ask first
            g_bld.pendSlot = BLD_SLOTS + k;
            g_bld.modal = BM_REPLACE;
        } else {
            bld_load_slot(BLD_SLOTS + k);
            g_bld.modal = BM_NONE;
        }
        return;
    }
}
