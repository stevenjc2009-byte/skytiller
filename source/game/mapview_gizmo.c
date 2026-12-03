// mapview_gizmo.c - the maneuver node's handles on the map, always the same size on screen.
// Pull prograde / retrograde / radial out / in away from the node: delta-v is added while it
// is held, the further pulled the faster; let go and it springs back. Pushed in, it takes
// delta-v away. A tap is one small step. Drag the middle: the node slides along its orbit.
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "flight_ap.h"
#include "../gfx/draw.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define COL_PRO RGB(150, 235, 120)
#define COL_RAD RGB(110, 205, 255)
#define CHIPS_H 26.0f         // the node list along the top
#define TAP_STEPS 30          // a finger down longer than this is not a tap

static int s_h = MVG_NONE;    // handle in the finger
static float s_x0, s_y0, s_pull, s_far;
static Vec2f s_off;           // finger -> node when the middle was touched
static int s_steps;

static double snap(double v) { return floor(v * 100.0 + 0.5) / 100.0; }

static Vec2f node_at(const MvFrame *f) { return camera_to_screen(&f->cam, mv_node_pos(f->w)); }

// Where the handles are: at the node, or further in when it is near an edge.
static Vec2f anchor(Vec2f q) {
    return g_node.editing ? mvg_anchor(q, mv_plan_chips() ? CHIPS_H : 0.0f, MV_W, MV_BAR_Y) : q;
}

static int shown(Vec2f q) { return g_node.has && !g_node.bad && mv_on_screen(q, 40.0f); }

static float read_y(void) { return mv_plan_chips() ? CHIPS_H + 2.0f : 20.0f; }

static void dirs(Vec2f *pro, Vec2f *rad) {
    Vec2d p, r;
    mnv_dirs(&g_node.base, g_node.t, &p, &r);
    *pro = v2f((float)p.x, (float)-p.y);
    *rad = v2f((float)r.x, (float)-r.y);
}

static int hit(const World *w, int x, int y) {
    MvFrame f;
    Vec2f q, pro, rad;
    if (!g_node.has) return MVG_NONE;
    mv_frame(&f, w);
    q = node_at(&f);
    if (!shown(q)) return MVG_NONE;
    q = anchor(q);
    if (!g_node.editing) return hypotf((float)x - q.x, (float)y - q.y) < MVG_HIT ? MVG_CENTRE : MVG_NONE;
    dirs(&pro, &rad);
    return mvg_handle_hit((float)x - q.x, (float)y - q.y, pro, rad);
}

// The node's handles reach into this box of the screen.
int mv_gizmo_over(const World *w, float x0, float y0, float x1, float y1) {
    MvFrame f;
    Vec2f q;
    if (!g_node.has || !g_node.editing) return 0;
    mv_frame(&f, w);
    q = node_at(&f);
    if (!shown(q)) return 0;
    return mvg_gizmo_over(anchor(q), s_h >= MVG_PRO && s_h <= MVG_RIN ? s_pull : 0.0f, x0, y0, x1, y1);
}

int mv_gizmo_hit(const World *w, int x, int y) { return hit(w, x, y) != MVG_NONE; }

// The node's time from the point of its orbit nearest the finger.
static void drag_centre(const World *w, int x, int y) {
    MvFrame f;
    MvWin win;
    Orbit o;
    const MvPath *p = NULL;
    const Encounter *e;
    double slack, chi;
    if (!mv_orbit_of(w, w->active, &o)) return;
    if (g_plan.sel > 0) {   // on the path after the node before
        const MvNode *q = &g_plan.n[g_plan.sel - 1];
        p = q->pr.after.body == g_node.body ? &q->path : g_node.seat.pass ? &q->inner : &q->outer;
    } else if (g_node.via) {
        e = mv_encounter(w, w->active, &o);
        if (e && e->inOk) p = &e->path;
    } else p = mv_orbit_path(w->active, w->crafts[w->active].uid, &o, &slack);
    if (!p || p->n < 2) return;
    mv_frame(&f, w);
    mv_win(&f, mv_node_centre(w, &g_node), &win);
    if (isfinite(mvg_nearest(p, &g_node.base, &win, (double)x, (double)y, g_bodies[g_node.body].radius, &chi)))
        mv_node_set_t(w, mvg_time_near(&g_node.base, chi, g_node.t));
}

static void add(int handle, double dv) {
    mvg_add(handle, dv, &g_node.pro, &g_node.rad);
    mv_node_changed();
}

static void release(const World *w) {
    int tap = s_far < MVG_DEAD + 1.0f && s_steps < TAP_STEPS;
    if (s_h >= MVG_PRO && s_h <= MVG_RIN) {
        if (tap) add(s_h, MVG_TAP_STEP);
        g_node.pro = snap(g_node.pro);
        g_node.rad = snap(g_node.rad);
        log_printf("node: pro=%.2f rad=%.2f", g_node.pro, g_node.rad);
    } else if (s_h == MVG_DEL && tap) {
        if (flight_ap_node()) flight_ap_stop(1);
        mv_plan_delete(w);
    } else if (s_h == MVG_CENTRE && !g_node.editing && tap) g_node.editing = 1;
    s_h = MVG_NONE;
}

// The finger is gone without a release seen (map closed, game paused): let go, no tap.
void mv_gizmo_reset(void) {
    s_h = MVG_NONE;
    s_pull = 0.0f;
}

void mv_gizmo_update(World *w, int own, float dt) {
    int x = input_touch_x(), y = input_touch_y();
    if (!g_node.has) s_h = MVG_NONE;
    if (input_touch_down() && own) {
        s_h = hit(w, x, y);
        s_x0 = (float)x;
        s_y0 = (float)y;
        s_pull = s_far = 0.0f;
        s_steps = 0;
        if (s_h == MVG_CENTRE) {
            MvFrame f;
            mv_frame(&f, w);
            s_off = node_at(&f);
            s_off = v2f(s_off.x - s_x0, s_off.y - s_y0);
        }
    }
    if (s_h == MVG_NONE) return;
    if (!input_touch_held() && !input_touch_up()) { mv_gizmo_reset(); return; }
    if (!own || !input_touch_held()) { release(w); return; }
    s_steps++;
    s_far = fmaxf(s_far, hypotf((float)x - s_x0, (float)y - s_y0));
    if (s_h == MVG_CENTRE) {
        if (g_node.editing && s_far > MVG_DEAD) drag_centre(w, x + (int)s_off.x, y + (int)s_off.y);
    } else if (s_h != MVG_DEL) {
        Vec2f pro, rad;
        float g;
        double r;
        dirs(&pro, &rad);
        g = mvg_gain(s_x0, s_y0, mvg_dir(s_h, pro, rad), MV_W, MV_H);
        s_pull = mvg_pull(s_h, (float)x - s_x0, (float)y - s_y0, pro, rad);
        if (s_pull > 0.0f) s_pull = fminf(s_pull * g, MVG_PULL_MAX);
        r = mvg_rate(s_pull);
        if (r != 0.0) add(s_h, r * (double)dt);
    }
}

// Labels keep off the handles.
void mv_gizmo_block(const MvFrame *f) {
    Vec2f q, pro, rad, d;
    int i;
    if (!g_node.has) return;
    if (s_h >= MVG_PRO && s_h <= MVG_RIN) mv_label_block(98.0f, read_y(), 222.0f, read_y() + 12.0f);   // the read-out
    q = node_at(f);
    if (!shown(q)) return;
    mv_label_block(q.x - 7.0f, q.y - 7.0f, q.x + 7.0f, q.y + 7.0f);
    if (!g_node.editing) return;
    q = anchor(q);
    dirs(&pro, &rad);
    for (i = MVG_PRO; i <= MVG_DEL; i++) {
        d = mvg_dir(i, pro, rad);
        if (i != MVG_DEL)   // and off the stalk
            mv_label_block(q.x + d.x * 0.5f * MVG_REST - 8.0f, q.y + d.y * 0.5f * MVG_REST - 8.0f,
                           q.x + d.x * 0.5f * MVG_REST + 8.0f, q.y + d.y * 0.5f * MVG_REST + 8.0f);
        mv_label_block(q.x + d.x * MVG_REST - 9.0f, q.y + d.y * MVG_REST - 9.0f, q.x + d.x * MVG_REST + 9.0f,
                       q.y + d.y * MVG_REST + 9.0f);
    }
}

// One handle: a stalk and a round knob with an arrow; solid arrows add to the orbit's speed
// (prograde) or point away from the body (radial out), hollow ones are the opposite.
static void draw_handle(Vec2f q, int i, Vec2f d, uint32_t col) {
    float len = MVG_REST + (s_h == i ? s_pull : 0.0f), x = q.x + d.x * len, y = q.y + d.y * len;
    float r = s_h == i ? 11.0f : 9.0f;
    int solid = i == MVG_PRO || i == MVG_ROUT;
    draw_line(q.x + d.x * 8.0f, q.y + d.y * 8.0f, x, y, s_h == i ? 3.0f : 2.0f, col);
    draw_circle(x, y, r, RGBA(0, 0, 0, 200));
    draw_circle(x, y, r - 1.0f, col);
    if (!solid) draw_circle(x, y, r - 2.5f, RGB(14, 18, 26));
    draw_tri(x + d.x * 5.0f, y + d.y * 5.0f, x - d.x * 3.0f - d.y * 4.5f, y - d.y * 3.0f + d.x * 4.5f,
             x - d.x * 3.0f + d.y * 4.5f, y - d.y * 3.0f - d.x * 4.5f, solid ? RGB(14, 18, 26) : col);
}

void mv_gizmo_draw(const MvFrame *f) {
    static const char *const name[4] = { "PROGRADE", "RETROGRADE", "OUT", "IN" };
    Vec2f q, n, pro, rad, d;
    uint32_t col = mv_plan_col(g_plan.sel);
    int i;
    if (!g_node.has) return;
    n = node_at(f);
    if (!shown(n)) return;
    q = anchor(n);
    if (g_node.editing) {
        dirs(&pro, &rad);
        if (hypotf(q.x - n.x, q.y - n.y) > 2.0f) {   // moved in: a thread to the node itself
            draw_line(q.x, q.y, n.x, n.y, 1.0f, col);
            draw_circle(n.x, n.y, 5.0f, RGBA(0, 0, 0, 190));
            draw_circle(n.x, n.y, 4.0f, col);
        }
        for (i = MVG_PRO; i <= MVG_RIN; i++) draw_handle(q, i, mvg_dir(i, pro, rad), i <= MVG_RETRO ? COL_PRO : COL_RAD);
        d = mvg_dir(MVG_DEL, pro, rad);
        d = v2f(q.x + d.x * MVG_REST, q.y + d.y * MVG_REST);
        draw_circle(d.x, d.y, 7.0f, RGBA(0, 0, 0, 200));
        draw_circle(d.x, d.y, 6.0f, s_h == MVG_DEL ? RGB(255, 150, 140) : UI_BAD);
        draw_line(d.x - 3.0f, d.y - 3.0f, d.x + 3.0f, d.y + 3.0f, 1.5f, COL_WHITE);
        draw_line(d.x - 3.0f, d.y + 3.0f, d.x + 3.0f, d.y - 3.0f, 1.5f, COL_WHITE);
    }
    draw_circle(q.x, q.y, 7.0f, RGBA(0, 0, 0, 190));
    draw_circle(q.x, q.y, 6.0f, col);
    draw_circle(q.x, q.y, 3.5f, RGB(40, 20, 50));
    if (!g_node.editing) {
        char b[16];
        mv_plan_name(b, (int)sizeof b, g_plan.sel);
        if (!mv_label(q.x, q.y - 18.0f, col, FONT_CENTER, b)) mv_label(q.x, q.y + 11.0f, col, FONT_CENTER, b);
    } else if (s_h >= MVG_PRO && s_h <= MVG_RIN) {
        char b[32];
        double v = s_h <= MVG_RETRO ? g_node.pro : g_node.rad;
        if (s_h == MVG_RETRO || s_h == MVG_RIN) v = -v;
        snprintf(b, sizeof b, "%s %+.1f M/S", name[s_h], v);
        draw_rect(160.0f - 62.0f, read_y(), 124.0f, 12.0f, RGBA(5, 8, 14, 200));
        font_draw(160.0f, read_y() + 2.0f, 1.0f, s_h <= MVG_RETRO ? COL_PRO : COL_RAD, FONT_CENTER, b);
    }
}
