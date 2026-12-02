// mapview.c - orbital map: state, view control, input. Drawing is in
// mapview_draw.c (top) and mapview_panel.c (bottom); orbit caches in mapview_orbit.c.
#include <math.h>
#include "mapview_int.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

MapState g_map = { 0, BODY_EARTH, -1, { 0.0, 0.0 }, 1.0e-5f, -1, BODY_EARTH, 0, -1, { 0.0, 0.0 } };

int mv_craft_ok(const World *w, int i) {
    return i >= 0 && i < WORLD_MAX_CRAFTS && w->crafts[i].alive &&
           w->crafts[i].soi >= 0 && w->crafts[i].soi < BODY_COUNT;
}

// uids of the selected / followed crafts: a slot reused by a new craft is not the same craft
static int selUid = -1, followUid = -1;
static void note_ids(const World *w) {
    selUid = mv_craft_ok(w, g_map.sel) ? w->crafts[g_map.sel].uid : -1;
    followUid = mv_craft_ok(w, g_map.follow) ? w->crafts[g_map.follow].uid : -1;
}

Vec2d mv_view_centre(const World *w) {
    MapState *m = &g_map;
    if (m->follow >= 0 && mv_craft_ok(w, m->follow)) return w->crafts[m->follow].pos;
    if (m->anchorBody >= 0) return v2d_add(body_pos(m->anchorBody, w->time), m->anchorRel);
    return v2d_add(body_pos(m->focus, w->time), m->pan);
}

void mv_camera(Camera *c, const World *w, float scale, float cx, float cy) {
    camera_init(c, cx, cy);
    c->pos = mv_view_centre(w);
    c->scale = scale;
}

void mv_set_focus(int body, int keepScale) {
    MapState *m = &g_map;
    m->focus = body;
    m->follow = -1;
    m->anchorBody = -1;
    m->pan = v2d(0.0, 0.0);
    if (!keepScale) m->scale = (float)(110.0 / mv_fit_radius(body));
    m->scale = mv_scale_clamp(m->scale, body);
}

// Zoom so the craft's orbit (or the body, when landed) fits ~100 px.
void mv_fit_view(const World *w) {
    MapState *m = &g_map;
    const Craft *c;
    Orbit o;
    double fit;
    int idx = mv_craft_ok(w, m->sel) ? m->sel : w->active;
    if (!mv_craft_ok(w, idx)) { m->scale = mv_scale_clamp(1.0e-5f, m->focus); return; }
    c = &w->crafts[idx];
    m->focus = c->soi;
    m->follow = -1;
    m->anchorBody = -1;
    m->pan = v2d(0.0, 0.0);
    fit = 1.8 * g_bodies[c->soi].radius;
    if (mv_orbit_of(w, idx, &o)) {
        double ext = isfinite(o.ra) ? o.ra : 4.0 * o.rp;
        double lim = g_bodies[c->soi].soi;
        if (ext > lim) ext = lim;
        if (ext * 1.1 > fit) fit = ext * 1.1;
    }
    m->scale = mv_scale_clamp((float)(100.0 / fit), m->focus);
}

void mv_focus_craft(const World *w) {
    MapState *m = &g_map;
    if (!mv_craft_ok(w, m->sel)) return;
    if (m->follow == m->sel) { m->follow = -1; m->pan = v2d(0.0, 0.0); return; }
    m->focus = w->crafts[m->sel].soi;
    m->cycleHome = m->focus;
    m->cycleIdx = 0;
    m->follow = m->sel;
    note_ids(w);
    m->anchorBody = -1;
    m->pan = v2d(0.0, 0.0);
}

// Look at the predicted encounter: centre on where the child will be at entry.
void mv_focus_encounter(int parent, int child, Vec2d childRel) {
    MapState *m = &g_map;
    mv_set_focus(child, 0);
    m->anchorBody = parent;
    m->anchorRel = childRel;
    m->scale = mv_scale_clamp((float)(100.0 / g_bodies[child].soi), child);
}

void mv_cycle_body(int dir) {
    MapState *m = &g_map;
    int list[BODY_COUNT], n = mv_cycle_list(m->cycleHome, list), i, cur = -1;
    for (i = 0; i < n; i++) if (list[i] == m->focus) cur = i;
    if (cur < 0) { m->cycleHome = m->focus; n = mv_cycle_list(m->focus, list); cur = 0; }
    cur = (cur + dir + n) % n;
    m->cycleIdx = cur;
    mv_set_focus(list[cur], 0);
}

void mv_select_craft(const World *w, int idx) {
    if (mv_craft_ok(w, idx)) g_map.sel = idx;
    note_ids(w);
}

void mv_zoom(float factor) {
    MapState *m = &g_map;
    m->scale = mv_scale_clamp(m->scale * factor, m->focus);
}

// Drag by (dx,dy) screen pixels: the picture follows the finger.
void mv_pan_px(const World *w, float dx, float dy) {
    MapState *m = &g_map;
    Vec2d c = mv_view_centre(w), f = body_pos(m->focus, w->time);
    m->follow = -1;
    if (m->anchorBody >= 0) {
        Vec2d a = body_pos(m->anchorBody, w->time);
        m->anchorRel = v2d(c.x - a.x - (double)dx / (double)m->scale, c.y - a.y + (double)dy / (double)m->scale);
        return;
    }
    m->pan = v2d(c.x - f.x - (double)dx / (double)m->scale, c.y - f.y + (double)dy / (double)m->scale);
}

void mapview_open(const World *w) {
    MapState *m = &g_map;
    m->open = 1;
    m->sel = mv_craft_ok(w, w->active) ? w->active : -1;
    note_ids(w);
    mv_orbit_reset();
    mv_nav_dirty();
    mv_node_open(w);
    mv_list_open();
    mv_fit_view(w);
    m->cycleHome = m->focus;
    m->cycleIdx = 0;
}

void mapview_update(World *w, float dt) {
    MapState *m = &g_map;
    float k = 0.0f, sx = input_cstick_x(), sy = input_cstick_y();
    if (!m->open) mapview_open(w);
    if (mv_craft_ok(w, m->sel) && selUid >= 0 && w->crafts[m->sel].uid != selUid) m->sel = -1;
    if (mv_craft_ok(w, m->follow) && followUid >= 0 && w->crafts[m->follow].uid != followUid)
        m->follow = -1;
    if (!mv_craft_ok(w, m->sel)) m->sel = mv_craft_ok(w, w->active) ? w->active : -1;
    if (m->follow >= 0 && !mv_craft_ok(w, m->follow)) m->follow = -1;
    ui_update();
    // L zoom out, R zoom in; the longer held, the faster (cap ~5.5 e-folds/s)
    if (input_is_held(KEY_L)) k = -(1.5f + 4.0f * clampf((float)input_held_frames(KEY_L) / 90.0f, 0.0f, 1.0f));
    else if (input_is_held(KEY_R)) k = 1.5f + 4.0f * clampf((float)input_held_frames(KEY_R) / 90.0f, 0.0f, 1.0f);
    if (k != 0.0f) mv_zoom(expf(k * dt));
    if (fabsf(sx) > 0.05f || fabsf(sy) > 0.05f)   // C-stick pans (New 3DS)
        mv_pan_px(w, -sx * 160.0f * dt, sy * 160.0f * dt);
    mv_panel_update(w);
    m->scale = mv_scale_clamp(m->scale, m->focus);
    note_ids(w);
}
