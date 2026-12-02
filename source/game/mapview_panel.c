// mapview_panel.c - bottom screen of the orbital map: orbit numbers, buttons, touch
// handling (drag pans the top view). Lists: mapview_list.c; node editor: mapview_node_panel.c.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define COL_ENC RGB(110, 235, 210)

typedef struct { float x, y, w, h; } Rect;
enum { B_FOCUS, B_NEXT, B_CONTROL, B_NODE, B_ZOUT, B_ZIN, B_ENC, B_RESET, B_COUNT };
static const Rect s_btn[B_COUNT] = {
    { 4, 144, 78, 36 }, { 86, 144, 78, 36 }, { 168, 144, 70, 36 }, { 242, 144, 74, 36 },
    { 4, 186, 60, 30 }, { 68, 186, 60, 30 }, { 132, 186, 88, 30 }, { 224, 186, 92, 30 },
};
static const char *const s_btnLabel[B_COUNT] = {
    "FOCUS CRAFT", "NEXT BODY", "CONTROL", NULL, NULL, NULL, "FOCUS ENC", "FIT ORBIT",
};

static int in_rect(const Rect *r, int x, int y) {
    return (float)x >= r->x && (float)x < r->x + r->w && (float)y >= r->y && (float)y < r->y + r->h;
}

static int hit_widget(int x, int y) {
    int i;
    if (mv_node_panel_hit(x, y)) return 1;
    for (i = 0; i < B_COUNT; i++) if (in_rect(&s_btn[i], x, y)) return 1;
    return mv_list_hit(x, y) || mv_nav_hit(x, y);
}

// Debris and wrecks are listed (and can be focused) but never flown.
static int can_control(const World *w, int i) {
    return mv_craft_ok(w, i) && w->crafts[i].kind != CRAFT_DEBRIS && !w->crafts[i].destroyedFlag;
}

void mv_panel_update(World *w) {
    static int s_drag, s_lx, s_ly, s_moved;
    MapState *m = &g_map;
    int tx = input_touch_x(), ty = input_touch_y();
    Orbit o;
    const Encounter *enc = NULL;

    mv_nav_update(w);
    mv_node_update(w);
    if (input_touch_down()) { s_drag = !hit_widget(tx, ty); s_lx = tx; s_ly = ty; s_moved = 0; }
    else if (input_touch_held() && s_drag) {
        if (tx != s_lx || ty != s_ly) mv_pan_px(w, (float)(tx - s_lx), (float)(ty - s_ly));
        s_moved += abs(tx - s_lx) + abs(ty - s_ly);
        s_lx = tx; s_ly = ty;
    } else if (!input_touch_held()) {
        if (input_touch_up() && s_drag && s_moved < 4) mv_nav_close();   // tap on empty space
        s_drag = 0;
    }

    if (g_node.editing) { mv_node_panel_update(w); return; }   // the editor has the whole panel
    if (ui_tap(s_btn[B_NODE].x, s_btn[B_NODE].y, s_btn[B_NODE].w, s_btn[B_NODE].h) && mv_node_edit(w)) {
        mv_nav_close();
        mv_select_craft(w, w->active);
        return;
    }
    if (ui_touching(s_btn[B_ZOUT].x, s_btn[B_ZOUT].y, s_btn[B_ZOUT].w, s_btn[B_ZOUT].h)) mv_zoom(expf(-2.6f / 60.0f));
    if (ui_touching(s_btn[B_ZIN].x, s_btn[B_ZIN].y, s_btn[B_ZIN].w, s_btn[B_ZIN].h)) mv_zoom(expf(2.6f / 60.0f));
    if (ui_tap(s_btn[B_FOCUS].x, s_btn[B_FOCUS].y, s_btn[B_FOCUS].w, s_btn[B_FOCUS].h)) mv_focus_craft(w);
    if (ui_tap(s_btn[B_NEXT].x, s_btn[B_NEXT].y, s_btn[B_NEXT].w, s_btn[B_NEXT].h)) mv_cycle_body(1);
    if (ui_tap(s_btn[B_CONTROL].x, s_btn[B_CONTROL].y, s_btn[B_CONTROL].w, s_btn[B_CONTROL].h) &&
        can_control(w, m->sel) && m->sel != w->active)
        world_set_active(w, m->sel);
    if (ui_tap(s_btn[B_RESET].x, s_btn[B_RESET].y, s_btn[B_RESET].w, s_btn[B_RESET].h)) mv_fit_view(w);
    if (mv_craft_ok(w, m->sel) && mv_orbit_of(w, m->sel, &o)) enc = mv_encounter(w, m->sel, &o);
    if (enc && ui_tap(s_btn[B_ENC].x, s_btn[B_ENC].y, s_btn[B_ENC].w, s_btn[B_ENC].h))
        mv_focus_encounter(o.body, enc->child, enc->childRel);
    mv_list_update(w);
}

static void row(float y, const char *label, uint32_t col, const char *val) {
    font_draw(10.0f, y, 1.0f, UI_DIM, 0, label);
    font_draw(150.0f, y, 1.0f, col, FONT_RIGHT, val);
}

static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

void mapview_draw_bottom(const World *w) {
    MapState *m = &g_map;
    const Craft *c = mv_craft_ok(w, m->sel) ? &w->crafts[m->sel] : NULL;
    Orbit o;
    int have = c && mv_orbit_of(w, m->sel, &o);
    const Encounter *enc = have ? mv_encounter(w, m->sel, &o) : NULL;
    char b[40], b2[24], status[40];
    double R = c ? g_bodies[c->soi].radius : 0.0;
    // an ellipse reaching past the SOI edge leaves before Ap: shown as escaping
    int bound = have && isfinite(o.period) && o.ra <= g_bodies[o.body].soi;

    draw_gradient_v(0.0f, 0.0f, 320.0f, 240.0f, RGB(10, 12, 18), RGB(16, 19, 27));

    // ---- header
    ui_panel(4.0f, 4.0f, 312.0f, 26.0f);
    if (c) {
        if (c->grounded || c->parked)
            snprintf(status, sizeof status, c->floating ? "AFLOAT ON %s" : "LANDED ON %s", g_bodies[c->soi].name);
        else if (!have) snprintf(status, sizeof status, "NO ORBIT");
        else if (o.rp < R) snprintf(status, sizeof status, bound ? "SUBORBITAL, IMPACT" : "IMPACT COURSE");
        else if (!bound) snprintf(status, sizeof status, "ESCAPING %s", g_bodies[c->soi].name);
        else snprintf(status, sizeof status, "ORBITING %s", g_bodies[c->soi].name);
        upper(status);
        font_draw(12.0f, 8.0f, 1.0f, m->sel == w->active ? UI_ACCENT : UI_TEXT, FONT_SHADOW, c->name);
        font_draw(12.0f, 18.0f, 1.0f, UI_DIM, 0, status);
        if (w->warpIndex > 0) {
            snprintf(b, sizeof b, "WARP x%g", (double)world_warp_levels[w->warpIndex]);
            font_draw(308.0f, 8.0f, 1.0f, UI_ACCENT, FONT_RIGHT, b);
        }
        font_draw(308.0f, 18.0f, 1.0f, UI_DIM, FONT_RIGHT, m->sel == w->active ? "ACTIVE CRAFT" : "OTHER CRAFT");
    } else font_draw(12.0f, 13.0f, 1.0f, UI_DIM, 0, "NO CRAFT");

    if (g_node.editing) { mv_node_draw_bottom(w); return; }

    // ---- numbers (or the NAVIGATE TO panel in their place)
    if (mv_nav_open()) mv_nav_draw_bottom(w);
    else {
        ui_panel(4.0f, 34.0f, 152.0f, 104.0f);
        if (bound) { mv_fmt_dist(b, sizeof b, o.ra - R); } else snprintf(b, sizeof b, "---");
        row(40.0f, "AP", UI_TEXT, b);
        if (have) mv_fmt_dist(b, sizeof b, o.rp - R); else snprintf(b, sizeof b, "---");
        row(52.0f, "PE", have && o.rp < R ? UI_BAD : UI_TEXT, b);
        if (bound) mv_fmt_time(b, sizeof b, o.period); else snprintf(b, sizeof b, "---");
        row(64.0f, "PERIOD", UI_TEXT, b);
        if (bound) mv_fmt_time(b, sizeof b, orbit_time_to_apoapsis(&o, w->time)); else snprintf(b, sizeof b, "---");
        row(76.0f, "TO AP", UI_TEXT, b);
        if (have) {
            double tp = orbit_time_to_periapsis(&o, w->time);
            if (tp >= 0.0) mv_fmt_time(b, sizeof b, tp); else snprintf(b, sizeof b, "PASSED");
        } else snprintf(b, sizeof b, "---");
        row(88.0f, "TO PE", UI_TEXT, b);
        if (have) snprintf(b, sizeof b, "%.3f", o.e); else snprintf(b, sizeof b, "---");
        row(100.0f, "ECCENTRICITY", UI_TEXT, b);
        snprintf(b, sizeof b, "%s", c ? g_bodies[c->soi].name : "---");
        upper(b);
        row(112.0f, "INFLUENCE", UI_TEXT, b);
        if (enc) {
            mv_fmt_time(b2, sizeof b2, enc->tEnter - w->time);
            snprintf(b, sizeof b, "%s %s", g_bodies[enc->child].name, b2);
            upper(b);
            row(124.0f, "ENCOUNTER", COL_ENC, b);
        } else row(124.0f, "ENCOUNTER", UI_DIM, "NONE");
    }

    // ---- craft list / body list
    mv_list_draw(w);
    mv_nav_draw_fly();

    // ---- buttons
    ui_button(s_btn[B_FOCUS].x, s_btn[B_FOCUS].y, s_btn[B_FOCUS].w, s_btn[B_FOCUS].h, -1,
              s_btnLabel[B_FOCUS], (c ? 0 : UI_DISABLED) | (m->follow >= 0 ? UI_ON : 0));
    ui_button(s_btn[B_NEXT].x, s_btn[B_NEXT].y, s_btn[B_NEXT].w, s_btn[B_NEXT].h, -1, s_btnLabel[B_NEXT], 0);
    ui_button(s_btn[B_CONTROL].x, s_btn[B_CONTROL].y, s_btn[B_CONTROL].w, s_btn[B_CONTROL].h, -1,
              c && m->sel == w->active ? "IN CONTROL" : "CONTROL",
              !can_control(w, m->sel) || m->sel == w->active ? UI_DISABLED : 0);
    if (!can_control(w, m->sel) || m->sel == w->active)   // greyed out: reads as unavailable, not as a label
        draw_rect(s_btn[B_CONTROL].x + 1.0f, s_btn[B_CONTROL].y + 1.0f, s_btn[B_CONTROL].w - 2.0f,
                  s_btn[B_CONTROL].h - 2.0f, RGBA(6, 8, 14, 110));
    ui_button(s_btn[B_NODE].x, s_btn[B_NODE].y, s_btn[B_NODE].w, s_btn[B_NODE].h, -1,
              g_node.has ? "EDIT NODE" : "NEW NODE", g_node.has ? UI_ON : mv_node_can(w) ? 0 : UI_DISABLED);
    ui_button(s_btn[B_ZOUT].x, s_btn[B_ZOUT].y, s_btn[B_ZOUT].w, s_btn[B_ZOUT].h, SPR_UI_ZOOM_OUT, NULL, 0);
    ui_button(s_btn[B_ZIN].x, s_btn[B_ZIN].y, s_btn[B_ZIN].w, s_btn[B_ZIN].h, SPR_UI_ZOOM_IN, NULL, 0);
    ui_button(s_btn[B_ENC].x, s_btn[B_ENC].y, s_btn[B_ENC].w, s_btn[B_ENC].h, -1, s_btnLabel[B_ENC],
              enc ? 0 : UI_DISABLED);
    ui_button(s_btn[B_RESET].x, s_btn[B_RESET].y, s_btn[B_RESET].w, s_btn[B_RESET].h, -1, s_btnLabel[B_RESET], 0);
    font_draw(160.0f, 226.0f, 1.0f, UI_DIM, FONT_CENTER, mv_nav_open() ? "B: CLOSE NAVIGATE   SELECT: CLOSE MAP"
                                                                        : "DRAG: PAN   L/R: ZOOM   SELECT: CLOSE");
}
