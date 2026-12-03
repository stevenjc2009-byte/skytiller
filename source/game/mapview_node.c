// mapview_node.c - the player's maneuver node on the map: one burn at a chosen point of the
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

MvNode g_node;
static int s_steps;

void mv_node_clear(const char *why) {
    if (g_node.has) log_printf("node: cleared (%s)", why);
    g_node.has = 0;
    g_node.editing = 0;
    g_node.execReq = 0;
    g_node.path.n = g_node.inner.n = g_node.outer.n = 0;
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
    double from = n->via ? n->tIn : w->time, soi = g_bodies[o->body].soi, R = g_bodies[o->body].radius, x;
    *lo = (n->via && w->time > from ? w->time : from) + 1.0;
    *hi = isfinite(o->period) ? from + 20.0 * o->period : from + 1.0e9;
    if (o->body != BODY_SUN && soi < 1e299 && (!isfinite(o->ra) || o->ra > soi)) {
        x = orbit_time_to_radius(o, *lo, soi, 1);
        if (x >= 0.0 && x - 1.0 < *hi) *hi = x - 1.0;
    }
    if (o->rp < R) {
        x = orbit_time_to_radius(o, from, R, 0);
        if (x >= 0.0 && x - 1.0 < *hi) *hi = x - 1.0;
    }
    if (!n->via && !n->frozen && mv_craft_ok(w, w->active)) {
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
    MvNode *n = &g_node;
    const Craft *c;
    if (!mv_node_can(w)) return 0;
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
    n->frozen = 0;
    n->tWhen = w->time;
    n->lastCalc = -1000;
    n->t = -1.0;
    mv_node_set_t(w, t);
    n->editing = 1;
    log_printf("node: new t_in=%.0f body=%s via=%d", n->t - w->time, g_bodies[n->body].name, n->via);
    return 1;
}

void mv_node_open(const World *w) {
    MvNode *n = &g_node;
    n->editing = 0;
    n->execReq = 0;
    if (!n->has) return;
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid || w->serial != n->serial || w->time < n->tWhen - 1.0)
        mv_node_clear("another craft or world");
    else n->dirty = 1;
}

Vec2d mv_node_centre(const World *w) {
    const MvNode *n = &g_node;
    return n->via ? v2d_add(body_pos(n->from, w->time), n->at) : body_pos(n->body, w->time);
}

Vec2d mv_node_pos(const World *w) {
    Vec2d r, v;
    orbit_state_at(&g_node.base, g_node.t, &r, &v);
    return v2d_add(mv_node_centre(w), r);
}

static void predict(const World *w) {
    MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    double soi = g_bodies[n->body].soi, t1;
    n->dirty = 0;
    n->lastCalc = s_steps;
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
static int moved(const Orbit *a, const Orbit *b, double t) {
    Vec2d ra, va, rb, vb;
    orbit_state_at(a, t, &ra, &va);
    orbit_state_at(b, t, &rb, &vb);
    return v2d_len(v2d_sub(ra, rb)) > 1e-4 * v2d_len(ra) || v2d_len(v2d_sub(va, vb)) > 1e-4 * v2d_len(va);
}

// Node on the encounter path, still in the SOI before it. 0 = cleared.
static int update_via(const World *w) {
    MvNode *n = &g_node;
    Orbit o;
    const Encounter *e = mv_orbit_of(w, w->active, &o) ? mv_encounter(w, w->active, &o) : NULL;
    if (e && e->child == n->body && e->inOk) {
        n->at = e->childRel;
        n->tIn = e->tEnter;
        if (moved(&e->in, &n->base, n->t)) { n->base = e->in; n->dirty = 1; }
    } else if (w->time < n->tIn - 30.0 || w->time > n->tIn + VIA_GRACE) {
        lost("encounter gone");
        return 0;
    }
    n->frozen = 0;
    n->left = n->pr.dv;
    return 1;
}

void mv_node_update(World *w) {
    MvNode *n = &g_node;
    const Craft *c;
    Orbit o;
    double now = w->time, bt, win0, win1;
    s_steps++;
    if (!n->has) { n->editing = 0; return; }
    if (w->serial != n->serial || !mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid) { mv_node_clear("craft changed"); return; }
    c = &w->crafts[w->active];
    if (now < n->tWhen - 1.0) { mv_node_clear("time went back"); return; }
    n->tWhen = now;
    if (c->soi == n->body) n->via = 0;
    else if (!n->via || c->soi != n->from) { lost("left the SOI"); return; }
    if (n->via) {
        if (!update_via(w)) return;
    } else {
        bt = isfinite(n->burnTime) ? n->burnTime : 0.0;
        win0 = n->t - 0.5 * bt - 30.0;       // burn window: the orbit under the node is fixed
        win1 = n->t + 1.5 * bt + 120.0;
        if (now > win1) { mv_node_clear("passed"); return; }
        if (now >= win0 && n->pr.ok) {
            Vec2d vNow = v2d_sub(c->vel, body_vel(c->soi, now));
            Vec2d left = mnv_left(&n->base, n->pr.dvVec, now, vNow);
            n->frozen = 1;
            n->left = n->pr.dv > 0.0 ? v2d_dot(left, n->pr.dvVec) / n->pr.dv : 0.0;
            if (n->pr.dv > 0.5 && n->left < 0.5) { mv_node_clear("burn done"); return; }
        } else {
            n->frozen = 0;
            if (!mv_orbit_of(w, w->active, &o)) { mv_node_clear("no orbit"); return; }
            if (moved(&o, &n->base, n->t)) { n->base = o; n->dirty = 1; }
            n->left = n->pr.dv;
        }
    }
    if (n->dirty && s_steps - n->lastCalc >= NODE_CALC_STEPS) predict(w);
}

// ---------- AUTO BURN ----------

int mv_node_auto_shown(void) { return g_node.has && g_game.settings.debugMenu && debugmenu_autopilot(); }

int mv_node_auto_ok(const World *w) {
    (void)w;
    return mv_node_auto_shown() && !flight_ap_node() && g_node.pr.dv > 0.05 && !g_node.via;
}

void mv_node_auto_tap(const World *w) {
    if (!mv_node_auto_ok(w)) return;
    g_node.execReq = 1;
    log_printf("node: auto burn t_in=%.0f dv=%.1f", g_node.t - w->time, g_node.pr.dv);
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

void mv_node_draw(const MvFrame *f) {
    const MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    Vec2d c;
    if (!n->has || !p->ok || !(p->dv > 0.05) || n->path.n < 2) return;
    c = mv_node_centre(f->w);
    mv_conic(f, c, &n->path, &p->after, 0.0, g_bodies[n->body].radius, 1, COL_NODE);
    mv_apsis(f, c, &p->after, 0, COL_NODE, "NEW ");
    mv_apsis(f, c, &p->after, 1, COL_NODE, "NEW ");
    if (p->enc) {
        Vec2d cc = v2d_add(c, p->childRel);
        mv_ghost(f, cc, p->child, COL_NODE);
        mv_inner(f, cc, &n->inner, p->peAlt < 0.0, COL_NODE, 1);
    } else if (p->exits && n->outer.n > 1) {
        mv_conic(f, f->body[p->outer.body], &n->outer, &n->outer.o, 0.0, 0.0, 1, RGBA(225, 150, 255, 150));
    } else if (p->impact) mv_cross(camera_to_screen(&f->cam, v2d_add(c, n->path.p[n->path.n - 1])), UI_BAD);
}
