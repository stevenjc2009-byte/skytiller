// mapview_node.c - the player's maneuver node on the map: one burn at a chosen point of the
// active craft's orbit (sim/maneuver.h). Placed at the next Ap / Pe and slid along the
// orbit, burn set prograde / radial in the editor (mapview_node_panel.c). The orbit after
// the burn, an encounter, leaving the SOI or an impact are predicted when the node or the
// orbit under it changes, and drawn from cached samples. The node keeps its orbit fixed
// from just before the burn: delta-v still to burn = node burn - velocity already gained.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../sim/transfer.h"
#include "../ui/ui.h"

#define COL_NODE RGB(225, 150, 255)
#define NODE_CALC_STEPS 6     // prediction redone at most every this many steps

MvNode g_node;
static int s_steps;

void mv_node_clear(const char *why) {
    if (g_node.has) log_printf("node: cleared (%s)", why);
    g_node.has = 0;
    g_node.editing = 0;
    g_node.execReq = 0;
    g_node.nPath = g_node.nInner = g_node.nOuter = 0;
}

int mv_node_can(const World *w) {
    Orbit o;
    return mv_craft_ok(w, w->active) && w->crafts[w->active].kind == CRAFT_ROCKET &&
           mv_orbit_of(w, w->active, &o);
}

static int bound(const Orbit *o) {
    return isfinite(o->period) && o->ra <= g_bodies[o->body].soi;
}

// Times the node may sit at: from 1 s ahead to 20 periods, before an SOI exit or impact.
static void t_range(const World *w, const Orbit *o, double *lo, double *hi) {
    double now = w->time, soi = g_bodies[o->body].soi, R = g_bodies[o->body].radius, x;
    *lo = now + 1.0;
    *hi = isfinite(o->period) ? now + 20.0 * o->period : now + 1.0e9;
    if (o->body != BODY_SUN && soi < 1e299 && o->ra > soi) {
        x = orbit_time_to_radius(o, now, soi, 1);
        if (x >= 0.0 && x - 1.0 < *hi) *hi = x - 1.0;
    }
    if (o->rp < R) {
        x = orbit_time_to_radius(o, now, R, 0);
        if (x >= 0.0 && x - 1.0 < *hi) *hi = x - 1.0;
    }
    if (*hi < *lo) *hi = *lo;
}

static void set_t(const World *w, double t) {
    double lo, hi;
    t_range(w, &g_node.base, &lo, &hi);
    g_node.t = t < lo ? lo : t > hi ? hi : t;
    g_node.dirty = 1;
}

int mv_node_place(const World *w, int where) {
    const Orbit *o = &g_node.base;
    double t;
    if (!g_node.has) return 0;
    if (where == 0) {
        if (!bound(o)) return 0;
        t = orbit_next_apoapsis(o, w->time);
        if (t < w->time + 1.0) t += o->period;
    } else {
        t = orbit_next_periapsis(o, w->time);
        if (t < 0.0) return 0;
        if (t < w->time + 1.0 && isfinite(o->period)) t += o->period;
    }
    set_t(w, t);
    return 1;
}

int mv_node_slide(const World *w, double frac) {
    double lo, hi;
    if (!g_node.has) return 0;
    t_range(w, &g_node.base, &lo, &hi);
    set_t(w, g_node.t + mnv_slide_dt(&g_node.base, frac, hi - w->time));
    return 1;
}

int mv_node_edit(const World *w) {
    MvNode *n = &g_node;
    Orbit o;
    if (!n->has) {
        if (!mv_node_can(w) || !mv_orbit_of(w, w->active, &o)) return 0;
        n->has = 1;
        n->uid = w->crafts[w->active].uid;
        n->body = o.body;
        n->base = o;
        n->pro = n->rad = 0.0;
        n->frozen = 0;
        n->tWhen = w->time;
        n->lastCalc = -1000;
        n->burnTime = 0.0;
        memset(&n->pr, 0, sizeof n->pr);
        n->nPath = n->nInner = n->nOuter = 0;
        // first spot: the next Ap of a bound orbit, else the next Pe, else a minute ahead
        if (!mv_node_place(w, 0) && !mv_node_place(w, 1)) set_t(w, w->time + 60.0);
        log_printf("node: new t_in=%.0f body=%s", n->t - w->time, g_bodies[n->body].name);
    }
    n->editing = 1;
    if (n->step < 1) n->step = 1;   // 1 m/s
    return 1;
}

void mv_node_open(const World *w) {
    MvNode *n = &g_node;
    n->editing = 0;
    n->execReq = 0;
    if (!n->has) return;
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid || w->time < n->tWhen - 1.0)
        mv_node_clear("another craft or world");
    else n->dirty = 1;
}

static void to_f(Vec2f *d, const Vec2d *s, int n) {
    int k;
    for (k = 0; k < n; k++) d[k] = v2f((float)s[k].x, (float)s[k].y);
}

static void predict(const World *w) {
    MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    Vec2d tmp[MV_NODE_N];
    double soi = g_bodies[n->body].soi, maxR = soi < 1e299 ? soi : 2.0e11, t1;
    int m;
    n->dirty = 0;
    n->lastCalc = s_steps;
    n->nPath = n->nInner = n->nOuter = 0;
    if (!mnv_predict(&n->base, n->t, n->pro, n->rad, &n->pr)) return;
    n->burnTime = n->pr.dv > 0.05 ? transfer_burn_time(&w->crafts[w->active], n->pr.dv) : 0.0;
    // a closed orbit with nothing on the way: one whole revolution (not t + period - t)
    t1 = p->enc || p->exits || p->impact ? p->tEnd : (double)INFINITY;
    m = mnv_path(&p->after, n->t, t1, maxR, tmp, MV_NODE_N);
    to_f(n->path, tmp, m);
    n->nPath = m;
    if (p->enc && p->innerOk) {
        m = orbit_sample(&p->inner, tmp, MV_INNER_N, g_bodies[p->child].soi);
        to_f(n->inner, tmp, m);
        n->nInner = m;
    } else if (p->exits && p->outerOk) {
        double ps = g_bodies[p->outer.body].soi;
        m = mnv_path(&p->outer, p->tEnd, INFINITY, ps < 1e299 ? ps : 2.0e11, tmp, MV_NODE_OUT_N);
        to_f(n->outer, tmp, m);
        n->nOuter = m;
    }
}

// The orbit under the node moved (thrust before the window, drag): the node follows it.
static int moved(const Orbit *a, const Orbit *b, double t) {
    Vec2d ra, va, rb, vb;
    orbit_state_at(a, t, &ra, &va);
    orbit_state_at(b, t, &rb, &vb);
    return v2d_len(v2d_sub(ra, rb)) > 1e-4 * v2d_len(ra) || v2d_len(v2d_sub(va, vb)) > 1e-4 * v2d_len(va);
}

void mv_node_update(World *w) {
    MvNode *n = &g_node;
    const Craft *c;
    Orbit o;
    double now = w->time, bt, win0, win1;
    s_steps++;
    if (!n->has) { n->editing = 0; return; }
    if (!mv_craft_ok(w, w->active) || w->crafts[w->active].uid != n->uid) { mv_node_clear("craft changed"); return; }
    c = &w->crafts[w->active];
    if (c->soi != n->body) { mv_node_clear("left the SOI"); return; }
    if (now < n->tWhen - 1.0) { mv_node_clear("time went back"); return; }
    n->tWhen = now;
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
    if (n->dirty && s_steps - n->lastCalc >= NODE_CALC_STEPS) predict(w);
}

// ---------- top screen ----------

static void marker(Vec2f q, Vec2d dv) {
    float dx = (float)dv.x, dy = (float)-dv.y, d = hypotf(dx, dy);
    draw_circle(q.x, q.y, 4.5f, RGBA(0, 0, 0, 180));
    draw_circle(q.x, q.y, 3.5f, COL_NODE);
    draw_circle(q.x, q.y, 1.6f, RGB(40, 20, 50));
    if (d > 0.05f) {
        dx /= d; dy /= d;
        draw_line(q.x + dx * 4.0f, q.y + dy * 4.0f, q.x + dx * 12.0f, q.y + dy * 12.0f, 1.0f, COL_NODE);
        draw_tri(q.x + dx * 15.0f, q.y + dy * 15.0f, q.x + dx * 10.0f - dy * 3.0f, q.y + dy * 10.0f + dx * 3.0f,
                 q.x + dx * 10.0f + dy * 3.0f, q.y + dy * 10.0f - dx * 3.0f, COL_NODE);
    } else { dx = 0.0f; dy = 1.0f; }
    if (!mv_label(q.x - dx * 10.0f, q.y - dy * 10.0f - 4.0f, COL_NODE, FONT_CENTER, "NODE") &&
        !mv_label(q.x, q.y - 18.0f, COL_NODE, FONT_CENTER, "NODE") &&
        !mv_label(q.x, q.y + 11.0f, COL_NODE, FONT_CENTER, "NODE") &&
        !mv_label(q.x - 18.0f, q.y - 4.0f, COL_NODE, FONT_RIGHT, "NODE") &&
        !mv_label(q.x + 18.0f, q.y - 4.0f, COL_NODE, FONT_LEFT, "NODE"))
        mv_label(q.x, q.y + 22.0f, COL_NODE, FONT_CENTER, "NODE");
}

static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32); }

void mv_node_draw_top(const World *w, const Vec2f *bp, float sc) {
    const MvNode *n = &g_node;
    const MnvPredict *p = &n->pr;
    Vec2f c, q;
    char b[64], b2[40], tm[24], nm[16];
    float R;
    if (!n->has || !p->ok) return;
    c = bp[n->body];
    R = (float)g_bodies[n->body].radius;
    if (n->nPath > 1) mv_poly(n->path, n->nPath, 1, c.x, c.y, sc, R * R, RGBA(225, 150, 255, 220));
    if (p->enc) {
        int ch = p->child;
        Vec2f cc = v2f(c.x + (float)p->childRel.x * sc, c.y - (float)p->childRel.y * sc);
        float rs = (float)(g_bodies[ch].soi * (double)sc), rc = (float)(g_bodies[ch].radius * (double)sc);
        float Rc = (float)g_bodies[ch].radius;
        if (rs > 5.0f) mv_ring(cc.x, cc.y, rs, RGBA(225, 150, 255, 110));
        if (n->nInner > 1) mv_poly(n->inner, n->nInner, 1, cc.x, cc.y, sc, Rc * Rc, RGBA(240, 190, 255, 220));
        if (cc.x > -40.0f && cc.x < 440.0f && cc.y > -40.0f && cc.y < 280.0f) {
            draw_circle(cc.x, cc.y, rc < 2.0f ? 2.0f : rc, RGBA(170, 120, 190, 120));
            snprintf(b, sizeof b, "%s", g_bodies[ch].name);
            upper(b);
            mv_label(cc.x, cc.y + (rc < 2.0f ? 2.0f : rc) + 3.0f, COL_NODE, FONT_CENTER, b);
        }
    } else if (p->exits && n->nOuter > 1) {
        Vec2f pc = bp[p->outer.body];
        mv_poly(n->outer, n->nOuter, 2, pc.x, pc.y, sc, 0.0f, RGBA(225, 150, 255, 120));
    }
    if (p->impact && n->nPath > 1) {   // a cross where the path meets the ground
        Vec2f e = n->path[n->nPath - 1];
        float x = c.x + e.x * sc, y = c.y - e.y * sc;
        draw_line(x - 3.0f, y - 3.0f, x + 3.0f, y + 3.0f, 1.0f, UI_BAD);
        draw_line(x - 3.0f, y + 3.0f, x + 3.0f, y - 3.0f, 1.0f, UI_BAD);
    }
    q = v2f(c.x + (float)p->r.x * sc, c.y - (float)p->r.y * sc);
    if (q.x > -10.0f && q.x < 410.0f && q.y > -10.0f && q.y < 250.0f) marker(q, p->dvVec);
    // text, bottom right (the scale bar is bottom left)
    if (n->frozen && w->time >= n->t - 0.5 * (isfinite(n->burnTime) ? n->burnTime : 0.0))
        snprintf(b2, sizeof b2, "BURN NOW");
    else { mv_fmt_time(tm, sizeof tm, n->t - w->time); upper(tm); snprintf(b2, sizeof b2, "NODE IN %s", tm); }
    snprintf(b, sizeof b, "%s  %s %.1f M/S", b2, n->frozen ? "DV LEFT" : "DV", n->frozen ? n->left : p->dv);
    font_draw(392.0f, 224.0f, 1.0f, COL_NODE, FONT_SHADOW | FONT_RIGHT, b);
    snprintf(nm, sizeof nm, "%s", g_bodies[p->enc ? p->child : n->body].name);
    upper(nm);
    if (p->enc) {
        mv_fmt_dist(tm, sizeof tm, p->peAlt);
        snprintf(b, sizeof b, "THEN %s, PE %s", nm, tm);
    } else if (p->exits) snprintf(b, sizeof b, "THEN LEAVES %s", nm);
    else if (p->impact) snprintf(b, sizeof b, "THEN IMPACT");
    else b[0] = 0;
    if (b[0]) font_draw(392.0f, 213.0f, 1.0f, p->impact || (p->enc && p->peAlt < 0.0) ? UI_BAD : COL_NODE,
                        FONT_SHADOW | FONT_RIGHT, b);
}
