// mapview_node.c - the player's maneuver node on the map (the first one of the plan; the ones
// after it are in mapview_plan.c): one burn at a chosen point of the
// active craft's orbit, or of its path at the encounter ahead (sim/maneuver.h). Put there by
// tapping the line (mapview_popup.c), changed with its handles (mapview_gizmo.c). The orbit
// after the burn, an encounter, leaving the SOI or an impact are predicted when the node or
// the orbit under it changes, and drawn from cached samples. The node keeps its orbit fixed
// from just before the burn: delta-v still to burn = node burn - velocity already gained.
#include <math.h>
#include <string.h>
#include "mapview_int.h"
#include "debugmenu.h"
#include "flight.h"
#include "flight_ap.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../sim/transfer.h"
#include "../ui/ui.h"

#define NODE_CALC_STEPS 6     // prediction redone at most every this many steps
#define VIA_GRACE 300.0       // s round an SOI entry during which the encounter may be missing

static int s_steps;

void mv_node_clear(const char *why) {
    if (g_node.has) log_printf("node: cleared (%s)", why);
    memset(&g_plan, 0, sizeof g_plan);
}

static void lost(const char *why) {
    mv_node_clear(why);
    flight_msg("NODE LOST", UI_BAD);
}

int mv_node_can(const World *w) {
    Orbit o;
    return mv_craft_ok(w, w->active) && w->crafts[w->active].kind == CRAFT_ROCKET &&
           mv_orbit_of(w, w->active, &o);
}

// From 1 s ahead to 20 periods, before an encounter, SOI exit or impact.
void mv_node_range(const World *w, double *lo, double *hi) {
    const MvNode *n = &g_node;
    const Orbit *o = &n->base;
    double from = n->via ? n->tIn : w->time;
    const MvNode *next = g_plan.sel + 1 < g_plan.count ? n + 1 : NULL;
    if (g_plan.sel > 0) {
        *lo = n->seat.lo > w->time + 1.0 ? n->seat.lo : w->time + 1.0;
        *hi = n->seat.hi;
    } else {
        *lo = (n->via && w->time > from ? w->time : from) + 1.0;
        *hi = mnv_orbit_end(o, from);
    }
    if (next && !next->bad && next->body == n->body && next->t - 1.0 < *hi) *hi = next->t - 1.0;
    if (g_plan.sel == 0 && !n->via && !n->frozen && mv_craft_ok(w, w->active)) {
        Orbit c;
        const Encounter *e = mv_orbit_of(w, w->active, &c) ? mv_encounter(w, w->active, &c) : NULL;
        if (e && e->tEnter - 1.0 < *hi) *hi = e->tEnter - 1.0;
    }
    if (*hi < *lo) *hi = *lo;
}

void mv_node_set_t(const World *w, double t) {
    double lo, hi;
    mv_node_range(w, &lo, &hi);
    t = t < lo ? lo : t > hi ? hi : t;
    if (t == g_node.t) return;
    g_node.t = t;
    mv_node_changed();
}

double mv_node_turn(const World *w, int dir) {
    double lo, hi, t = g_node.t + (double)dir * g_node.base.period;
    mv_node_range(w, &lo, &hi);
    return t < lo || t > hi ? g_node.t : t;   // no such turn: it stays where it is
}

void mv_node_changed(void) {
    g_node.dirty = 1;
    if (flight_ap_node()) flight_ap_stop(1);   // it was flying the old burn
}

int mv_node_add(const World *w, const Orbit *o, const Encounter *enc, double t) {
    MvNode *n = &g_plan.n[0];
    const Craft *c;
    if (!mv_node_can(w)) return 0;
    if (g_plan.count == 0) g_plan.count = 1;
    g_node.editing = 0;
    g_plan.sel = 0;
    c = &w->crafts[w->active];
    if (!n->has || n->uid != c->uid || n->body != o->body) {
        n->pro = n->rad = 0.0;
        n->burnTime = 0.0;
        memset(&n->pr, 0, sizeof n->pr);
        n->path.n = n->inner.n = n->outer.n = 0;
    }
    n->has = 1;
    n->serial = w->serial;
    n->uid = c->uid;
    n->body = o->body;
    n->base = *o;
    n->via = enc != NULL;
    n->from = c->soi;
    if (enc) {
        n->at = enc->childRel;
        n->tIn = enc->tEnter;
    }
    n->frozen = n->orphan = n->bad = 0;
    n->tWhen = w->time;
    n->lastCalc = -1000;
    n->t = -1.0;
    mv_node_set_t(w, t);
    n->editing = 1;
    log_printf("node: new t_in=%.0f body=%s via=%d", n->t - w->time, g_bodies[n->body].name, n->via);
    return 1;
}

void mv_node_open(const World *w) {
    MvNode *n = &g_plan.n[0];
    int k;
    g_node.editing = 0;
    g_plan.execReq = 0;
    if (!n->has) return;
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid || w->serial != n->serial || w->time < n->tWhen - 1.0)
        mv_node_clear("another craft or world");
    else for (k = 0; k < g_plan.count; k++) g_plan.n[k].dirty = 1;
}

Vec2d mv_node_centre(const World *w, const MvNode *n) {
    return n->via ? v2d_add(body_pos(n->from, w->time), n->at) : body_pos(n->body, w->time);
}

Vec2d mv_node_pos(const World *w) {
    Vec2d r, v;
    orbit_state_at(&g_node.base, g_node.t, &r, &v);
    return v2d_add(mv_node_centre(w, &g_node), r);
}

void mv_node_predict(const World *w, MvNode *n) {
    const MnvPredict *p = &n->pr;
    double soi = g_bodies[n->body].soi, t1;
    n->dirty = 0;
    n->path.n = n->inner.n = n->outer.n = 0;
    if (!mnv_predict(&n->base, n->t, n->pro, n->rad, &n->pr)) return;
    n->burnTime = n->pr.dv > 0.05 ? transfer_burn_time(&w->crafts[w->active], n->pr.dv) : 0.0;
    // a closed orbit with nothing on the way: one whole revolution (not t + period - t)
    t1 = p->enc || p->exits || p->impact ? p->tEnd : (double)INFINITY;
    mvg_path_time(&n->path, &p->after, n->t, t1, soi < 1e299 ? soi : 2.0e11, n->pathP, MV_NODE_N);
    if (p->enc && p->innerOk) {
        double R = g_bodies[p->child].radius, ti = INFINITY;
        if (p->peAlt < 0.0) {
            ti = orbit_time_to_radius(&p->inner, p->tEnd, R, 0);
            if (ti < 0.0) ti = INFINITY;
        }
        mvg_path_time(&n->inner, &p->inner, p->tEnd, ti, g_bodies[p->child].soi, n->innerP, MV_INNER_N);
    } else if (p->exits && p->outerOk) {
        double ps = g_bodies[p->outer.body].soi;
        mvg_path_time(&n->outer, &p->outer, p->tEnd, INFINITY, ps < 1e299 ? ps : 2.0e11, n->outerP, MV_NODE_OUT_N);
    }
}

// The orbit under the node moved (thrust before the window, drag): the node follows it.
int mv_node_moved(const Orbit *a, const Orbit *b, double t) {
    Vec2d ra, va, rb, vb;
    orbit_state_at(a, t, &ra, &va);
    orbit_state_at(b, t, &rb, &vb);
    return v2d_len(v2d_sub(ra, rb)) > 1e-4 * v2d_len(ra) || v2d_len(v2d_sub(va, vb)) > 1e-4 * v2d_len(va);
}

// Node on the encounter path, still in the SOI before it. 0 = cleared.
static int update_via(const World *w) {
    MvNode *n = &g_plan.n[0];
    Orbit o;
    const Encounter *e = mv_orbit_of(w, w->active, &o) ? mv_encounter(w, w->active, &o) : NULL;
    if (e && e->child == n->body && e->inOk) {
        n->at = e->childRel;
        n->tIn = e->tEnter;
        if (mv_node_moved(&e->in, &n->base, n->t)) { n->base = e->in; n->dirty = 1; }
    } else if (w->time < n->tIn - 30.0 || w->time > n->tIn + VIA_GRACE) {
        lost("encounter gone");
        return 0;
    }
    n->frozen = 0;
    n->left = n->pr.dv;
    return 1;
}

// The first node was behind another one and its body's SOI is still ahead: it waits (bad)
// until the craft's path goes there.
static void update_orphan(const World *w) {
    static Orbit key;
    static MnvPredict p;
    static int at;
    MvNode *n = &g_plan.n[0];
    const Craft *c = &w->crafts[w->active];
    const Encounter *e;
    Orbit o;
    int was = n->bad;
    n->frozen = 0;
    n->left = n->pr.dv;
    n->via = 1;
    n->bad = 1;
    n->from = c->soi;
    if (mv_orbit_of(w, w->active, &o)) {
        e = mv_encounter(w, w->active, &o);
        if (e && e->child == n->body && e->inOk) n->bad = !update_via(w);
        else if (g_bodies[c->soi].parent == n->body && c->soi != BODY_SUN) {
            if (key.body != o.body || (s_steps - at >= NODE_CALC_STEPS && mv_node_moved(&o, &key, w->time))) {
                mnv_predict(&o, w->time + 1.0, 0.0, 0.0, &p);
                key = o;
                at = s_steps;
            }
            if (p.ok && p.exits && p.outerOk && p.outer.body == n->body) {
                n->bad = 0;
                n->from = n->body;
                n->at = v2d(0.0, 0.0);
                n->tIn = p.tEnd;
                if (mv_node_moved(&p.outer, &n->base, n->t)) { n->base = p.outer; n->dirty = 1; }
            }
        }
    }
    if (n->bad != was) {
        n->dirty = 1;
        if (n->bad && g_plan.sel == 0) n->editing = 0;
        g_plan.n[1].reseat = g_plan.count > 1;
    }
}

void mv_node_update(World *w) {
    MvNode *n = &g_plan.n[0];
    const Craft *c;
    Orbit o;
    double now = w->time, bt, win0, win1;
    s_steps++;
    if (g_plan.count == 0) return;
    if (w->serial != n->serial || !mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid) { mv_node_clear("craft changed"); return; }
    c = &w->crafts[w->active];
    if (now < n->tWhen - 1.0) { mv_node_clear("time went back"); return; }
    n->tWhen = now;
    if (c->soi == n->body) n->via = n->bad = 0;
    else if (now > n->t && (g_plan.count > 1 || n->orphan)) { mv_plan_next("passed"); return; }
    else if (n->orphan) { update_orphan(w); mv_plan_update(w); return; }
    else if (!n->via || c->soi != n->from) { lost("left the SOI"); return; }
    if (n->via) {
        if (!update_via(w)) return;
    } else {
        bt = isfinite(n->burnTime) ? n->burnTime : 0.0;
        win0 = n->t - 0.5 * bt - 30.0;       // burn window: the orbit under the node is fixed
        win1 = n->t + 1.5 * bt + 120.0;
        if (now > win1) { mv_plan_next("passed"); return; }
        if (n->refit && now >= win0 && n->pr.ok) {   // was a later node: its base is still the planned orbit
            n->refit = 0;
            if (mv_orbit_of(w, w->active, &o) && mv_node_moved(&o, &n->base, n->t)) {
                n->base = o;
                n->dirty = 1;
                n->frozen = 0;
                n->left = n->pr.dv;
                mv_plan_update(w);
                return;
            }
        }
        if (now >= win0 && n->pr.ok) {
            Vec2d vNow = v2d_sub(c->vel, body_vel(c->soi, now));
            Vec2d left = mnv_left(&n->base, n->pr.dvVec, now, vNow);
            n->frozen = 1;
            n->left = n->pr.dv > 0.0 ? v2d_dot(left, n->pr.dvVec) / n->pr.dv : 0.0;
            if (n->pr.dv > 0.5 && n->left < 0.5) { mv_plan_next("burn done"); return; }
        } else {
            n->frozen = 0;
            if (!mv_orbit_of(w, w->active, &o)) { mv_node_clear("no orbit"); return; }
            if (mv_node_moved(&o, &n->base, n->t)) { n->base = o; n->dirty = 1; }
            n->left = n->pr.dv;
        }
    }
    mv_plan_update(w);
}

// ---------- AUTO BURN ----------

int mv_node_auto_shown(void) { return g_node.has && g_game.settings.debugMenu && debugmenu_autopilot(); }

int mv_node_auto_ok(const World *w) {
    int k, n = 0;
    (void)w;
    for (k = 0; k < g_plan.count && !g_plan.n[k].bad; k++) n += g_plan.n[k].pr.dv > 0.05;
    return mv_node_auto_shown() && !flight_ap_node() && n > 0;
}

void mv_node_auto_tap(const World *w) {
    if (!mv_node_auto_ok(w)) return;
    g_plan.execReq = 1;
    log_printf("node: auto burn t_in=%.0f dv=%.1f", g_plan.n[0].t - w->time, g_plan.n[0].pr.dv);
}

int mapview_node_request(MnvBurn *out) {
    int k = 0;
    if (!g_plan.execReq) return 0;
    g_plan.execReq = 0;
    for (; k < g_plan.count && !g_plan.n[k].bad; k++) {
        const MvNode *n = &g_plan.n[k];
        out[k].body = n->body;
        out[k].t = n->t;
        out[k].pro = n->pro;
        out[k].rad = n->rad;
        out[k].no = mv_node_no(g_plan.count, g_plan.done, k);
    }
    return k;
}

// ---------- drawing ----------

static void draw_one(const MvFrame *f, const MvNode *n, uint32_t col, int marks) {
    const MnvPredict *p = &n->pr;
    Vec2d c;
    if (n->bad || !p->ok || !(p->dv > 0.05) || n->path.n < 2) return;
    c = mv_node_centre(f->w, n);
    mv_conic(f, c, &n->path, &p->after, 0.0, g_bodies[n->body].radius, 1, col);
    if (marks) {
        mv_apsis(f, c, &p->after, 0, col, "NEW ");
        mv_apsis(f, c, &p->after, 1, col, "NEW ");
    }
    if (p->enc) {
        Vec2d cc = v2d_add(c, p->childRel);
        mv_ghost(f, cc, p->child, col);
        mv_inner(f, cc, &n->inner, p->peAlt < 0.0, col, 1);
    } else if (p->exits && n->outer.n > 1) {
        mv_conic(f, f->body[p->outer.body], &n->outer, &n->outer.o, 0.0, 0.0, 1, RGBA(225, 150, 255, 150));
    } else if (p->impact) mv_cross(camera_to_screen(&f->cam, v2d_add(c, n->path.p[n->path.n - 1])), UI_BAD);
}

// Every planned burn's path; the numbers of the selected one and the end of the plan.
void mv_node_draw(const MvFrame *f) {
    int k;
    if (g_plan.count == 0) return;
    draw_one(f, &g_node, mv_plan_col(g_plan.sel), 1);
    for (k = 0; k < g_plan.count; k++)
        if (k != g_plan.sel) draw_one(f, &g_plan.n[k], mv_plan_col(k), k == g_plan.count - 1);
}
