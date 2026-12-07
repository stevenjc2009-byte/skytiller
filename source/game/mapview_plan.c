// mapview_plan.c - the list of planned burns on the map: every node after the first sits on
// the path the one before leads to (sim/mnvplan.h) and follows it when that changes. Chips
// along the top show them; a tap on a chip or on a node picks the one to edit.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "mapview_int.h"
#include "mapview_rules.h"
#include "flight_ap.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../sim/transfer.h"
#include "../ui/ui.h"

#define CALC_STEPS 6          // a prediction is redone at most every this many steps
#define CHIP_X 124.0f
#define CHIP_W 46.0f
#define CHIP_H 22.0f
#define CHIP_STEP 48.0f
#define CHIP_Y 2.0f

MvPlan g_plan;
static int s_steps;

int mv_plan_no(int k) { return g_plan.done + k + 1; }

void mv_plan_name(char *b, int n, int k) { mv_fmt_node(b, n, mv_node_no(g_plan.count, g_plan.done, k)); }

uint32_t mv_plan_col(int k) {
    static const uint32_t col[MNV_PLAN_MAX] = { COL_NODE, RGB(240, 225, 110), RGB(255, 150, 190), RGB(150, 235, 190) };
    return col[(g_plan.done + k) % MNV_PLAN_MAX];
}

// Nodes moved in the list keep their cached samples.
static void own_points(MvNode *n) {
    n->path.p = n->pathP;
    n->inner.p = n->innerP;
    n->outer.p = n->outerP;
}

static void drop(int k) {
    int i;
    mv_gizmo_reset();
    mv_popup_close();   // its segment index may no longer be the same node
    for (i = k; i + 1 < g_plan.count; i++) {
        g_plan.n[i] = g_plan.n[i + 1];
        own_points(&g_plan.n[i]);
        g_plan.n[i].reseat = 1;
    }
    memset(&g_plan.n[--g_plan.count], 0, sizeof g_plan.n[0]);
    if (g_plan.sel > k || g_plan.sel >= g_plan.count) g_plan.sel = g_plan.sel > 0 ? g_plan.sel - 1 : 0;
    if (k == 0 && g_plan.count > 0) {
        g_plan.n[0].orphan = 1;
        g_plan.n[0].refit = 1;   // its orbit was the planned one: take the real one once
        g_plan.n[0].dirty = 1;
    }
}

void mv_plan_next(const char *why) {
    if (g_plan.count <= 1) { mv_node_clear(why); return; }
    log_printf("node: %d %s", mv_plan_no(0), why);
    drop(0);
    g_plan.done++;
    g_node.editing = 0;
}

void mv_plan_delete(const World *w) {
    int k = g_plan.sel;
    if (g_plan.count <= 1) { mv_node_clear("player"); return; }
    log_printf("node: %d deleted", mv_plan_no(k));
    drop(k);
    g_node.editing = 0;
    (void)w;
}

static int insert(int at) {
    int i;
    mv_gizmo_reset();
    mv_popup_close();
    if (g_plan.count >= MNV_PLAN_MAX || at > g_plan.count) return 0;
    for (i = g_plan.count; i > at; i--) {
        g_plan.n[i] = g_plan.n[i - 1];
        own_points(&g_plan.n[i]);
        g_plan.n[i].reseat = 1;
        g_plan.n[i].editing = 0;
    }
    memset(&g_plan.n[at], 0, sizeof g_plan.n[at]);
    g_plan.count++;
    g_node.editing = 0;
    g_plan.sel = at;
    return 1;
}

int mv_plan_open_front(void) { return insert(0); }

// Node k on the path after node k - 1.
static void seat(int k) {
    MvNode *n = &g_plan.n[k];
    const MvNode *q = &g_plan.n[k - 1];
    MnvFrame fr = { q->via ? q->from : q->body, q->via ? q->at : v2d(0.0, 0.0) };
    MnvSeat s;
    double t;
    n->reseat = 0;
    n->bad = q->bad || !mnv_seat(&q->pr, q->t, fr, n->body, &s);
    if (k + 1 < g_plan.count) g_plan.n[k + 1].reseat = 1;
    if (n->bad) { n->editing = 0; return; }
    t = mnv_seat_time(&s, n->seat.base.gm > 0.0 ? &n->seat : NULL, n->t);
    if (t != n->t || mv_node_moved(&s.base, &n->base, t)) n->dirty = 1;
    n->seat = s;
    n->t = t;
    n->base = s.base;
    n->via = 1;
    n->from = s.fr.from;
    n->at = s.fr.at;
    n->tIn = s.tIn;
}

int mv_plan_add(const World *w, int at, int body, double t) {
    MvNode *n;
    if (at < 1 || !mv_node_can(w) || !insert(at)) return 0;
    n = &g_plan.n[at];
    n->has = 1;
    n->serial = w->serial;
    n->uid = w->crafts[w->active].uid;
    n->body = body;
    n->t = t;
    n->tWhen = w->time;
    n->lastCalc = -1000;
    n->dirty = 1;
    seat(at);
    if (n->bad) { drop(at); return 0; }
    n->editing = 1;
    log_printf("node: %d added t_in=%.0f body=%s", mv_plan_no(at), n->t - w->time, g_bodies[body].name);
    return 1;
}

// Seats and predictions in flying order; at most one prediction a step.
void mv_plan_update(World *w) {
    const Craft *c = &w->crafts[w->active];
    double dv = 0.0, t0 = 0.0;
    int k;
    s_steps++;
    int waiting = 0;   // an earlier node is still being predicted: the ones behind wait, but still follow
    for (k = 0; k < g_plan.count; k++) {
        MvNode *n = &g_plan.n[k];
        if (k > 0) {
            if (n->reseat) seat(k);
            n->left = n->pr.dv;
            n->frozen = 0;
        }
        if (n->bad || waiting) continue;
        if (n->dirty) {
            if (s_steps - n->lastCalc >= CALC_STEPS) {
                mv_node_predict(w, n);
                n->lastCalc = s_steps;
                if (k + 1 < g_plan.count) g_plan.n[k + 1].reseat = 1;
            }
            waiting = 1;
        }
    }
    for (k = 0; k < g_plan.count && g_plan.count > 1; k++) {   // burn times: one after the other
        MvNode *n = &g_plan.n[k];
        double t;
        if (n->bad || !(n->pr.dv > 0.05)) continue;
        if (k == 0) { dv = n->frozen ? n->left : n->pr.dv; t0 = n->burnTime * dv / n->pr.dv; continue; }
        dv += n->pr.dv;
        if (s_steps % 30 != k && !(n->burnTime == 0.0)) { t0 += n->burnTime; continue; }
        t = isfinite(t0) ? transfer_burn_time(c, dv) : (double)INFINITY;
        n->burnTime = isfinite(t) && t > t0 ? t - t0 : isfinite(t) ? 0.0 : (double)INFINITY;
        t0 = t;
    }
}

int mv_plan_seg(const World *w, int k, int part, MvSeg *s) {
    const MvNode *n;
    const MnvPredict *p;
    if (k < 0 || k >= g_plan.count) return 0;
    n = &g_plan.n[k];
    p = &n->pr;
    if (n->bad || !p->ok || !(p->dv > 0.05) || n->path.n < 2) return 0;
    s->centre = mv_node_centre(w, n);
    s->t0 = part == 0 ? n->t : p->tEnd;
    s->tEnd = part == 0 && p->enc ? p->tEnd : (double)INFINITY;
    if (part == 0) { s->o = &p->after; s->p = &n->path; return 1; }
    if (part == 1) {
        if (!p->enc || !p->innerOk || n->inner.n < 2) return 0;
        s->o = &p->inner;
        s->p = &n->inner;
        s->centre = v2d_add(s->centre, p->childRel);
        return 1;
    }
    if (!p->exits || !p->outerOk || n->outer.n < 2) return 0;
    s->o = &p->outer;
    s->p = &n->outer;
    s->centre = body_pos(p->outer.body, w->time);
    return 1;
}

// ---------- chips and dots ----------

int mv_plan_chips(void) { return g_plan.count > 1; }

static float chip_x(int k) { return CHIP_X + CHIP_STEP * (float)k; }

static Vec2f dot(const MvFrame *f, int k) {
    const MvNode *n = &g_plan.n[k];
    Vec2d r, v;
    orbit_state_at(&n->base, n->t, &r, &v);
    return camera_to_screen(&f->cam, v2d_add(mv_node_centre(f->w, n), r));
}

int mv_plan_hit(const World *w, int x, int y) {
    MvFrame f;
    double d[MNV_PLAN_MAX];
    int k;
    if (!mv_plan_chips()) return -1;
    if ((float)y < CHIP_Y + CHIP_H + 2.0f)
        for (k = 0; k < g_plan.count; k++)
            if ((float)x >= chip_x(k) - 1.0f && (float)x < chip_x(k) + CHIP_W + 1.0f) return k;
    mv_frame(&f, w);
    for (k = 0; k < g_plan.count; k++) {   // the NEAREST dot within 12 px (two dots close together: the one touched)
        Vec2f q;
        d[k] = INFINITY;
        if (k == g_plan.sel || g_plan.n[k].bad) continue;
        q = dot(&f, k);
        d[k] = (double)hypotf((float)x - q.x, (float)y - q.y);
    }
    return mvr_nearest(d, g_plan.count, 12.0);
}

void mv_plan_select(int k) {
    if (k < 0 || k >= g_plan.count) return;
    mv_gizmo_reset();
    g_node.editing = 0;
    g_plan.sel = k;
    g_node.editing = !g_node.bad;
}

void mv_plan_block(const MvFrame *f) {
    int k;
    if (!mv_plan_chips()) return;
    mv_label_block(chip_x(0), 0.0f, chip_x(g_plan.count - 1) + CHIP_W, CHIP_Y + CHIP_H + 1.0f);
    for (k = 0; k < g_plan.count; k++) {
        Vec2f q;
        if (k == g_plan.sel || g_plan.n[k].bad) continue;
        q = dot(f, k);
        if (mv_on_screen(q, 6.0f)) mv_label_block(q.x - 7.0f, q.y - 7.0f, q.x + 7.0f, q.y + 7.0f);
    }
}

// The nodes that are not being edited: a numbered dot.
void mv_plan_draw(const MvFrame *f) {
    char b[8];
    int k;
    if (!mv_plan_chips()) return;
    for (k = 0; k < g_plan.count; k++) {
        Vec2f q;
        if (k == g_plan.sel || g_plan.n[k].bad) continue;
        q = dot(f, k);
        if (!mv_on_screen(q, 8.0f)) continue;
        draw_circle(q.x, q.y, 7.0f, RGBA(0, 0, 0, 200));
        draw_circle(q.x, q.y, 6.0f, mv_plan_col(k));
        snprintf(b, sizeof b, "%d", mv_plan_no(k) % 10);
        font_draw(q.x + 0.5f, q.y - 4.0f, 1.0f, RGB(30, 20, 40), FONT_CENTER, b);
    }
}

// At most 7 letters.
static void short_time(char *b, int n, double s) {
    long long t = s > 0.0 && s < 1e12 ? (long long)(s + 0.5) : 0;
    if (t < 60) snprintf(b, (size_t)n, "%llds", t);
    else if (t < 3600) snprintf(b, (size_t)n, "%lldm", t / 60);
    else if (t < 86400) snprintf(b, (size_t)n, "%lldh %lldm", t / 3600, t / 60 % 60);
    else if (t < 100 * 86400) snprintf(b, (size_t)n, "%lldd %lldh", t / 86400, t / 3600 % 24);
    else snprintf(b, (size_t)n, "%lldd", t / 86400);
}

void mv_plan_draw_chips(const World *w) {
    char b[24];
    int k;
    if (!mv_plan_chips()) return;
    const bool was = font_set_tall(false);   // bigger text: no room in a chip for two taller lines
    for (k = 0; k < g_plan.count; k++) {
        const MvNode *n = &g_plan.n[k];
        float x = chip_x(k), m = x + CHIP_W * 0.5f;
        uint32_t col = n->bad ? UI_BAD : mv_plan_col(k);
        draw_panel(x, CHIP_Y, CHIP_W, CHIP_H, k == g_plan.sel ? RGBA(48, 40, 62, 250) : RGBA(18, 22, 30, 245), col);
        if (k == g_plan.sel) draw_rect(x + 2.0f, CHIP_Y + CHIP_H - 3.0f, CHIP_W - 4.0f, 2.0f, col);
        mv_plan_name(b, (int)sizeof b, k);
        font_draw(m, CHIP_Y + 2.0f, 1.0f, col, FONT_CENTER, b);
        if (n->bad) snprintf(b, sizeof b, "LOST");
        else short_time(b, (int)sizeof b, n->t - w->time);
        font_draw(m, CHIP_Y + 11.0f, 1.0f, n->bad ? UI_BAD : UI_TEXT, FONT_CENTER, b);
    }
    font_set_tall(was);
}
