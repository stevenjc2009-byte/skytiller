// builder_size.c - the builder's size panel (2026-12-02): with a resizable or fillable part
// selected, the bottom of the part picker shows rows LENGTH / HEIGHT, WIDTH and FILL, each
// with - and + buttons. Buttons: SELECT picks the row, D-pad left / right changes it (held
// repeats). Tanks: length 0.5 m steps, width 1.2 / 2 / 3 m, fuel and mass scale with volume.
// Fairing halves: height 0.5 m steps, width 0.2 m steps (both halves). Fill: 10 % steps.
#include <math.h>
#include <stdio.h>
#include "builder.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../sim/blueprint_edit.h"
#include "../sim/fairing.h"
#include "../ui/ui.h"

enum { SR_LEN = 0, SR_WID, SR_FILL };
#define ROW_H 26.0f
#define TITLE_H 14.0f
#define PANEL_X (bl_left_x() + 2.0f)
#define PANEL_W ((float)BL_LEFT_W - 6.0f)

static const float k_tankW[4] = { 0.6f, 1.2f, 2.0f, 3.0f };

static Part *sel_part(void) {
    Craft *bp = &g_game.blueprint;
    if (g_bld.sel < 0 || g_bld.sel >= bp->nparts) return NULL;
    return &bp->parts[g_bld.sel];
}

// Rows the selected part has (SR_*), in order; returns how many.
static int rows(int *r) {
    const Part *p = sel_part();
    int n = 0;
    if (!p || g_bld.stageMode || bld_paint_mode() || g_bld.picked >= 0 || g_bld.carrying) return 0;
    if (part_resizable(p->def)) { r[n++] = SR_LEN; r[n++] = SR_WID; }
    if (part_fillable(p->def)) r[n++] = SR_FILL;
    return n;
}

int bld_size_open(void) {
    int r[3];
    return rows(r) > 0;
}

static float panel_y(int n) { return (float)BL_BAR_Y - 3.0f - TITLE_H - (float)n * ROW_H; }

// Row k's - (b 0) or + (b 1) button.
static void btn_rect(int n, int k, int b, float *x, float *y, float *w, float *h) {
    *w = 22.0f;
    *h = ROW_H - 4.0f;
    *x = PANEL_X + (b ? PANEL_W - 24.0f : 44.0f);
    *y = panel_y(n) + TITLE_H + (float)k * ROW_H + 2.0f;
}

int bld_size_hit(int tx, int ty) {
    int r[3], n = rows(r);
    float y0 = panel_y(n);
    return n > 0 && (float)tx >= PANEL_X && (float)tx < PANEL_X + PANEL_W && (float)ty >= y0 &&
           (float)ty < (float)BL_BAR_Y;
}

static void apply_tank(Part *p, float w, float h, float fill) {
    part_set_size(p, w, h);
    part_set_fill(p, fill);
    p->fuel = part_fill0(p);
}

static void log_sel(void) {
    const Part *p = sel_part();
    if (p)
        log_printf("builder: size part %d %s %.2fx%.2f fill %.0f%% fuel %.0f", g_bld.sel,
                   g_parts[p->def].sprite, (double)part_w(p), (double)part_h(p),
                   (double)(part_fill_frac(p) * 100.0f), (double)p->fuel);
}

static int s_held;   // this step comes from a D-pad key held down (a repeat)

// One step of row `row` (SR_*) on the selected part (and its symmetry twin): dir -1 / +1.
void bld_size_step(int row, int dir) {
    Craft *bp = &g_game.blueprint;
    Part *p = sel_part();
    int kind, twin;
    float w, h, fill;
    if (!p || dir == 0) return;
    static int lastSel = -1, lastRow = -1;
    // A held D-pad is one edit: one undo step, or holding it would push all the older ones out.
    int same = s_held && g_bld.sel == lastSel && row == lastRow, pushed = same ? 0 : bld_undo_push();
    lastSel = g_bld.sel;
    lastRow = row;
    kind = g_parts[p->def].kind;
    w = part_w(p);
    h = part_h(p);
    fill = part_fill_frac(p);
    if (kind == PK_SHELL) {
        if (row == SR_LEN) h += 0.5f * (float)dir;
        else if (row == SR_WID) w += 0.1f * (float)dir;   // half width: 0.2 m of full width
        else { if (pushed) bld_undo_discard(); return; }   // nothing changed
        fairing_size_shell(bp, g_bld.sel, w * 2.0f, h);
    } else {
        if (row == SR_LEN && part_resizable(p->def)) h = floorf(h * 2.0f + 0.5f) * 0.5f + 0.5f * (float)dir;
        else if (row == SR_WID && part_resizable(p->def)) {
            int i, k = 0;
            for (i = 1; i < 4; i++)
                if (fabsf(k_tankW[i] - w) < fabsf(k_tankW[k] - w)) k = i;
            k += dir;
            w = k_tankW[k < 0 ? 0 : k > 3 ? 3 : k];
        } else if (row == SR_FILL && part_fillable(p->def)) {
            fill = floorf(fill * 10.0f + 0.5f) * 0.1f + 0.1f * (float)dir;
        } else { if (pushed) bld_undo_discard(); return; }
        twin = g_bld.sym ? bpe_twin(bp, g_bld.sel) : -1;
        apply_tank(p, w, h, fill);
        if (twin >= 0 && bp->parts[twin].def == p->def) apply_tank(&bp->parts[twin], w, h, fill);
    }
    bld_after_edit();
    log_sel();
}

// Sets the selected part's size outright (autotest "bp_size W H": W = full width) / fill.
void bld_size_set(float w, float h) {
    Part *p = sel_part();
    if (!p) return;
    bld_undo_push();
    if (g_parts[p->def].kind == PK_SHELL) fairing_size_shell(&g_game.blueprint, g_bld.sel, w, h);
    else if (part_resizable(p->def)) apply_tank(p, w, h, part_fill_frac(p));
    bld_after_edit();
    log_sel();
}

void bld_size_fill(float fill) {
    Part *p = sel_part();
    if (!p || !part_fillable(p->def)) return;
    bld_undo_push();
    apply_tank(p, part_w(p), part_h(p), fill);
    bld_after_edit();
    log_sel();
}

void bld_size_update(void) {
    int r[3], n = rows(r), k;
    float x, y, w, h;
    if (n <= 0) { g_bld.sizeRow = 0; return; }
    if (g_bld.sizeRow >= n) g_bld.sizeRow = 0;
    if (input_pressed(KEY_SELECT)) g_bld.sizeRow = (g_bld.sizeRow + 1) % n;
    s_held = !input_pressed(KEY_DLEFT) && !input_pressed(KEY_DRIGHT);
    if (input_repeat(KEY_DLEFT, 20, 6)) bld_size_step(r[g_bld.sizeRow], -1);
    else if (input_repeat(KEY_DRIGHT, 20, 6)) bld_size_step(r[g_bld.sizeRow], 1);
    s_held = 0;
    for (k = 0; k < n; k++) {
        btn_rect(n, k, 0, &x, &y, &w, &h);
        if (ui_tap(x, y, w, h)) { g_bld.sizeRow = k; bld_size_step(r[k], -1); return; }
        btn_rect(n, k, 1, &x, &y, &w, &h);
        if (ui_tap(x, y, w, h)) { g_bld.sizeRow = k; bld_size_step(r[k], 1); return; }
    }
}

static void row_value(const Part *p, int row, char *v, int len) {
    if (row == SR_LEN) snprintf(v, (size_t)len, "%.1fm", (double)part_h(p));
    else if (row == SR_WID)
        snprintf(v, (size_t)len, "%.1fm", (double)(part_w(p) * (g_parts[p->def].kind == PK_SHELL ? 2.0f : 1.0f)));
    else snprintf(v, (size_t)len, "%.0f%%", (double)(part_fill_frac(p) * 100.0f));
}

void bld_size_draw(void) {
    int r[3], n = rows(r), k;
    const Part *p = sel_part();
    float y0;
    if (n <= 0 || !p) return;
    y0 = panel_y(n);
    draw_panel(PANEL_X, y0, PANEL_W, (float)BL_BAR_Y - 1.0f - y0, RGBA(20, 24, 30, 245), UI_PANEL_EDGE);
    font_draw(PANEL_X + 5.0f, y0 + 4.0f, 1.0f, UI_ACCENT, FONT_LEFT, "SIZE");
    font_draw(PANEL_X + PANEL_W - 4.0f, y0 + 4.0f, 1.0f, UI_DIM, FONT_RIGHT, "SELECT  < >");
    for (k = 0; k < n; k++) {
        static const char *const lab[3] = { "LENGTH", "WIDTH", "FILL" };
        float x, y, w, h, cy;
        int on = k == g_bld.sizeRow;
        char v[16];
        const char *l = r[k] == SR_LEN && g_parts[p->def].kind == PK_SHELL ? "HEIGHT" : lab[r[k]];
        btn_rect(n, k, 0, &x, &y, &w, &h);
        cy = y + h * 0.5f;
        if (on) draw_rect(PANEL_X + 1.0f, y - 1.0f, PANEL_W - 2.0f, h + 2.0f, RGBA(84, 62, 34, 200));
        font_draw(PANEL_X + 4.0f, cy, 1.0f, on ? UI_ACCENT : UI_TEXT, FONT_LEFT | FONT_VCENTER, l);
        bld_icon_button(x, y, w, h, -1, "-", 0);
        row_value(p, r[k], v, (int)sizeof v);
        font_draw(x + w + 19.0f, cy, 1.0f, UI_TEXT, FONT_CENTER | FONT_VCENTER, v);
        btn_rect(n, k, 1, &x, &y, &w, &h);
        bld_icon_button(x, y, w, h, -1, "+", 0);
    }
}
