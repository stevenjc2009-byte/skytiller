// mapview_node_panel.c - the maneuver node editor on the map's bottom screen (replaces the
// orbit numbers, the lists and the buttons while open): node numbers, MOVE NODE (to the
// next Ap / Pe, slide back / on along the orbit, fine and coarse), burn PROGRADE /
// RETROGRADE / RADIAL IN / RADIAL OUT by the delta-v step, CLEAR, DONE and - with DEBUG MENU
// > AUTOPILOT ON, like FLY HERE - AUTO BURN (flight_ap.h flies it). Buttons repeat when held.
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "debugmenu.h"
#include "flight_ap.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define ROW_Y(i) (38.0f + 11.0f * (float)(i))

enum { NB_AP, NB_PE, NB_BACK2, NB_BACK, NB_ON, NB_ON2, NB_STEP, NB_PRO, NB_RETRO, NB_RIN, NB_ROUT,
       NB_CLEAR, NB_AUTO, NB_DONE, NB_COUNT };
static const float k_nb[NB_COUNT][4] = {
    { 162, 48, 74, 22 }, { 240, 48, 74, 22 },
    { 162, 74, 36, 22 }, { 200, 74, 36, 22 }, { 240, 74, 36, 22 }, { 278, 74, 36, 22 },
    { 162, 100, 152, 32 },
    { 4, 144, 75, 36 }, { 83, 144, 75, 36 }, { 162, 144, 75, 36 }, { 241, 144, 75, 36 },
    { 4, 186, 100, 30 }, { 108, 186, 104, 30 }, { 216, 186, 100, 30 },
};
// without AUTO BURN: CLEAR and DONE share the row
static const float k_clear2[4] = { 4, 186, 154, 30 }, k_done2[4] = { 162, 186, 154, 30 };
static const char *const k_lab[NB_COUNT] = { "NEXT AP", "NEXT PE", "<<", "<", ">", ">>", NULL,
    "PROGRADE", "RETROGRADE", "RADIAL IN", "RADIAL OUT", "CLEAR", NULL, "DONE" };
static const double k_step[4] = { 0.1, 1.0, 10.0, 100.0 };
static const double k_slide[4] = { -1.0 / 36.0, -1.0 / 360.0, 1.0 / 360.0, 1.0 / 36.0 };
static int s_held[NB_COUNT];

static int auto_offered(void) { return g_game.settings.debugMenu && debugmenu_autopilot(); }

static const float *rect(int i) {
    if (!auto_offered() && i == NB_CLEAR) return k_clear2;
    if (!auto_offered() && i == NB_DONE) return k_done2;
    return k_nb[i];
}

// Held button: fires on the first step, then after 18 steps every other step.
static int rep(int i) {
    const float *r = rect(i);
    if (!ui_touching(r[0], r[1], r[2], r[3])) { s_held[i] = 0; return 0; }
    s_held[i]++;
    return s_held[i] == 1 || (s_held[i] > 18 && (s_held[i] & 1) == 0);
}

static int tap(int i) { const float *r = rect(i); return ui_tap(r[0], r[1], r[2], r[3]); }

int mv_node_panel_hit(int x, int y) { (void)x; return g_node.editing && y >= 34; }

static double snap(double v) { return round(v * 100.0) / 100.0; }   // no 0.1-step float dust

void mv_node_panel_update(World *w) {
    MvNode *n = &g_node;
    double s;
    int changed = 0, i;
    if (!n->editing) return;
    if (!n->has) { n->editing = 0; return; }
    s = k_step[n->step & 3];
    if (tap(NB_AP)) changed |= mv_node_place(w, 0);
    if (tap(NB_PE)) changed |= mv_node_place(w, 1);
    for (i = 0; i < 4; i++) if (rep(NB_BACK2 + i)) changed |= mv_node_slide(w, k_slide[i]);
    if (tap(NB_STEP)) n->step = (n->step + 1) & 3;
    if (rep(NB_PRO)) { n->pro = snap(n->pro + s); changed = 1; }
    if (rep(NB_RETRO)) { n->pro = snap(n->pro - s); changed = 1; }
    if (rep(NB_RIN)) { n->rad = snap(n->rad - s); changed = 1; }
    if (rep(NB_ROUT)) { n->rad = snap(n->rad + s); changed = 1; }
    if (changed) {
        n->dirty = 1;
        if (flight_ap_node()) flight_ap_stop(1);   // it was flying the old burn
    }
    if (tap(NB_CLEAR)) {
        if (flight_ap_node()) flight_ap_stop(1);
        mv_node_clear("player");
        return;
    }
    if (auto_offered() && !flight_ap_node() && n->pr.dv > 0.05 && tap(NB_AUTO)) {
        n->execReq = 1;
        log_printf("node: auto burn t_in=%.0f dv=%.1f", n->t - w->time, n->pr.dv);
    }
    if (tap(NB_DONE)) n->editing = 0;
}

int mapview_node_request(double *t, Vec2d *dv) {
    MvNode *n = &g_node;
    if (!n->execReq || !n->has) { n->execReq = 0; return 0; }
    n->execReq = 0;
    *t = n->t;
    *dv = mnv_dv_vec(&n->base, n->t, n->pro, n->rad);
    return 1;
}

// ---------- drawing ----------

static void row(int i, const char *label, uint32_t lcol, uint32_t vcol, const char *val) {
    font_draw(10.0f, ROW_Y(i), 1.0f, lcol, 0, label);
    font_draw(150.0f, ROW_Y(i), 1.0f, vcol, FONT_RIGHT, val);
}

static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

static void button(int i, const char *label, int flags) {
    const float *r = rect(i);
    ui_button(r[0], r[1], r[2], r[3], -1, label ? label : k_lab[i], flags);
}

static void numbers(const World *w) {
    const MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    double R = g_bodies[n->body].radius, bt = isfinite(n->burnTime) ? n->burnTime : 0.0;
    char b[32], nm[16];
    ui_panel(4.0f, 34.0f, 152.0f, 104.0f);
    snprintf(nm, sizeof nm, "%s", g_bodies[n->body].name);
    upper(nm);
    row(0, "MANEUVER NODE", UI_ACCENT, UI_ACCENT, nm);
    if (n->frozen && w->time >= n->t - 0.5 * bt) snprintf(b, sizeof b, "BURN NOW");
    else mv_fmt_time(b, sizeof b, n->t - w->time);
    row(1, "NODE IN", UI_DIM, n->t - w->time < 60.0 ? UI_ACCENT : UI_TEXT, b);
    snprintf(b, sizeof b, "%.1f M/S", n->frozen ? n->left : p->dv);
    row(2, n->frozen ? "DV LEFT" : "DELTA-V", UI_DIM, UI_TEXT, b);
    snprintf(b, sizeof b, "%+.1f M/S", n->pro);
    row(3, "PROGRADE", UI_DIM, UI_TEXT, b);
    snprintf(b, sizeof b, "%+.1f M/S", n->rad);
    row(4, "RADIAL OUT", UI_DIM, UI_TEXT, b);
    if (!(p->dv > 0.05)) snprintf(b, sizeof b, "---");
    else if (isfinite(n->burnTime)) mv_fmt_time(b, sizeof b, n->burnTime);
    else snprintf(b, sizeof b, "NO FUEL");
    row(5, "BURN TIME", UI_DIM, isfinite(n->burnTime) ? UI_TEXT : UI_BAD, b);
    if (!p->ok) return;
    if (isfinite(p->after.ra) && p->after.ra <= g_bodies[n->body].soi) mv_fmt_dist(b, sizeof b, p->after.ra - R);
    else snprintf(b, sizeof b, "ESCAPE");
    row(6, "NEW AP", UI_DIM, UI_TEXT, b);
    mv_fmt_dist(b, sizeof b, p->after.rp - R);
    row(7, "NEW PE", UI_DIM, p->after.rp < R ? UI_BAD : UI_TEXT, b);
    if (p->enc) {
        char d[16];
        snprintf(nm, sizeof nm, "%.7s", g_bodies[p->child].name);   // fits beside the label
        upper(nm);
        mv_fmt_dist(d, sizeof d, p->peAlt);
        snprintf(b, sizeof b, "%s %s", nm, d);
        row(8, "ENCOUNTER", UI_DIM, p->peAlt < 0.0 ? UI_BAD : RGB(225, 150, 255), b);
    } else if (p->exits) {
        mv_fmt_time(b, sizeof b, p->tEnd - w->time);
        row(8, "LEAVES SOI IN", UI_DIM, RGB(225, 150, 255), b);
    } else if (p->impact) {
        mv_fmt_time(b, sizeof b, p->tEnd - w->time);
        row(8, "IMPACT IN", UI_DIM, UI_BAD, b);
    } else row(8, "ENCOUNTER", UI_DIM, UI_DIM, "NONE");
}

void mv_node_draw_bottom(const World *w) {
    const MvNode *n = &g_node;
    const Orbit *o = &n->base;
    char b[32];
    int bound = isfinite(o->period) && o->ra <= g_bodies[o->body].soi, on = flight_ap_node();
    if (!n->has) return;
    numbers(w);
    ui_panel(158.0f, 34.0f, 160.0f, 104.0f);
    font_draw(166.0f, 38.0f, 1.0f, UI_DIM, 0, "MOVE NODE");
    font_draw(312.0f, 38.0f, 1.0f, UI_DIM, FONT_RIGHT, bound ? "ALONG ORBIT" : "TO SOI EDGE");
    button(NB_AP, NULL, bound ? 0 : UI_DISABLED);
    button(NB_PE, NULL, orbit_next_periapsis(o, w->time) >= 0.0 ? 0 : UI_DISABLED);
    button(NB_BACK2, NULL, 0);
    button(NB_BACK, NULL, 0);
    button(NB_ON, NULL, 0);
    button(NB_ON2, NULL, 0);
    snprintf(b, sizeof b, "BURN STEP %g M/S", k_step[n->step & 3]);
    button(NB_STEP, b, 0);
    button(NB_PRO, NULL, 0);
    button(NB_RETRO, NULL, 0);
    button(NB_RIN, NULL, 0);
    button(NB_ROUT, NULL, 0);
    button(NB_CLEAR, NULL, 0);
    if (auto_offered())
        button(NB_AUTO, on ? "AUTOPILOT ON" : "AUTO BURN", on ? UI_ON : n->pr.dv > 0.05 ? 0 : UI_DISABLED);
    button(NB_DONE, NULL, 0);
    font_draw(160.0f, 226.0f, 1.0f, UI_DIM, FONT_CENTER, "HOLD A BUTTON TO REPEAT   SELECT: CLOSE MAP");
}
