// mapview_info.c - the map's top screen: only numbers. Craft and status, AP / PE and the
// encounter, the maneuver node, NAVIGATE TO (mapview_nav.c) or what the controls do.
// Left free: x 140..260 at the top (messages, fps) and the autopilot panel (4,64)-(140,100).
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "worldsave_fmt.h"
#include "../gfx/draw.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define PX 264.0f            // orbit panel, top right
#define PW 132.0f
#define LY 106.0f            // the two big panels
#define LW 194.0f
#define LH 130.0f

static void row(float x, float y, float w, const char *label, uint32_t lcol, uint32_t vcol, const char *val) {
    font_draw(x + 8.0f, y, 1.0f, lcol, 0, label);
    font_draw(x + w - 8.0f, y, 1.0f, vcol, FONT_RIGHT, val);
}

static void draw_header(const World *w, const Craft *c, int have, const Orbit *o, int bound) {
    char b[48];
    double R = c ? g_bodies[c->soi].radius : 0.0;
    ui_panel(4.0f, 4.0f, PW, 54.0f);
    if (!c) { font_draw(12.0f, 10.0f, 1.0f, UI_DIM, 0, "NO CRAFT"); return; }
    wsfmt_display_name(b, (int)sizeof b, c->name, "CRAFT");
    font_draw(12.0f, 10.0f, 1.0f, g_map.sel == w->active ? UI_ACCENT : UI_TEXT, FONT_SHADOW, b);
    if (c->grounded || c->parked)
        snprintf(b, sizeof b, c->floating ? "AFLOAT ON %s" : "LANDED ON %s", g_bodies[c->soi].name);
    else if (!have) snprintf(b, sizeof b, "NO ORBIT");
    else if (o->rp < R) snprintf(b, sizeof b, bound ? "SUBORBITAL, IMPACT" : "IMPACT COURSE");
    else if (!bound) snprintf(b, sizeof b, "ESCAPING %s", g_bodies[c->soi].name);
    else snprintf(b, sizeof b, "ORBITING %s", g_bodies[c->soi].name);
    font_draw(12.0f, 22.0f, 1.0f, UI_TEXT, 0, mv_upper(b));
    font_draw(12.0f, 34.0f, 1.0f, UI_DIM, 0, g_map.sel == w->active ? "YOUR CRAFT" : g_map.sel == mv_home_craft(w) ? "YOU ARE ON BOARD" : "ANOTHER CRAFT");
    if (w->warpIndex > 0) {
        snprintf(b, sizeof b, mv_warp_active() ? "WARP x%g  B: STOP" : "WARP x%g", (double)world_warp_levels[w->warpIndex]);
        font_draw(12.0f, 46.0f, 1.0f, UI_ACCENT, 0, b);
    }
}

static void draw_orbit(const World *w, int have, const Orbit *o, int bound) {
    const Encounter *e = have ? mv_encounter(w, g_map.sel, o) : NULL;
    double R = have ? g_bodies[o->body].radius : 0.0;
    char b[32];
    ui_panel(PX, 4.0f, PW, e ? 78.0f : 42.0f);
    font_draw(PX + 8.0f, 10.0f, 1.0f, UI_DIM, 0, "ORBIT");
    if (bound) mv_fmt_dist(b, sizeof b, o->ra - R); else snprintf(b, sizeof b, have ? "ESCAPES" : "---");
    row(PX, 22.0f, PW, "AP", UI_DIM, RGB(170, 215, 255), b);
    if (have) mv_fmt_dist(b, sizeof b, o->rp - R); else snprintf(b, sizeof b, "---");
    row(PX, 34.0f, PW, "PE", UI_DIM, have && o->rp < R ? UI_BAD : RGB(255, 190, 130), b);
    if (!e) return;
    row(PX, 46.0f, PW, "ENCOUNTER", UI_DIM, COL_ENC, mv_upper(g_bodies[e->child].name));
    mv_fmt_time(b, sizeof b, e->tEnter - w->time);
    row(PX, 58.0f, PW, "IN", UI_DIM, COL_ENC, b);
    mv_fmt_dist(b, sizeof b, e->peAlt);
    row(PX, 70.0f, PW, "PE THERE", UI_DIM, e->peAlt < 0.0 ? UI_BAD : COL_ENC, e->inOk ? b : "---");
}

// Panel (x, y) LW x LH: what the node does and how much of it is left.
void mv_info_node(const World *w, float x, float y) {
    const MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    double R = g_bodies[n->body].radius, bt = isfinite(n->burnTime) ? n->burnTime : 0.0;
    float q = y + 6.0f;
    char b[40], d[20];
    ui_panel(x, y, LW, LH);
    mv_plan_name(d, (int)sizeof d, g_plan.sel);
    row(x, q, LW, d, mv_plan_col(g_plan.sel), mv_plan_col(g_plan.sel), mv_upper(g_bodies[n->body].name));
    if (n->bad) {
        font_draw(x + 8.0f, y + 24.0f, 1.0f, UI_BAD, 0, "THE PATH BEFORE IT DOES NOT");
        font_draw(x + 8.0f, y + 37.0f, 1.0f, UI_BAD, 0, "GO THERE");
        return;
    }
#define ROW(lab, col) row(x, q += 13.0f, LW, lab, UI_DIM, col, b)
    if (n->frozen && w->time >= n->t - 0.5 * bt) snprintf(b, sizeof b, "BURN NOW");
    else mv_fmt_time(b, sizeof b, n->t - w->time);
    ROW("TIME TO NODE", n->t - w->time < 60.0 ? UI_ACCENT : UI_TEXT);
    snprintf(b, sizeof b, "%.1f M/S", n->frozen ? n->left : p->dv);
    ROW(n->frozen ? "DELTA-V LEFT" : "DELTA-V", UI_TEXT);
    if (!(p->dv > 0.05)) snprintf(b, sizeof b, "---");
    else if (isfinite(n->burnTime)) mv_fmt_time(b, sizeof b, n->burnTime);
    else snprintf(b, sizeof b, "NO FUEL");
    ROW("BURN TIME", isfinite(n->burnTime) ? UI_TEXT : UI_BAD);
    snprintf(b, sizeof b, "%+.1f M/S", n->pro);
    ROW("PROGRADE", RGB(150, 235, 120));
    snprintf(b, sizeof b, "%+.1f M/S", n->rad);
    ROW("RADIAL OUT", RGB(110, 205, 255));
    if (!p->ok) return;
    if (isfinite(p->after.ra) && p->after.ra <= g_bodies[n->body].soi) mv_fmt_dist(b, sizeof b, p->after.ra - R);
    else snprintf(b, sizeof b, "ESCAPES");
    ROW("NEW AP", UI_TEXT);
    mv_fmt_dist(b, sizeof b, p->after.rp - R);
    ROW("NEW PE", p->after.rp < R ? UI_BAD : UI_TEXT);
    if (p->enc) {
        mv_fmt_dist(d, sizeof d, p->peAlt);
        snprintf(b, sizeof b, "%s PE %s", mv_upper(g_bodies[p->child].name), d);
        ROW("THEN", p->peAlt < 0.0 ? UI_BAD : COL_NODE);
    } else if (p->exits || p->impact) {
        mv_fmt_time(d, sizeof d, p->tEnd - w->time);
        snprintf(b, sizeof b, p->exits ? "LEAVES IN %s" : "IMPACT IN %s", d);
        ROW("THEN", p->impact ? UI_BAD : COL_NODE);
    }
#undef ROW
}

static void draw_hints(float x, float y) {
    static const char *const map[] = { "MAP CONTROLS", "CIRCLE PAD OR DRAG: MOVE VIEW", "L AND R: ZOOM",
                                       "TAP YOUR ORBIT: NODE OR WARP", "FOCUS CRAFT: FOLLOW IT", "SELECT: CLOSE MAP",
                                       "THE SHIP CAN'T BE STEERED HERE" };
    static const char *const node[] = { "NODE CONTROLS", "PULL A HANDLE: MORE DELTA-V", "PULL FURTHER: FASTER",
                                        "PUSH IT IN: LESS DELTA-V", "TAP A HANDLE: 0.5 M/S",
                                        "DRAG THE MIDDLE: MOVE NODE", "RED X: DELETE, B: DONE" };
    const char *const *s = g_node.has && g_node.editing ? node : map;
    int i;
    ui_panel(x, y, LW, LH);
    for (i = 0; i < 7; i++)
        font_draw(x + 8.0f, y + 8.0f + 17.0f * (float)i, 1.0f, i == 0 ? UI_ACCENT : UI_TEXT, 0, s[i]);
}

void mapview_draw_top(const World *w) {
    const Craft *c = mv_craft_ok(w, g_map.sel) ? &w->crafts[g_map.sel] : NULL;
    Orbit o;
    int have = c && mv_orbit_of(w, g_map.sel, &o);
    // an ellipse reaching past the SOI edge leaves before Ap: shown as escaping
    int bound = have && isfinite(o.period) && o.ra <= g_bodies[o.body].soi;
    mv_draw_sky(400.0f, 240.0f);
    draw_header(w, c, have, &o, bound);
    draw_orbit(w, have, &o, bound);
    if (mv_nav_open()) mv_nav_draw_panel(w, 4.0f, LY);
    else draw_hints(4.0f, LY);
    if (g_node.has) mv_info_node(w, 202.0f, LY);
    else {
        ui_panel(202.0f, LY, LW, 22.0f);
        row(202.0f, LY + 7.0f, LW, "NODE", UI_DIM, UI_DIM, "NONE");
    }
}
