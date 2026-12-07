// builder_qr_draw.c - the QR views (builder_qr.h): the code on a white top screen, the camera
// preview, and the bottom-screen panels in the look of the builder's SAVE / LOAD dialogs.
#include <stdio.h>
#include "builder.h"
#include "builder_confirm.h"
#include "builder_qr.h"
#include "game.h"
#include "worldsave_fmt.h"
#include "../core/touchgate.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../sim/blueprint_qr.h"
#include "../ui/ui.h"

static const char *const s_ecl = "LMQH";

static void modal_btn(int k, int icon, const char *label) {
    float x, y, w, h;
    bld_modal_rect(k, &x, &y, &w, &h);
    bld_icon_button(x, y, w, h, icon, label, 0);
}

void bld_qr_draw_top(void) {
    font_set_tall(false);   // bigger text: the stats and card panels have 9 px rows, no room
    if (g_bqr.view == QV_SHARE) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, COL_WHITE);
        if (g_bqr.ms > 0) {   // whole pixels: every module the same size on screen
            int n = g_bqr.codeTex.w * g_bqr.ms;
            greytex_draw(&g_bqr.codeTex, (float)((TOP_W - n) / 2), (float)((TOP_H - n) / 2),
                         (float)g_bqr.ms);
        } else if (g_bqr.making) {
            font_draw(200.0f, 120.0f, 1.0f, RGB(60, 60, 60), FONT_CENTER | FONT_VCENTER, "MAKING THE CODE...");
        } else {
            char l2[40], l3[40];
            const char *l1 = "THIS DESIGN DOES NOT FIT ONE CODE";
            l2[0] = l3[0] = 0;
            if (g_bqr.failWhy == BPQR_FIT_TOO_BIG) {   // the exact sizes: how far over, so the player knows how much to cut
                snprintf(l2, sizeof l2, "IT NEEDS %d CHARACTERS", g_bqr.failChars);
                snprintf(l3, sizeof l3, "ONE CODE HOLDS %d", g_bqr.failMax);
            } else if (g_bqr.failWhy == BPQR_FIT_EMPTY) l1 = "NOTHING TO SHARE YET";
            else if (g_bqr.failWhy == BPQR_FIT_TOO_MANY) l1 = "TOO MANY PARTS TO SHARE";
            else if (g_bqr.failWhy == BPQR_FIT_BAD_PART) l1 = "A PART CANNOT BE SHARED";
            font_draw(200.0f, l2[0] ? 100.0f : 120.0f, 1.0f, RGB(60, 60, 60), FONT_CENTER | FONT_VCENTER, l1);
            if (l2[0]) font_draw(200.0f, 124.0f, 1.0f, RGB(60, 60, 60), FONT_CENTER | FONT_VCENTER, l2);
            if (l3[0]) font_draw(200.0f, 144.0f, 1.0f, RGB(60, 60, 60), FONT_CENTER | FONT_VCENTER, l3);
        }
        return;
    }
    if (g_bqr.view == QV_SCAN) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, COL_BLACK);
        if (g_bqr.frames > 0) greytex_draw(&g_bqr.camTex, 40.0f, 0.0f, 1.0f);
        else
            font_draw(200.0f, 120.0f, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER,
                      g_bqr.camOk ? "STARTING THE CAMERA..." : "NO CAMERA");
        uint32_t c = RGBA(255, 168, 64, 200);   // aim box corners
        for (int i = 0; i < 4; i++) {
            float x = i & 1 ? 300.0f : 100.0f, y = i & 2 ? 210.0f : 30.0f;
            float sx = i & 1 ? -1.0f : 1.0f, sy = i & 2 ? -1.0f : 1.0f;
            draw_rect(sx > 0 ? x : x - 20.0f, y - (sy > 0 ? 0.0f : 2.0f), 20.0f, 2.0f, c);
            draw_rect(x - (sx > 0 ? 0.0f : 2.0f), sy > 0 ? y : y - 20.0f, 2.0f, 20.0f, c);
        }
        return;
    }
    bld_draw_top();
}

static void slot_grid(void) {
    for (int k = 0; k < BLD_SLOTS; k++) {
        float x, y, w, h;
        bld_modal_rect(k, &x, &y, &w, &h);
        int bad = g_bld.slotParts[k] == BLD_SLOT_DAMAGED, empty = g_bld.slotParts[k] < 0 && !bad;
        draw_panel(x, y, w, h, ui_touching(x, y, w, h) ? RGBA(70, 78, 88, 230) : UI_PANEL_FILL,
                   UI_PANEL_EDGE);
        font_drawf(x + 4.0f, y + 5.0f, 1.0f, empty ? UI_DIM : UI_ACCENT, FONT_LEFT, "%d", k + 1);
        char nm[20], fit[12];
        wsfmt_display_name(nm, (int)sizeof nm, g_bld.slotName[k], "");
        saveslots_fit(fit, sizeof fit, nm, 9);   // 74 px cell: 9 letters from x+14
        if (empty)
            font_draw(x + w * 0.5f + 6.0f, y + h * 0.5f, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER, "EMPTY");
        else if (bad)
            font_draw(x + 14.0f, y + 5.0f, 1.0f, UI_BAD, FONT_LEFT, "DAMAGED");
        else {
            font_draw(x + 14.0f, y + 5.0f, 1.0f, UI_TEXT, FONT_LEFT, fit);
            font_drawf(x + 14.0f, y + 17.0f, 1.0f, UI_DIM, FONT_LEFT, "%d PARTS", g_bld.slotParts[k]);
        }
    }
}

static void draw_view_bottom(void) {
    char nm[20];
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGBA(0, 0, 0, 150));
    ui_panel(34.0f, 36.0f, 252.0f, 172.0f);
    switch (g_bqr.view) {
    case QV_SHARE:
        font_draw(160.0f, 46.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "SHARE AS QR");
        wsfmt_display_name(nm, (int)sizeof nm, g_game.blueprint.name, "ROCKET");
        font_drawf(160.0f, 76.0f, 1.0f, UI_ACCENT, FONT_CENTER, "%s  (%d PARTS)", nm,
                   g_game.blueprint.nparts);
        font_draw(160.0f, 96.0f, 1.0f, UI_DIM, FONT_CENTER, "ON ANOTHER 3DS: BUILDER MENU, LOAD,");
        font_draw(160.0f, 108.0f, 1.0f, UI_DIM, FONT_CENTER, "SCAN QR, THEN POINT ITS CAMERA");
        font_draw(160.0f, 120.0f, 1.0f, UI_DIM, FONT_CENTER, "AT THE TOP SCREEN.");
        if (g_bqr.ms > 0)
            font_drawf(160.0f, 144.0f, 1.0f, UI_DIM, FONT_CENTER, "CODE VERSION %d-%c", g_bqr.ver,
                       s_ecl[g_bqr.ecl & 3]);
        modal_btn(BLD_MODAL_NO,SPR_UI_BACK, "BACK");
        return;
    case QV_SCAN:
        font_draw(160.0f, 46.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "SCAN QR");
        font_draw(160.0f, 80.0f, 1.0f, UI_DIM, FONT_CENTER, "POINT THE OUTER CAMERA AT A");
        font_draw(160.0f, 92.0f, 1.0f, UI_DIM, FONT_CENTER, "SHARED DESIGN CODE. HOLD IT STEADY");
        font_draw(160.0f, 104.0f, 1.0f, UI_DIM, FONT_CENTER, "WITH THE CODE INSIDE THE CORNERS.");
        if (!g_bqr.camOk && g_bqr.frames == 0)
            font_draw(160.0f, 132.0f, 1.0f, UI_BAD, FONT_CENTER, "THE CAMERA COULD NOT BE STARTED");
        else if (g_bqr.noteT > 0.0f)
            font_draw(160.0f, 132.0f, 1.0f, UI_BAD, FONT_CENTER, "THAT CODE IS NOT A DESIGN");
        else
            font_draw(160.0f, 132.0f, 1.0f, UI_ACCENT, FONT_CENTER, "LOOKING FOR A CODE...");
        modal_btn(BLD_MODAL_NO,SPR_UI_CROSS, "CANCEL");
        return;
    case QV_PICK:
        wsfmt_display_name(nm, (int)sizeof nm, g_bqr.found.name, "ROCKET");
        font_drawf(160.0f, 42.0f, 1.0f, UI_GOOD, FONT_CENTER, "FOUND %s (%d PARTS)", nm,
                   g_bqr.found.nparts);
        font_draw(160.0f, 54.0f, 1.0f, UI_TEXT, FONT_CENTER, "PICK A SLOT FOR IT");
        slot_grid();
        modal_btn(BLD_MODAL_NO,SPR_UI_CROSS, "CANCEL");
        return;
    case QV_CONFIRM: {
        int k = g_bqr.pendSlot;
        font_drawf(160.0f, 80.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "SAVE OVER SLOT %d?", k + 1);
        if (g_bld.slotParts[k] == BLD_SLOT_DAMAGED)
            font_draw(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "A DAMAGED DESIGN WILL BE REPLACED.");
        else {
            wsfmt_display_name(nm, (int)sizeof nm, g_bld.slotName[k], "DESIGN");
            font_drawf(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "REPLACES %s (%d PARTS).",   // 252 px panel: a 15 letter name and 120 parts is 37 letters
                       nm, g_bld.slotParts[k]);
        }
        font_draw(160.0f, 122.0f, 1.0f, UI_DIM, FONT_CENTER, "A = YES   B = NO");
        modal_btn(BLD_MODAL_YES,SPR_UI_CHECK, "YES");
        modal_btn(BLD_MODAL_NO,SPR_UI_CROSS, "NO");
        return;
    }
    default: return;
    }
}

unsigned bld_layers_open(void) {
    return (g_bld.modal != BM_NONE ? TG_OPEN(TG_MODAL) : 0u) | (bld_confirm_is_open() ? TG_OPEN(TG_CONFIRM) : 0u) |
           (g_bqr.view != QV_OFF ? TG_OPEN(TG_QR) : 0u);
}

void bld_qr_draw_bottom(void) {
    bld_confirm_draw_bottom();
    unsigned open = bld_layers_open();
    if (g_bqr.view != QV_OFF) {
        touchgate_for(open, TG_QR);
        draw_view_bottom();
        touchgate_set(0);   // the gate only lives inside this draw
        return;
    }
    if (g_bld.modal == BM_SAVE || g_bld.modal == BM_LOAD) {   // the entry button on the lists
        float x, y, w, h;
        bqr_button_rect(&x, &y, &w, &h);
        int share = g_bld.modal == BM_SAVE;
        touchgate_for(open, TG_MODAL);
        bld_icon_button(x, y, w, h, -1, share ? "SHARE AS QR" : "SCAN QR",
                        share && g_game.blueprint.nparts == 0 ? UI_DISABLED : 0);
    }
    touchgate_set(0);
}
