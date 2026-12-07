// builder_bot.c - builder bottom screen (building only, readouts are on the top):
// placement view over the full height on the right (menu + zoom buttons top-right,
// STAGES + GO bottom-right), category tabs + part grid or the stage list on the left,
// dialogs and the menu. Tab icons: builder_icons.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "builder.h"
#include "builder_site.h"
#include "game.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/gfx.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../render/craftdraw.h"
#include "../sim/blueprint.h"
#include "../sim/design_info.h"
#include "../sim/part_class.h"
#include "../core/tapmute.h"
#include "../core/touchgate.h"
#include "netteam.h"
#include "worldsave_fmt.h"
#include "../ui/ui.h"

#define BTN_GOOD 8   // local flag: green edge (LAUNCH)
#define LEFT_BG RGB(15, 18, 23)

// Button like ui_button but with a scaled icon left of the label (fits short bars).
void bld_icon_button(float x, float y, float w, float h, int icon, const char *label, int flags) {
    int dis = flags & UI_DISABLED, on = flags & UI_ON;
    tapmute_add(x, y, w, h, dis);
    int pressed = !dis && ui_touching(x, y, w, h);
    uint32_t fill = pressed ? RGBA(70, 78, 88, 230) : on ? RGBA(84, 62, 34, 225) : UI_PANEL_FILL;
    uint32_t edge = on ? UI_ACCENT : (flags & BTN_GOOD) ? RGBA(120, 210, 130, 150) : UI_PANEL_EDGE;
    uint32_t col = dis ? UI_DIM : on ? UI_ACCENT : (flags & BTN_GOOD) ? UI_GOOD : UI_TEXT;
    draw_panel(x, y, w, h, fill, edge);
    float isz = h - 8.0f > 20.0f ? 20.0f : h - 8.0f;
    if (icon >= 0 && !label) {
        draw_sprite(SHEET_UI, icon, x + w * 0.5f, y + h * 0.5f, 0.5f, 0.5f, 0.0f, isz / 32.0f,
                    isz / 32.0f, col, false);
        return;
    }
    if (icon >= 0 && label) {   // icon above a tiny label
        const float th = (float)font_small_h();
        float ih = h - 4.0f - th;
        if (ih > 18.0f) ih = 18.0f;
        draw_sprite(SHEET_UI, icon, x + w * 0.5f, y + 2.0f + ih * 0.5f, 0.5f, 0.5f, 0.0f,
                    ih / 32.0f, ih / 32.0f, col, false);
        font_draw(x + w * 0.5f, y + h - 1.0f - th, 1.0f, col, FONT_CENTER, label);
        return;
    }
    if (label) font_draw(x + w * 0.5f, y + h * 0.5f, 1.0f, col, FONT_CENTER | FONT_VCENTER, label);
}

static void rect_btn(void (*rect)(int, float *, float *, float *, float *), int k, int icon,
                     const char *label, int flags) {
    float x, y, w, h;
    rect(k, &x, &y, &w, &h);
    bld_icon_button(x, y, w, h, icon, label, flags);
}

// Screen box of part i, grown by g px.
static void part_box(const Camera *cam, const Part *p, float g, float *x, float *y, float *w, float *h) {
    float cx, cy, pw, ph;
    part_rect(p, &cx, &cy, &pw, &ph);
    Vec2f a = camera_to_screen(cam, v2d((double)(cx - pw * 0.5f), (double)(cy + ph * 0.5f)));
    *x = a.x - g;
    *y = a.y - g;
    *w = pw * cam->scale + 2.0f * g;
    *h = ph * cam->scale + 2.0f * g;
}

static void draw_grid_lines(const Camera *cam, float x0, float y0, float x1, float y1) {
    float s = cam->scale;
    int step = s >= 6.0f ? 1 : 5;
    Vec2d a = camera_to_world(cam, x0, y1), b = camera_to_world(cam, x1, y0);
    for (int i = (int)floor(a.x); i <= (int)ceil(b.x); i++) {
        if (i % step) continue;
        float x = camera_to_screen(cam, v2d((double)i, 0.0)).x;
        if (x >= x0 && x < x1)
            draw_rect(floorf(x), y0, 1.0f, y1 - y0, (i % 5) ? RGBA(140, 180, 220, 20) : RGBA(140, 180, 220, 44));
    }
    for (int j = (int)floor(a.y); j <= (int)ceil(b.y); j++) {
        if (j % step) continue;
        float y = camera_to_screen(cam, v2d(0.0, (double)j)).y;
        if (y >= y0 && y < y1)
            draw_rect(x0, floorf(y), x1 - x0, 1.0f, (j % 5) ? RGBA(140, 180, 220, 20) : RGBA(140, 180, 220, 44));
    }
}

static void draw_view(void) {
    const Craft *bp = &g_game.blueprint;
    const Camera *cam = &g_bld.botCam;
    const float x0 = bl_view_x(), y0 = BL_VIEW_Y, x1 = x0 + BL_VIEW_W, y1 = BL_VIEW_Y + BL_VIEW_H;
    draw_gradient_v(x0, y0, x1 - x0, y1 - y0, RGB(22, 32, 44), RGB(12, 16, 22));
    draw_grid_lines(cam, x0, y0, x1, y1);
    if (bp->nparts) {
        int stMode = g_bld.stageMode && g_bld.selStage >= 0;
        int hiStage = stMode ? g_bld.selStage : g_bld.sel >= 0 ? bp->parts[g_bld.sel].stage : -1;
        craftdraw_set_highlight(g_bld.sel, hiStage);
        int hue = (g_bld.sel >= 0 && !bld_paint_mode()) || stMode;   // no stage tint over the paint
        craftdraw_craft(cam, bp, 0.0, CD_LOCAL | (hue ? CD_STAGEHUE : 0));
        craftdraw_set_highlight(-1, -1);
        float x, y, w, h;
        if (g_bld.stageMode) {   // selected stage: outlined; stageable parts with no stage: red
            for (int i = 0; i < bp->nparts; i++) {
                const Part *p = &bp->parts[i];
                if (stMode && p->stage == g_bld.selStage) {
                    part_box(cam, p, 1.0f, &x, &y, &w, &h);
                    draw_rect_outline(x, y, w, h, 1.0f, UI_ACCENT);
                } else if (p->stage < 0 && g_parts[p->def].stageable) {
                    part_box(cam, p, 1.0f, &x, &y, &w, &h);
                    draw_rect_outline(x, y, w, h, 1.0f, UI_BAD);
                    draw_circle(x + w, y, 3.0f, UI_BAD);
                }
            }
        }
        if (g_bld.sel >= 0) {
            part_box(cam, &bp->parts[g_bld.sel], 2.0f, &x, &y, &w, &h);
            draw_rect_outline(x, y, w, h, 1.0f, UI_ACCENT);
        }
    } else if (!g_bld.ghostOn) {
        float cx = x0 + (x1 - x0) * 0.5f;
        font_draw(cx, 80.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "START WITH A");
        font_draw(cx, 92.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "COMMAND POD");
        font_draw(cx, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "DRAG ONE HERE");
        font_draw(cx, 120.0f, 1.0f, UI_DIM, FONT_CENTER, "FROM THE LIST");
    }
    if (bp->nparts && g_bld.marks) bld_draw_marks(cam);
    bld_draw_tags();
    bld_draw_ghost(cam);   // toasts and every readout are on the top screen
    bld_paint_draw_button();
    rect_btn(bld_zoom_rect, 0, SPR_UI_ZOOM_IN, NULL, 0);
    rect_btn(bld_zoom_rect, 1, SPR_UI_ZOOM_OUT, NULL, 0);
    float bx, by, bw, bh;   // menu button: three bars
    bld_menu_btn_rect(&bx, &by, &bw, &bh);
    bld_icon_button(bx, by, bw, bh, -1, NULL, 0);
    for (int k = 0; k < 3; k++) draw_rect(bx + 5.0f, by + 6.0f + (float)k * 4.0f, bw - 10.0f, 2.0f, UI_TEXT);
}

// LEGACY (debug menu only) is drawn violet instead of the warm accent, so it never looks like a
// normal category.
#define LEGACY_FILL RGBA(62, 36, 88, 225)
#define LEGACY_FILL_OFF RGBA(40, 30, 56, 215)
#define LEGACY_EDGE RGB(190, 130, 255)
#define LEGACY_ICON RGB(206, 160, 255)

static void draw_picker(void) {
    int ids[P_COUNT];
    int n = bl_cat_parts(g_bld.cat, ids, P_COUNT);
    for (int c = 0; c < CAT_COUNT; c++) {
        float x, y, w, h;
        if (!bl_cat_visible(c)) continue;
        bl_tab_rect(c, &x, &y, &w, &h);
        int on = c == g_bld.cat, leg = c == CAT_LEGACY;
        uint32_t fill = leg ? (on ? LEGACY_FILL : LEGACY_FILL_OFF) : on ? RGBA(84, 62, 34, 225) : UI_PANEL_FILL;
        uint32_t edge = leg ? (on ? LEGACY_EDGE : RGBA(190, 130, 255, 120)) : on ? UI_ACCENT : UI_PANEL_EDGE;
        draw_panel(x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, fill, edge);
        bld_cat_icon(c, x + w * 0.5f, y + h * 0.5f, 17.0f, leg ? LEGACY_ICON : on ? UI_ACCENT : UI_TEXT,
                     leg ? (on ? RGB(62, 36, 88) : RGB(40, 30, 56)) : on ? RGB(84, 62, 34) : RGB(40, 44, 50));
    }
    draw_clip(bl_left_x(), BL_GRID_Y, BL_LEFT_W, BL_GRID_H, BOT_W);   // rows slide out under the edge
    for (int i = 0; i < n; i++) {
        float x, y, w, h;
        bl_grid_cell(i, g_bld.scroll, &x, &y, &w, &h);
        if (y + h < BL_GRID_Y || y > BL_GRID_Y + BL_GRID_H) continue;   // wholly outside
        int on = (ids[i] == g_bld.picked || ids[i] == g_bld.hover) && !g_bld.carrying;
        int leg = g_bld.cat == CAT_LEGACY;
        draw_panel(x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f,
                   on ? (leg ? LEGACY_FILL : RGBA(84, 62, 34, 200)) : leg ? RGBA(160, 100, 255, 18) : RGBA(255, 255, 255, 12),
                   on ? (leg ? LEGACY_EDGE : UI_ACCENT) : leg ? RGBA(190, 130, 255, 60) : RGBA(255, 255, 255, 26));
        craftdraw_part_icon(ids[i], x + 5.0f, y + 11.0f, w - 10.0f, h - 14.0f);   // below the size tag
        char tag[8];   // size class, from the part's joint widths (part_class.c)
        part_size_badge(ids[i], tag, (int)sizeof tag);
        float tw = font_width(tag, 1.0f, 0);
        draw_rect(x + 2.0f, y + 2.0f, tw + 3.0f, 9.0f, RGBA(8, 10, 14, 200));
        font_draw(x + 3.5f, y + 3.0f, 1.0f, on ? UI_ACCENT : UI_DIM, FONT_LEFT, tag);
    }
    draw_clip_end();
    float m = bl_grid_max_scroll(n);
    if (m > 0.0f) {   // scroll bar + "more" arrows: drag the grid to see the rest
        float track = BL_GRID_H, bar = track * track / (track + m);
        const float sx = bl_left_x() + BL_LEFT_W - 3.0f;
        draw_rect(sx, BL_GRID_Y, 2.0f, track, RGBA(255, 255, 255, 20));
        draw_rect(sx, BL_GRID_Y + (track - bar) * g_bld.scroll / m, 2.0f, bar, UI_ACCENT);
        float cx = bl_left_x() + BL_LEFT_W * 0.5f;
        if (g_bld.scroll < m - 0.5f) {
            float yb = BL_GRID_Y + BL_GRID_H - 2.0f;
            draw_tri(cx - 7.0f, yb - 6.0f, cx + 7.0f, yb - 6.0f, cx, yb, UI_ACCENT);
        }
        if (g_bld.scroll > 0.5f) {
            float yt = BL_GRID_Y + 1.0f;
            draw_tri(cx - 7.0f, yt + 6.0f, cx + 7.0f, yt + 6.0f, cx, yt, UI_ACCENT);
        }
    }
}

// STAGES mode: rows 1..N in firing order (1 fires first), number + part icons.
static void draw_stage_list(void) {
    const Craft *bp = &g_game.blueprint;
    const int n = g_bld.nStages;
    const float lx = bl_left_x();
    if (n <= 0) {
        font_draw(lx + BL_LEFT_W * 0.5f, 90.0f, 1.0f, UI_DIM, FONT_CENTER, "NO STAGES");
        font_draw(lx + BL_LEFT_W * 0.5f, 104.0f, 1.0f, UI_DIM, FONT_CENTER, "TAP + TO ADD ONE");
        return;
    }
    draw_clip(lx, 0.0f, BL_LEFT_W, (float)BL_SLIST_H, BOT_W);   // rows slide out under the edge
    for (int r = 0; r < n; r++) {
        float y = (float)(r * BL_SROW_H) - g_bld.sScroll;
        if (y + BL_SROW_H <= 0.0f || y >= (float)BL_SLIST_H) continue;
        int on = r == g_bld.selStage, drag = on && g_bld.rowDrag;
        draw_panel(lx + 2.0f, y + 1.0f, BL_LEFT_W - 6.0f, BL_SROW_H - 2.0f,
                   drag ? RGBA(110, 80, 40, 240) : on ? RGBA(84, 62, 34, 225) : UI_PANEL_FILL,
                   on ? UI_ACCENT : UI_PANEL_EDGE);
        font_drawf(lx + 14.0f, y + BL_SROW_H * 0.5f, 1.0f, on ? UI_ACCENT : UI_TEXT,
                   FONT_CENTER | FONT_VCENTER | FONT_BIG, "%d", r + 1);
        float x = lx + 28.0f;
        int shown = 0, more = 0;
        for (int i = 0; i < bp->nparts; i++) {
            if (bp->parts[i].stage != r) continue;
            if (shown >= 6) { more++; continue; }
            craftdraw_part_icon(bp->parts[i].def, x, y + 2.0f, 14.0f, 13.0f);
            x += 15.0f;
            shown++;
        }
        char dv[24];   // what this stage can do, under its parts
        design_stage_text(bp, r, r < g_bld.nst ? g_bld.dv[r] : 0.0f, dv, sizeof dv);
        font_draw(lx + 28.0f, y + 16.0f, 1.0f, strcmp(dv, "NO FUEL") ? UI_GOOD : UI_BAD, FONT_LEFT, dv);
        if (more) font_drawf(x + 1.0f, y + 8.0f, 1.0f, UI_DIM, FONT_LEFT | FONT_VCENTER, "+%d", more);
        if (!shown) font_draw(lx + 30.0f, y + BL_SROW_H * 0.5f, 1.0f, UI_DIM, FONT_LEFT | FONT_VCENTER, "EMPTY");
    }
    draw_clip_end();
    float m = bl_stage_max_scroll(n);
    if (m > 0.0f) {
        float track = BL_SLIST_H, bar = track * track / (track + m);
        draw_rect(lx + BL_LEFT_W - 3.0f, 0.0f, 2.0f, track, RGBA(255, 255, 255, 20));
        draw_rect(lx + BL_LEFT_W - 3.0f, (track - bar) * g_bld.sScroll / m, 2.0f, bar, UI_ACCENT);
    }
}

// A placed part dragged over the picker: red tint + bin (letting go deletes it).
static void draw_delete_zone(void) {
    const float lx = bl_left_x();
    draw_rect(lx, 0.0f, BL_LEFT_W, BL_SLIST_H, RGBA(190, 36, 36, 120));
    draw_rect_outline(lx + 1.0f, 1.0f, BL_LEFT_W - 2.0f, BL_SLIST_H - 2.0f, 2.0f, UI_BAD);
    draw_sprite(SHEET_UI, SPR_UI_TRASH, lx + BL_LEFT_W * 0.5f, BL_SLIST_H * 0.5f, 0.5f, 0.5f, 0.0f,
                1.5f, 1.5f, RGB(255, 255, 255), false);
}

static void draw_bar(void) {
    // the strip under the picker (the view runs down to the screen bottom on the right)
    draw_rect(uiopt_mx(0.0f, BL_LEFT_W + 2.0f), (float)BL_SLIST_H, BL_LEFT_W + 2.0f, 240.0f - (float)BL_SLIST_H, LEFT_BG);
    if (g_bld.stageMode) {
        rect_btn(bld_strip_rect, 3, -1, "+", 0);
        rect_btn(bld_strip_rect, 4, -1, "-", g_bld.selStage >= 0 ? 0 : UI_DISABLED);
    } else {   // SYM and MARKS toggles (lit = on), FLIP for the selected part
        rect_btn(bld_strip_rect, 0, -1, "SYM", g_bld.sym ? UI_ON : 0);   // one toggle, lit = on
        rect_btn(bld_strip_rect, 1, -1, "MARKS", g_bld.marks ? UI_ON : 0);   // centre of mass + thrust
        rect_btn(bld_strip_rect, 2, -1, "FLIP", bld_menu_enabled(BMI_FLIP) ? 0 : UI_DISABLED);
    }
    rect_btn(bld_bar_rect, 3, -1, "UNDO", bld_can_undo() ? 0 : UI_DISABLED);
    rect_btn(bld_bar_rect, 4, -1, "REDO", bld_can_redo() ? 0 : UI_DISABLED);
    rect_btn(bld_bar_rect, 5, SPR_UI_STAGE, "STAGES", g_bld.stageMode ? UI_ON : 0);
    rect_btn(bld_bar_rect, 6, SPR_UI_LAUNCH, "GO", BTN_GOOD);
}

static const char *const s_menuLabel[BMI_COUNT] = { "RESUME", "SAVE", "LOAD", "CLEAR",
                                                     "AUTO STAGES", "FLIP PART", "QUIT", "CHANGE LAUNCH SITE", "TEAM" };
static const int s_menuIcon[BMI_COUNT] = { SPR_UI_PLAY, SPR_UI_SAVE, SPR_UI_LOAD, SPR_UI_TRASH,
                                           SPR_UI_STAGE, -1, SPR_UI_BACK, SPR_UI_LAUNCH, SPR_UI_EVA };

static void draw_menu(void) {
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGBA(0, 0, 0, 150));
    ui_panel(77.0f, 4.0f, 166.0f, 230.0f);
    font_draw(160.0f, 10.0f, 1.0f, UI_TEXT, FONT_CENTER, "BUILDER MENU");
    for (int k = 0; k < BMI_COUNT; k++) {
        float x, y, w, h;
        if (!bld_menu_visible(k)) continue;
        bld_menu_rect(k, &x, &y, &w, &h);
        int en = bld_menu_enabled(k);
        int pressed = en && ui_touching(x, y, w, h);
        draw_panel(x, y, w, h, pressed ? RGBA(70, 78, 88, 230) : UI_PANEL_FILL, UI_PANEL_EDGE);
        uint32_t col = en ? UI_TEXT : UI_DIM;
        const char *label = s_menuLabel[k];
        int icon = s_menuIcon[k];
        if (icon >= 0)
            draw_sprite(SHEET_UI, icon, x + 13.0f, y + h * 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, 0.5f,
                        col, false);
        else {   // FLIP: two arrows apart
            draw_tri(x + 5.0f, y + h * 0.5f, x + 11.0f, y + h * 0.5f - 5.0f, x + 11.0f, y + h * 0.5f + 5.0f, col);
            draw_tri(x + 21.0f, y + h * 0.5f, x + 15.0f, y + h * 0.5f - 5.0f, x + 15.0f, y + h * 0.5f + 5.0f, col);
        }
        font_draw(x + 28.0f, y + h * 0.5f, 1.0f, col, FONT_LEFT | FONT_VCENTER, label);
    }
}

static void draw_modal(void) {
    if (g_bld.modal == BM_MENU) {
        draw_menu();
        return;
    }
    if (g_bld.modal == BM_TEAM) {
        netteam_draw();
        return;
    }
    if (g_bld.modal == BM_SITE) {
        bld_site_draw();
        return;
    }
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGBA(0, 0, 0, 150));
    int ld = g_bld.modal == BM_LOAD;   // LOAD is taller: the built-in designs sit above the slots
    ui_panel(34.0f, ld ? 4.0f : 36.0f, 252.0f, ld ? 204.0f : 172.0f);
    if (g_bld.modal == BM_CLEAR) {
        font_draw(160.0f, 80.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "CLEAR DESIGN?");
        font_draw(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "EVERY PART WILL BE REMOVED.");
        font_draw(160.0f, 122.0f, 1.0f, UI_DIM, FONT_CENTER, "A = YES   B = NO");
        rect_btn(bld_modal_rect, BLD_MODAL_YES, SPR_UI_CHECK, "YES", 0);
        rect_btn(bld_modal_rect, BLD_MODAL_NO, SPR_UI_CROSS, "NO", 0);
        return;
    }
    if (g_bld.modal == BM_REPLACE) {
        font_draw(160.0f, 80.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "REPLACE DESIGN?");
        font_draw(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "YOUR UNSAVED CHANGES WILL BE LOST.");
        font_draw(160.0f, 122.0f, 1.0f, UI_DIM, FONT_CENTER, "A = YES   B = NO");
        rect_btn(bld_modal_rect, BLD_MODAL_YES, SPR_UI_CHECK, "YES", 0);
        rect_btn(bld_modal_rect, BLD_MODAL_NO, SPR_UI_CROSS, "NO", 0);
        return;
    }
    if (g_bld.modal == BM_OVERWRITE) {
        int k = g_bld.pendSlot;
        font_drawf(160.0f, 80.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "SAVE OVER SLOT %d?", k + 1);
        if (g_bld.slotParts[k] == BLD_SLOT_DAMAGED)
            font_draw(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "A DAMAGED DESIGN WILL BE REPLACED.");
        else {
            char nm[20];
            wsfmt_display_name(nm, (int)sizeof nm, g_bld.slotName[k], "DESIGN");
            font_drawf(160.0f, 110.0f, 1.0f, UI_DIM, FONT_CENTER, "REPLACES %s (%d PARTS).",   // 252 px panel: a 15 letter name and 120 parts is 37 letters
                       nm, g_bld.slotParts[k]);
        }
        font_draw(160.0f, 122.0f, 1.0f, UI_DIM, FONT_CENTER, "A = YES   B = NO");
        rect_btn(bld_modal_rect, BLD_MODAL_YES, SPR_UI_CHECK, "YES", 0);
        rect_btn(bld_modal_rect, BLD_MODAL_NO, SPR_UI_CROSS, "NO", 0);
        return;
    }
    if (ld) bld_starter_draw();
    font_draw(160.0f, ld ? 9.0f : 46.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG,
              g_bld.modal == BM_SAVE ? "SAVE DESIGN" : "LOAD DESIGN");
    for (int k = 0; k < BLD_SLOTS; k++) {
        float x, y, w, h;
        bld_modal_rect(k, &x, &y, &w, &h);
        int bad = g_bld.slotParts[k] == BLD_SLOT_DAMAGED;
        int empty = g_bld.slotParts[k] < 0 && !bad;   // BLD_SLOT_DAMAGED is negative too
        tapmute_add(x, y, w, h, ld && (empty || bad));   // nothing there to load
        draw_panel(x, y, w, h, ui_touching(x, y, w, h) ? RGBA(70, 78, 88, 230) : UI_PANEL_FILL,
                   UI_PANEL_EDGE);
        // 74 px cell (3 x 3 grid): number at x+4, text from x+14 = 9 letters, the name is cut to fit
        font_drawf(x + 4.0f, y + 5.0f, 1.0f, empty ? UI_DIM : UI_ACCENT, FONT_LEFT, "%d", k + 1);
        char snm[20], fit[12];
        wsfmt_display_name(snm, (int)sizeof snm, g_bld.slotName[k], "");
        saveslots_fit(fit, sizeof fit, snm, 9);
        if (empty)
            font_draw(x + w * 0.5f + 6.0f, y + h * 0.5f, 1.0f, UI_DIM, FONT_CENTER | FONT_VCENTER, "EMPTY");
        else if (bad) {
            font_draw(x + 14.0f, y + 5.0f, 1.0f, UI_BAD, FONT_LEFT, "DAMAGED");
            font_draw(x + 14.0f, y + 17.0f, 1.0f, UI_DIM, FONT_LEFT, "NO LOAD");
        } else {
            font_draw(x + 14.0f, y + 5.0f, 1.0f, UI_TEXT, FONT_LEFT, fit);
            font_drawf(x + 14.0f, y + 17.0f, 1.0f, UI_DIM, FONT_LEFT, "%d PARTS", g_bld.slotParts[k]);
        }
    }
    rect_btn(bld_modal_rect, BLD_MODAL_NO, SPR_UI_CROSS, "CLOSE", 0);
}

void bld_draw_bottom(void) {
    unsigned open = bld_layers_open();
    touchgate_for(open, TG_BASE);   // a dialog over the builder: its buttons behind never light up
    draw_view();
    draw_rect(uiopt_mx(0.0f, BL_LEFT_W + 2.0f), 0.0f, BL_LEFT_W + 2.0f, 240.0f, LEFT_BG);
    if (g_bld.stageMode) draw_stage_list();
    else if (bld_paint_mode()) bld_paint_draw_panel();
    else draw_picker();
    bld_size_draw();
    if (g_bld.carrying && g_bld.overDel) draw_delete_zone();
    draw_bar();
    if (g_bld.modal != BM_NONE) {
        touchgate_for(open, TG_MODAL);   // the menu's own rows still show the press
        draw_modal();
    }
}
