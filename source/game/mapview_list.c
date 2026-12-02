// mapview_list.c - the map's right-hand list panel. Two tabs: CRAFTS (every craft, six
// rows that scroll - drag the list or step with PREV / NEXT; NEAREST picks the closest
// craft to the active one, then the next closest on each tap) and BODIES (tap a body to
// focus it and open NAVIGATE TO). While NAVIGATE TO offers FLY HERE (debug autopilot) the
// button covers the top of the panel and the short body list sits under it.
#include <3ds.h>
#include <stdio.h>
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define ROWS_C 6              // craft rows shown
#define ROWS_B 7              // body rows shown
#define RH 11.0f
#define LX 162.0f
#define LY 49.0f
#define LW 148.0f
#define FLY_Y 94.0f           // short body list under FLY HERE: 3 rows of 12 px
#define FLY_RH 12.0f
#define FLY_ROWS 3

enum { TAB_CRAFTS, TAB_BODIES };
static const float k_tab[2][4] = { { 160, 35, 78, 13 }, { 239, 35, 77, 13 } };
static const float k_cb[3][4] = { { 162, 118, 46, 18 }, { 211, 118, 54, 18 }, { 268, 118, 46, 18 } };
static const char *const k_cbLab[3] = { "PREV", "NEAREST", "NEXT" };
static int s_tab, s_top, s_lastSel = -1;
static int s_rank, s_rankSel = -1;           // NEAREST: rank picked last and the craft it gave
static int s_lDrag, s_lMoved, s_ly, s_lyLast; // finger on the craft list

void mv_list_open(void) { s_lastSel = -1; s_rankSel = -1; s_lDrag = 0; }

static int in4(const float *r, int x, int y) {
    return (float)x >= r[0] && (float)x < r[0] + r[2] && (float)y >= r[1] && (float)y < r[1] + r[3];
}

int mv_list_hit(int x, int y) { return x >= 158 && y >= 34 && y < 138; }

static int craft_rows(const World *w, int *idx) {
    int n = 0, i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (mv_craft_ok(w, i)) idx[n++] = i;
    return n;
}

static int pos_of(const int *idx, int n, int sel) {
    int i;
    for (i = 0; i < n; i++) if (idx[i] == sel) return i;
    return -1;
}

static int body_window(int n, int cur, int rows) {
    int s = cur - 1;
    if (s > n - rows) s = n - rows;
    return s < 0 ? 0 : s;
}

static void clamp_top(int n) {
    if (s_top > n - ROWS_C) s_top = n - ROWS_C;
    if (s_top < 0) s_top = 0;
}

// Select a craft from the list; a view following a craft follows the new one.
static void pick(World *w, int i) {
    MapState *m = &g_map;
    if (!mv_craft_ok(w, i)) return;
    if (m->follow >= 0) {
        m->follow = i;
        m->focus = m->cycleHome = w->crafts[i].soi;
        m->cycleIdx = 0;
        m->anchorBody = -1;
        m->pan = v2d(0.0, 0.0);
    }
    mv_select_craft(w, i);
}

// rank-th closest craft to the active one (the active craft itself left out); -1 = none.
static int nearest(const World *w, const int *idx, int n, int rank) {
    int ord[WORLD_MAX_CRAFTS], k = 0, i, j;
    double d[WORLD_MAX_CRAFTS];
    Vec2d ref;
    if (!mv_craft_ok(w, w->active)) return -1;
    ref = w->crafts[w->active].pos;
    for (i = 0; i < n; i++) {
        double di;
        if (idx[i] == w->active) continue;
        di = v2d_len(v2d_sub(w->crafts[idx[i]].pos, ref));
        for (j = k; j > 0 && d[j - 1] > di; j--) { d[j] = d[j - 1]; ord[j] = ord[j - 1]; }
        d[j] = di; ord[j] = idx[i];
        k++;
    }
    return k ? ord[rank % k] : -1;
}

static void crafts_update(World *w) {
    MapState *m = &g_map;
    int idx[WORLD_MAX_CRAFTS], n = craft_rows(w, idx), cur = pos_of(idx, n, m->sel), tx = input_touch_x(),
        ty = input_touch_y();
    const float list[4] = { LX, LY, LW + 6.0f, RH * (float)ROWS_C };
    if (n > 0 && ui_tap(k_cb[0][0], k_cb[0][1], k_cb[0][2], k_cb[0][3])) pick(w, idx[cur < 0 ? 0 : (cur + n - 1) % n]);
    if (n > 0 && ui_tap(k_cb[2][0], k_cb[2][1], k_cb[2][2], k_cb[2][3])) pick(w, idx[(cur + 1) % n]);
    if (ui_tap(k_cb[1][0], k_cb[1][1], k_cb[1][2], k_cb[1][3])) {
        int rank = m->sel == s_rankSel ? s_rank + 1 : 0, i = nearest(w, idx, n, rank);
        if (i >= 0) { pick(w, i); s_rank = rank; s_rankSel = m->sel; }
    }
    // the list: a drag scrolls it a row at a time, a tap picks the row
    if (input_touch_down() && in4(list, tx, ty)) { s_lDrag = 1; s_lMoved = 0; s_ly = s_lyLast = ty; }
    else if (s_lDrag && input_touch_held()) {
        int rows = (ty - s_ly) / (int)RH;
        s_lyLast = ty;
        if (rows != 0) { s_top -= rows; s_ly += rows * (int)RH; s_lMoved = 1; clamp_top(n); }
    } else if (s_lDrag && !input_touch_held()) {
        int r = (int)(((float)s_lyLast - LY) / RH);
        if (!s_lMoved && r >= 0 && r < ROWS_C && s_top + r < n) pick(w, idx[s_top + r]);
        s_lDrag = 0;
    }
    cur = pos_of(idx, n, m->sel);
    if (m->sel != s_lastSel && cur >= 0) {   // a new selection is scrolled into view
        if (cur < s_top) s_top = cur;
        if (cur >= s_top + ROWS_C) s_top = cur - ROWS_C + 1;
        s_lastSel = m->sel;
    }
    clamp_top(n);
}

static void bodies_update(float y0, float rh, int rows) {
    MapState *m = &g_map;
    int list[BODY_COUNT], bn = mv_cycle_list(m->cycleHome, list), cur = 0, s, i;
    for (i = 0; i < bn; i++) if (list[i] == m->focus) cur = i;
    s = body_window(bn, cur, rows);
    for (i = s; i < bn && i < s + rows; i++)
        if (ui_tap(LX, y0 + rh * (float)(i - s), LW, rh)) {
            mv_set_focus(list[i], 0);
            mv_nav_set(list[i]);   // and show NAVIGATE TO that body
        }
}

void mv_list_update(World *w) {
    int i;
    if (mv_nav_fly_area()) { bodies_update(FLY_Y, FLY_RH, FLY_ROWS); return; }
    for (i = 0; i < 2; i++) if (ui_tap(k_tab[i][0], k_tab[i][1], k_tab[i][2], k_tab[i][3])) s_tab = i;
    if (s_tab == TAB_CRAFTS) crafts_update(w);
    else bodies_update(LY, RH, ROWS_B);
}

static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

static void bodies_draw(float y0, float rh, int rows) {
    MapState *m = &g_map;
    int list[BODY_COUNT], bn = mv_cycle_list(m->cycleHome, list), cur = 0, s, i;
    char b[24];
    for (i = 0; i < bn; i++) if (list[i] == m->focus) cur = i;
    s = body_window(bn, cur, rows);
    for (i = s; i < bn && i < s + rows; i++) {
        float y = y0 + rh * (float)(i - s);
        int isF = list[i] == m->focus;
        if (isF) draw_rect(LX, y, LW, rh - 1.0f, RGBA(120, 170, 255, 50));
        snprintf(b, sizeof b, "%s", g_bodies[list[i]].name);
        upper(b);
        font_draw(LX + 12.0f, y + (rh - 8.0f) * 0.5f, 1.0f, isF ? RGB(170, 205, 255) : UI_TEXT, 0, b);
    }
}

static void crafts_draw(const World *w) {
    MapState *m = &g_map;
    int idx[WORLD_MAX_CRAFTS], n = craft_rows(w, idx), r, act = mv_craft_ok(w, w->active);
    char b[24];
    for (r = 0; r < ROWS_C && s_top + r < n; r++) {
        int i = idx[s_top + r], isSel = i == m->sel;
        const Craft *c = &w->crafts[i];
        float y = LY + RH * (float)r;
        if (isSel) draw_rect(LX, y, LW, RH - 1.0f, RGBA(255, 168, 64, 55));
        if (i == w->active)   // drawn marker for the craft in control
            draw_tri(LX + 3.0f, y + 2.0f, LX + 3.0f, y + 8.0f, LX + 8.0f, y + 5.0f, UI_ACCENT);
        snprintf(b, sizeof b, "%.13s", c->name);   // leaves room for the distance
        font_draw(LX + 12.0f, y + 1.5f, 1.0f, isSel ? UI_ACCENT : c->kind == CRAFT_DEBRIS ? UI_DIM : UI_TEXT, 0, b);
        if (act && i != w->active) {   // distance from the active craft
            mv_fmt_dist(b, sizeof b, v2d_len(v2d_sub(c->pos, w->crafts[w->active].pos)));
            font_draw(LX + LW - 2.0f, y + 1.5f, 1.0f, UI_DIM, FONT_RIGHT, b);
        }
    }
    if (n > ROWS_C) {   // scroll bar
        float h = RH * (float)ROWS_C, th = h * (float)ROWS_C / (float)n;
        draw_rect(LX + LW + 2.0f, LY, 3.0f, h, RGBA(255, 255, 255, 30));
        draw_rect(LX + LW + 2.0f, LY + h * (float)s_top / (float)n, 3.0f, th, RGBA(255, 190, 110, 170));
    }
    if (n == 0) font_draw(LX + LW * 0.5f, LY + 20.0f, 1.0f, UI_DIM, FONT_CENTER, "NO CRAFT");
    for (r = 0; r < 3; r++)
        ui_button(k_cb[r][0], k_cb[r][1], k_cb[r][2], k_cb[r][3], -1, k_cbLab[r],
                  n > (r == 1 ? 1 : 0) && (r != 1 || act) ? 0 : UI_DISABLED);
}

void mv_list_draw(const World *w) {
    int idx[WORLD_MAX_CRAFTS], n, i;
    char b[24];
    ui_panel(158.0f, 34.0f, 160.0f, 104.0f);
    if (mv_nav_fly_area()) {   // FLY HERE covers the craft list
        font_draw(166.0f, 85.0f, 1.0f, UI_DIM, 0, "BODY");
        bodies_draw(FLY_Y, FLY_RH, FLY_ROWS);
        return;
    }
    n = craft_rows(w, idx);
    for (i = 0; i < 2; i++) {
        int on = s_tab == i;
        if (on) draw_rect(k_tab[i][0], k_tab[i][1], k_tab[i][2], k_tab[i][3], RGBA(84, 62, 34, 225));
        draw_rect(k_tab[i][0], k_tab[i][1] + k_tab[i][3] - 1.0f, k_tab[i][2], 1.0f, on ? UI_ACCENT : UI_PANEL_EDGE);
        if (i == TAB_CRAFTS) snprintf(b, sizeof b, "CRAFTS %d", n); else snprintf(b, sizeof b, "BODIES");
        font_draw(k_tab[i][0] + k_tab[i][2] * 0.5f, k_tab[i][1] + 3.0f, 1.0f, on ? UI_ACCENT : UI_DIM, FONT_CENTER, b);
    }
    if (s_tab == TAB_CRAFTS) crafts_draw(w);
    else bodies_draw(LY, RH, ROWS_B);
}
