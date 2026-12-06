// builder_paint.c - PAINT mode (NEW-9): the PAINT button in the view's top-left corner swaps the
// part list for the paints. Tap a part in the view, then a colour; SOLID paints the whole part,
// STRIPE a band across it. With symmetry on the mirror twin gets the same. UNDO takes it back.
#include "builder.h"
#include "game.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/blueprint_edit.h"
#include "../sim/paint.h"
#include "../ui/ui.h"

#define SW_COLS 4
#define SW_Y 32.0f

static int s_on;
static int s_stripe;   // SOLID / STRIPE for the next colour on a part that has none

int bld_paint_mode(void) { return s_on; }

void bld_paint_set(int on) {
    s_on = on;
    if (!on) return;
    g_bld.stageMode = 0;
    g_bld.selStage = -1;
    g_bld.hover = g_bld.picked = -1;
    g_bld.ghostOn = 0;
}

void bld_paint_btn_rect(float *x, float *y, float *w, float *h) {
    *x = uiopt_mx((float)BL_VIEW_X + 2.0f, 44.0f);
    *y = (float)BL_VIEW_Y + 2.0f;
    *w = 44.0f;
    *h = 22.0f;
}

static void swatch_rect(int k, float *x, float *y) {   // 30 x 28; 0 = none, 1.. = the colours
    *x = bl_left_x() + 2.0f + (float)(k % SW_COLS) * 32.0f;
    *y = SW_Y + (float)(k / SW_COLS) * 32.0f;
}

// k: 0 SOLID, 1 STRIPE, 2 DONE
static void mode_rect(int k, float *x, float *y, float *w, float *h) {
    *x = bl_left_x() + (k == 1 ? 66.0f : 2.0f);
    *y = k == 2 ? 136.0f : 100.0f;
    *w = k == 2 ? 126.0f : 62.0f;
    *h = 28.0f;
}

static Part *sel_part(void) {
    Craft *bp = &g_game.blueprint;
    return g_bld.sel >= 0 && g_bld.sel < bp->nparts ? &bp->parts[g_bld.sel] : NULL;
}

static int stripe_now(const Part *p) { return p && p->paint ? paint_stripe(p->paint) : s_stripe; }

static void apply(uint8_t v) {
    Craft *bp = &g_game.blueprint;
    Part *p = sel_part();
    int twin;
    if (!p) return;
    twin = g_bld.sym ? bpe_twin(bp, g_bld.sel) : -1;
    if (p->paint == v && (twin < 0 || bp->parts[twin].paint == v)) return;
    bld_undo_push();
    p->paint = v;
    if (twin >= 0) bp->parts[twin].paint = v;
    log_printf("builder: paint part %d -> %d, twin %d", g_bld.sel, v, twin);
}

void bld_paint_update(void) {
    float x, y, w, h;
    bld_paint_btn_rect(&x, &y, &w, &h);
    if (ui_tap(x, y, w, h) && (s_on || g_game.blueprint.nparts > 0)) {
        bld_paint_set(!s_on);
        log_printf("builder: paint mode %d", s_on);
        return;
    }
    if (!s_on) return;
    mode_rect(2, &x, &y, &w, &h);
    if (ui_tap(x, y, w, h)) { bld_paint_set(0); return; }
    const Part *p = sel_part();
    if (!p) return;
    for (int k = 0; k <= PAINT_COLORS; k++) {
        swatch_rect(k, &x, &y);
        if (ui_tap(x, y, 30.0f, 28.0f)) apply((uint8_t)(k ? k | (stripe_now(p) ? PAINT_STRIPE : 0) : 0));
    }
    for (int k = 0; k < 2; k++) {
        mode_rect(k, &x, &y, &w, &h);
        if (!ui_tap(x, y, w, h)) continue;
        s_stripe = k;
        if (p->paint) apply((uint8_t)(paint_color(p->paint) | (k ? PAINT_STRIPE : 0)));
    }
}

void bld_paint_draw_button(void) {
    float x, y, w, h;
    bld_paint_btn_rect(&x, &y, &w, &h);
    draw_rect(x, y, w, h, RGB(15, 18, 23));   // solid backing: the rocket does not show through the button
    bld_icon_button(x, y, w, h, -1, "PAINT",
                    s_on ? UI_ON : g_game.blueprint.nparts > 0 ? 0 : UI_DISABLED);
}

// The left column while painting (where the part list was).
void bld_paint_draw_panel(void) {
    const Part *p = sel_part();
    const float mid = bl_left_x() + (float)BL_LEFT_W * 0.5f;
    float x, y, w, h;
    font_draw(mid, 6.0f, 1.0f, UI_ACCENT, FONT_CENTER, "PAINT");
    if (!p) font_draw(mid, 19.0f, 1.0f, UI_TEXT, FONT_CENTER, "TAP A PART");
    else if (!p->paint) font_draw(mid, 19.0f, 1.0f, UI_TEXT, FONT_CENTER, "NOT PAINTED");
    else font_drawf(mid, 19.0f, 1.0f, UI_TEXT, FONT_CENTER, "%s %s", paint_name(paint_color(p->paint)),
                    paint_stripe(p->paint) ? "STRIPE" : "SOLID");
    for (int k = 0; k <= PAINT_COLORS; k++) {
        int c[3], on = p && paint_color(p->paint) == k;
        swatch_rect(k, &x, &y);
        paint_rgb((uint8_t)k, 0.0f, c);
        uint32_t fill = k ? RGBA((uint32_t)c[0], (uint32_t)c[1], (uint32_t)c[2], p ? 255 : 90) : UI_PANEL_FILL;
        if (k) draw_swatch(x, y, 30.0f, 28.0f, fill, UI_PANEL_EDGE);
        else draw_panel(x, y, 30.0f, 28.0f, fill, UI_PANEL_EDGE);
        if (!k) font_draw(x + 15.0f, y + 14.0f, 1.0f, p ? UI_TEXT : UI_DIM, FONT_CENTER | FONT_VCENTER, "NONE");
        if (on) {
            draw_rect_outline(x - 1.0f, y - 1.0f, 32.0f, 30.0f, 2.0f, UI_ACCENT);
            draw_rect_outline(x + 1.0f, y + 1.0f, 28.0f, 26.0f, 1.0f, RGB(10, 12, 16));
        }
    }
    for (int k = 0; k < 3; k++) {
        static const char *const lab[3] = { "SOLID", "STRIPE", "DONE" };
        int flags = k == 2 ? 0 : !p ? UI_DISABLED : stripe_now(p) == k ? UI_ON : 0;
        mode_rect(k, &x, &y, &w, &h);
        bld_icon_button(x, y, w, h, -1, lab[k], flags);
    }
}
