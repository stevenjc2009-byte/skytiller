// mapview_popup.c - tap on the active craft's orbit line (or on its path at an encounter): a
// small pop-up beside that point with ADD NODE and TIME WARP HERE. TIME WARP HERE steps the
// warp down as the point gets near and stops there (mvg_warp_level).
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "mapview_pick.h"
#include "flight.h"
#include "netplay.h"
#include "flight_ap.h"
#include "flight_fmt.h"
#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define PW 108.0f
#define PH 64.0f
#define WARP_GIVE_UP 30      // steps a refused warp is tried again

enum { SEG_ORBIT = -2, SEG_INNER = -1 };   // the craft's own orbit / its path inside the next SOI

static struct {
    int open, uid;
    int seg, part;            // SEG_ORBIT, SEG_INNER, or on the path after node seg (mv_plan_seg part)
    int body;                 // the body that path goes round
    int why;                  // MVG_OK, or why the craft does not get there
    double t;
} s_pop;

static struct { int on, refused, uid; double t; } s_warp;

static const char *const k_why[] = { "", "ALREADY PASSED", "AFTER THE IMPACT", "AFTER ENCOUNTER", "OUT OF REACH" };   // 108 px box: 18 letters at most

void mv_popup_close(void) { s_pop.open = 0; mv_ship_close(); }
int mv_popup_open(void) { return s_pop.open || mv_ship_open(); }

// The orbit the pop-up sits on and the world position it is drawn round. 0 = gone.
static int pop_orbit(const World *w, Orbit *o, Vec2d *centre, const Encounter **enc) {
    MvSeg g;
    *enc = NULL;
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != s_pop.uid || !mv_orbit_of(w, w->active, o)) return 0;
    *centre = body_pos(o->body, w->time);
    if (s_pop.seg >= 0) {
        if (!mv_plan_seg(w, s_pop.seg, s_pop.part, &g)) return 0;
        *centre = g.centre;
        *o = *g.o;
    } else if (s_pop.seg == SEG_INNER) {
        *enc = mv_encounter(w, w->active, o);
        if (!*enc || !(*enc)->inOk) return 0;
        *centre = v2d_add(*centre, (*enc)->childRel);
        *o = (*enc)->in;
    }
    return o->body == s_pop.body;
}

static int pop_box(const World *w, const MvFrame *f, Vec2f *box, Vec2f *pt) {
    Orbit o;
    Vec2d c, r, v;
    const Encounter *e;
    if (!s_pop.open || !pop_orbit(w, &o, &c, &e)) return 0;
    orbit_state_at(&o, s_pop.t, &r, &v);
    *pt = camera_to_screen(&f->cam, v2d_add(c, r));
    *box = mvg_popup_at(pt->x, pt->y, PW, PH, MV_W, MV_BAR_Y - 3.0f);
    return 1;
}

static const World *s_w;      // world of the last update (hit tests)

int mv_popup_hit(int x, int y) {
    MvFrame f;
    Vec2f b, p;
    if (mv_ship_hit(s_w, x, y)) return 1;
    if (!s_pop.open || !s_w) return 0;
    mv_frame(&f, s_w);
    return pop_box(s_w, &f, &b, &p) && (float)x >= b.x && (float)x < b.x + PW && (float)y >= b.y && (float)y < b.y + PH;
}

int mv_popup_tap_map(World *w, int x, int y) {
    MvFrame f;
    MvWin win;
    Orbit o;
    const Encounter *e;
    const MvPath *p;
    MvSeg g;
    double slack, chi, chiIn = 0.0, chiP = 0.0, d = INFINITY, dIn = INFINITY, dP = INFINITY;
    double dist[3];
    int seg = 0, part = 0, k, pick;
    s_w = w;
    if (mv_ship_tap(w, x, y)) return 1;
    if (!mv_craft_ok(w, w->active) || !mv_orbit_of(w, w->active, &o)) return 0;
    mv_frame(&f, w);
    e = mv_encounter(w, w->active, &o);
    p = mv_orbit_path(w->active, w->crafts[w->active].uid, &o, &slack);
    {   // an orbit too small to be drawn (mapview_draw.c) cannot be tapped either
        double soi = g_bodies[o.body].soi;
        if ((isfinite(o.ra) ? o.ra : soi < 1e299 ? soi : 2.0e11) * (double)f.sc < 2.5) p = NULL;
    }
    if (p) {
        mv_win(&f, f.body[o.body], &win);
        d = mvg_nearest(p, &o, &win, (double)x, (double)y, g_bodies[o.body].radius, &chi);
    }
    if (e && e->inOk && e->path.n > 1) {
        mv_win(&f, v2d_add(f.body[o.body], e->childRel), &win);
        dIn = mvg_nearest(&e->path, &e->in, &win, (double)x, (double)y, g_bodies[e->child].radius, &chiIn);
    }
    for (k = 0; k < g_plan.count * 3; k++) {   // the planned paths
        double c, q;
        if (!mv_plan_seg(w, k / 3, k % 3, &g)) continue;
        mv_win(&f, g.centre, &win);
        q = mvg_nearest(g.p, g.o, &win, (double)x, (double)y, g_bodies[g.o->body].radius, &c);
        if (q < dP) { dP = q; chiP = c; seg = k / 3; part = k % 3; }
    }
    dist[0] = d;    // the orbit, then the path inside the next SOI, then the planned paths
    dist[1] = dIn;
    dist[2] = dP;
    pick = mvp_pick(dist, 3, MVP_REACH);
    if (pick < 0) return 0;
    s_pop.open = 1;
    s_pop.uid = w->crafts[w->active].uid;
    if (pick == 2) {
        mv_plan_seg(w, seg, part, &g);
        s_pop.seg = seg;
        s_pop.part = part;
        s_pop.body = g.o->body;
        if (part == 1) s_pop.t = g.t0 + orbit__tau_from_chi(g.o, chiP) - orbit__tau_from_chi(g.o, g.p->c0);
        else s_pop.t = mvg_time_at(g.o, chiP, g.t0);
        s_pop.why = part == 1 ? MVG_OK : mvg_reach(g.o, g.t0, s_pop.t, g_bodies[s_pop.body].soi,
                                                   g_bodies[s_pop.body].radius, g.tEnd);
    } else if (pick == 1) {
        s_pop.seg = SEG_INNER;
        s_pop.body = e->child;
        s_pop.t = e->tEnter + orbit__tau_from_chi(&e->in, chiIn) - orbit__tau_from_chi(&e->in, e->path.c0);
        s_pop.why = MVG_OK;
    } else {
        s_pop.seg = SEG_ORBIT;
        s_pop.body = o.body;
        s_pop.t = mvg_time_at(&o, chi, w->time);
        s_pop.why = mvg_reach(&o, w->time, s_pop.t, g_bodies[o.body].soi, g_bodies[o.body].radius,
                              e ? e->tEnter : (double)INFINITY);
    }
    log_printf("map: pop-up t_in=%.1f seg=%d part=%d why=%d d=%.1f", s_pop.t - w->time, s_pop.seg, s_pop.part, s_pop.why, fmin(d, fmin(dIn, dP)));
    return 1;
}

// Where in the plan a node here would go; *move: it is already there and moves.
// NULL = fine, else why not.
static const char *place(int *idx, int *move) {
    static char b[24];
    const MvNode *n = &g_plan.n[0];
    *idx = s_pop.seg >= 0 ? s_pop.seg + 1 : 0;
    if (s_pop.seg == SEG_INNER && g_plan.count > 0 && !n->via) {
        if (n->pr.dv > 0.05) {   // that burn turns off this path
            mv_plan_name(b, (int)sizeof b, 0);
            snprintf(b + strlen(b), sizeof b - strlen(b), " IS FIRST");
            return b;
        }
        *idx = 1;
    }
    n = &g_plan.n[*idx < MNV_PLAN_MAX ? *idx : MNV_PLAN_MAX - 1];
    *move = *idx < g_plan.count && n->body == s_pop.body && n->uid == s_pop.uid;
    if (!*move && g_plan.count >= MNV_PLAN_MAX) return "4 NODES MAX";
    return NULL;
}

static void node_here(World *w) {
    Orbit o;
    Vec2d c;
    const Encounter *e;
    int idx, move, ok;
    if (place(&idx, &move) || !mv_node_can(w) || !pop_orbit(w, &o, &c, &e)) return;
    if (idx == 0) ok = (move || g_plan.count == 0 || mv_plan_open_front()) && mv_node_add(w, &o, e, s_pop.t);
    else if (move) {
        mv_plan_select(idx);
        mv_node_set_t(w, s_pop.t);
        ok = 1;
    } else ok = mv_plan_add(w, idx, s_pop.body, s_pop.t);
    if (!ok) return;
    if (!move) mv_node_changed();
    mv_nav_close();
}

// ---------- TIME WARP HERE ----------

int mv_warp_active(void) { return s_warp.on; }
double mv_warp_time(void) { return s_warp.on ? s_warp.t : 1e300; }

void mv_warp_stop(World *w, const char *msg) {
    if (!s_warp.on) return;
    s_warp.on = 0;
    netplay_set_warp(w, 0);
    if (msg) flight_msg(msg, UI_ACCENT);
    log_printf("map: warp here stop left=%.2f", s_warp.t - w->time);
}

static void warp_start(World *w, double t) {
    int want = mvg_warp_level(t - w->time, world_warp_levels, world_warp_count);
    if (flight_ap_running()) { flight_msg("CAN'T WARP: AUTOPILOT IS FLYING", UI_BAD); return; }
    if (want > 0 && world_clamp_warp(w, want) == 0) {
        const char *s = flight_warp_refusal(w, want);
        flight_msg(s ? s : "CAN'T WARP", UI_BAD);
        return;
    }
    s_warp.on = 1;
    s_warp.refused = 0;
    s_warp.uid = w->crafts[w->active].uid;
    s_warp.t = t;
    log_printf("map: warp here left=%.1f", t - w->time);
}

void mv_warp_step(World *w) {
    int want, got;
    if (!s_warp.on) return;
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != s_warp.uid || flight_ap_running()) {
        mv_warp_stop(w, NULL);
        return;
    }
    if (w->time >= s_warp.t) { mv_warp_stop(w, "WARP DONE"); return; }
    want = mvg_warp_level(s_warp.t - w->time, world_warp_levels, world_warp_count);
    got = world_clamp_warp(w, want);
    if (!g_game.online || got != netplay_warp_base(w)) netplay_set_warp(w, got);
    s_warp.refused = want > 0 && got == 0 ? s_warp.refused + 1 : 0;
    if (s_warp.refused > WARP_GIVE_UP) {   // air, a burn, the ground...
        const char *s = flight_warp_refusal(w, want);
        mv_warp_stop(w, s ? s : "WARP STOPPED");
    }
}

// ---------- pop-up ----------

void mv_popup_update(World *w, int own) {
    MvFrame f;
    Vec2f b, p;
    s_w = w;
    mv_ship_update(w, own);
    if (!s_pop.open) return;
    mv_frame(&f, w);
    if (!pop_box(w, &f, &b, &p) || (s_pop.why == MVG_OK && w->time >= s_pop.t) ||
        !mv_on_screen(p, 60.0f)) { s_pop.open = 0; return; }
    if (!own || s_pop.why != MVG_OK) return;
    if (mv_node_can(w) && ui_tap(b.x + 4.0f, b.y + 14.0f, PW - 8.0f, 22.0f)) {
        node_here(w);
        s_pop.open = 0;
    } else if (s_pop.seg < 0 && ui_tap(b.x + 4.0f, b.y + 38.0f, PW - 8.0f, 22.0f)) {
        warp_start(w, s_pop.t);
        s_pop.open = 0;
    }
}

void mv_popup_draw(const MvFrame *f) {
    Vec2f b, p;
    char s[40], t[24], nm[16];
    const char *no;
    int ok = s_pop.why == MVG_OK, idx, move = 0;
    mv_ship_draw(f);
    if (!pop_box(f->w, f, &b, &p)) return;
    mv_ring((double)p.x, (double)p.y, 5.0, UI_ACCENT);
    draw_circle(p.x, p.y, 2.0f, UI_ACCENT);
    draw_panel(b.x, b.y, PW, PH, RGBA(18, 22, 30, 245), UI_ACCENT);
    if (ok) {
        mv_fmt_time(t, sizeof t, s_pop.t - f->w->time);
        snprintf(s, sizeof s, "IN %s", t);
    } else snprintf(s, sizeof s, "%s", k_why[s_pop.why]);
    font_draw(b.x + PW * 0.5f, b.y + 4.0f, 1.0f, ok ? UI_TEXT : UI_BAD, FONT_CENTER, s);
    no = place(&idx, &move);
    if (no) snprintf(s, sizeof s, "%s", no);
    else if (move && g_plan.count + g_plan.done > 1) {
        mv_plan_name(nm, (int)sizeof nm, idx);
        snprintf(s, sizeof s, "MOVE %s", nm);
    } else snprintf(s, sizeof s, "%s", move ? "MOVE NODE HERE" : "ADD NODE");
    ui_button(b.x + 4.0f, b.y + 14.0f, PW - 8.0f, 22.0f, -1, s, ok && !no && mv_node_can(f->w) ? 0 : UI_DISABLED);
    ui_button(b.x + 4.0f, b.y + 38.0f, PW - 8.0f, 22.0f, -1, "TIME WARP HERE", ok && s_pop.seg < 0 ? 0 : UI_DISABLED);
}
