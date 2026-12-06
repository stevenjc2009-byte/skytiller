// mapview_list.c - the lists opened over the map by the CRAFTS and BODIES buttons. CRAFTS:
// every craft, six rows that scroll (drag, or PREV / NEXT; NEAREST picks the closest craft
// to the active one, then the next closest on each tap). BODIES: tap a body to look at it
// and open NAVIGATE TO.
#include <3ds.h>
#include <stdio.h>
#include "mapview_int.h"
#include "nethud_map.h"
#include "worldsave_fmt.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define ROWS 6                // rows shown
#define RH 14.0f
#define LX 8.0f
#define LW 152.0f
#define PX 4.0f               // panel
#define PW 164.0f
#define PY_C 92.0f            // craft list: rows and a row of buttons
#define PY_B (MV_BAR_Y - 2.0f - s_h)   // body list: as tall as it needs
#define ROW0 (PY_C + 18.0f)

static const float k_cb[3][4] = { { 8, 196, 50, 18 }, { 60, 196, 54, 18 }, { 116, 196, 48, 18 } };
static const char *const k_cbLab[3] = { "PREV", "NEAREST", "NEXT" };
static int s_which, s_top, s_lastSel = -1;
static int s_rank, s_rankSel = -1;           // NEAREST: rank picked last and the craft it gave
static int s_lDrag, s_lMoved, s_ly, s_lyLast; // finger on the craft list
static float s_h;                            // height of the body list

// LEFT-HANDED: the whole panel moves to the other side (rows and buttons keep their order).
// Every x below is a right-handed one plus off().
static float off(void) { return uiopt_mx(PX, PW) - PX; }

static float body_rows(int *list, int *n) {
    *n = mv_cycle_list(g_map.cycleHome, list);
    s_h = 20.0f + RH * (float)*n;
    return PY_B + 18.0f;
}

int mv_list_which(void) { return s_which; }

void mv_list_set(int which) {
    s_which = which;
    s_lastSel = -1;
    s_rankSel = -1;
    s_lDrag = 0;
}

static int in4(const float *r, int x, int y) {
    return (float)x >= r[0] && (float)x < r[0] + r[2] && (float)y >= r[1] && (float)y < r[1] + r[3];
}

// Labels keep off the open list.
void mv_list_block(void) {
    int list[BODY_COUNT], n;
    if (s_which == MV_LIST_NONE) return;
    body_rows(list, &n);
    mv_label_block(PX + off(), s_which == MV_LIST_CRAFTS ? PY_C : PY_B, PX + off() + PW, MV_BAR_Y);
}

int mv_list_hit(int x, int y) {
    int list[BODY_COUNT], n;
    float edge = (float)(uiopt_left() ? (int)MV_W - 1 - x : x);   // from the side the panel is on
    if (s_which == MV_LIST_NONE || edge >= PX + PW || (float)y >= MV_BAR_Y - 2.0f) return 0;
    if (s_which == MV_LIST_CRAFTS) return (float)y >= PY_C;
    body_rows(list, &n);
    return (float)y >= PY_B;
}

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

static void clamp_top(int n) {
    if (s_top > n - ROWS) s_top = n - ROWS;
    if (s_top < 0) s_top = 0;
}

// Select a craft from the list; a view following a craft follows the new one.
static void pick(World *w, int i) {
    if (!mv_craft_ok(w, i)) return;
    if (g_map.follow >= 0) mv_follow_craft(w, i);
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
    const float list[4] = { LX + off(), ROW0, LW + 6.0f, RH * (float)ROWS };
    if (n > 0 && ui_tap(k_cb[0][0] + off(), k_cb[0][1], k_cb[0][2], k_cb[0][3])) pick(w, idx[cur < 0 ? 0 : (cur + n - 1) % n]);
    if (n > 0 && ui_tap(k_cb[2][0] + off(), k_cb[2][1], k_cb[2][2], k_cb[2][3])) pick(w, idx[(cur + 1) % n]);
    if (ui_tap(k_cb[1][0] + off(), k_cb[1][1], k_cb[1][2], k_cb[1][3])) {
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
        int r = (int)(((float)s_lyLast - ROW0) / RH);
        if (!s_lMoved && r >= 0 && r < ROWS && s_top + r < n) pick(w, idx[s_top + r]);
        s_lDrag = 0;
    }
    cur = pos_of(idx, n, m->sel);
    if (m->sel != s_lastSel && cur >= 0) {   // a new selection is scrolled into view
        if (cur < s_top) s_top = cur;
        if (cur >= s_top + ROWS) s_top = cur - ROWS + 1;
        s_lastSel = m->sel;
    }
    clamp_top(n);
}

static void bodies_update(void) {
    int list[BODY_COUNT], n, i;
    float y0 = body_rows(list, &n);
    for (i = 0; i < n; i++)
        if (ui_tap(LX + off(), y0 + RH * (float)i, LW, RH)) {
            mv_set_focus(list[i]);
            mv_nav_set(list[i]);   // and show NAVIGATE TO that body
            mv_list_set(MV_LIST_NONE);
            return;
        }
}

void mv_list_update(World *w, int own) {
    if (!own || s_which == MV_LIST_NONE) { s_lDrag = 0; return; }
    if (s_which == MV_LIST_CRAFTS) crafts_update(w);
    else bodies_update();
}

static void bodies_draw(void) {
    int list[BODY_COUNT], n, i;
    float y0 = body_rows(list, &n);
    float lx = LX + off();
    draw_rect(PX + off(), PY_B, PW, s_h, RGB(14, 17, 24));   // solid: orbits must not show through the list
    ui_panel(PX + off(), PY_B, PW, s_h);
    font_draw(lx + 4.0f, PY_B + 6.0f, 1.0f, UI_ACCENT, 0, "BODIES");
    for (i = 0; i < n; i++) {
        float y = y0 + RH * (float)i;
        int isF = list[i] == g_map.focus;
        if (isF) draw_rect(lx, y, LW, RH - 1.0f, RGBA(120, 170, 255, 50));
        font_draw(lx + 12.0f, y + 3.0f, 1.0f, isF ? RGB(170, 205, 255) : UI_TEXT, 0, mv_upper(g_bodies[list[i]].name));
    }
}

static void crafts_draw(const World *w) {
    MapState *m = &g_map;
    int idx[WORLD_MAX_CRAFTS], n = craft_rows(w, idx), r, act = mv_craft_ok(w, w->active);
    char b[24];
    uint32_t rowCol, ownCol;
    float lx = LX + off();
    for (r = 0; r < ROWS && s_top + r < n; r++) {
        int i = idx[s_top + r], isSel = i == m->sel;
        const Craft *c = &w->crafts[i];
        float y = ROW0 + RH * (float)r;
        if (isSel) draw_rect(lx, y, LW, RH - 1.0f, RGBA(255, 168, 64, 55));
        if (i == w->active)   // drawn marker for the craft in control
            draw_tri(lx + 3.0f, y + 3.0f, lx + 3.0f, y + 11.0f, lx + 9.0f, y + 7.0f, UI_ACCENT);
        {
            char nm[16];
            wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
            snprintf(b, sizeof b, "%.13s", nm);   // leaves room for the distance
        }
        rowCol = isSel ? UI_ACCENT : c->kind == CRAFT_DEBRIS ? UI_DIM : UI_TEXT;
        if (nethud_list_label(c, b, (int)sizeof b, &ownCol) && !isSel) rowCol = ownCol;   // N8: other player's craft
        font_draw(lx + 12.0f, y + 3.0f, 1.0f, rowCol, 0, b);
        if (act && i != w->active) {   // distance from the active craft
            mv_fmt_dist(b, sizeof b, v2d_len(v2d_sub(c->pos, w->crafts[w->active].pos)));
            font_draw(lx + LW - 2.0f, y + 3.0f, 1.0f, UI_DIM, FONT_RIGHT, b);
        }
    }
    if (n > ROWS) {   // scroll bar
        float h = RH * (float)ROWS, th = h * (float)ROWS / (float)n;
        draw_rect(lx + LW + 2.0f, ROW0, 3.0f, h, RGBA(255, 255, 255, 30));
        draw_rect(lx + LW + 2.0f, ROW0 + h * (float)s_top / (float)n, 3.0f, th, RGBA(255, 190, 110, 170));
    }
    if (n == 0) font_draw(lx + LW * 0.5f, ROW0 + 20.0f, 1.0f, UI_DIM, FONT_CENTER, "NO CRAFT");
    for (r = 0; r < 3; r++)
        ui_button(k_cb[r][0] + off(), k_cb[r][1], k_cb[r][2], k_cb[r][3], -1, k_cbLab[r],
                  n > (r == 1 ? 1 : 0) && (r != 1 || act) ? 0 : UI_DISABLED);
}

void mv_list_draw(const World *w) {
    int idx[WORLD_MAX_CRAFTS];
    char b[24];
    if (s_which == MV_LIST_NONE) return;
    if (s_which == MV_LIST_BODIES) { bodies_draw(); return; }
    draw_rect(PX + off(), PY_C, PW, MV_BAR_Y - 2.0f - PY_C, RGB(14, 17, 24));
    ui_panel(PX + off(), PY_C, PW, MV_BAR_Y - 2.0f - PY_C);
    snprintf(b, sizeof b, "CRAFTS %d", craft_rows(w, idx));
    font_draw(LX + off() + 4.0f, PY_C + 6.0f, 1.0f, UI_ACCENT, 0, b);
    crafts_draw(w);
}
