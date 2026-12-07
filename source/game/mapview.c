// mapview.c - orbital map: state, view control, input. The picture is mapview_draw.c (bottom
// screen), the numbers mapview_panel.c (top screen); orbit caches in mapview_orbit.c.
#include <math.h>
#include "mapview_int.h"
#include "mapview_keep.h"
#include "mapview_rules.h"
#include "netplay.h"
#include "netteam.h"
#include "undock_pick.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../ui/ui.h"

#define PAN_SPEED 160.0f      // px/s at full circle pad
#define FOLLOW_PX 220.0       // panned further than this off a followed craft: let go of it

MapState g_map = { 0, BODY_EARTH, -1, { 0.0, 0.0 }, 1.0e-5f, -1, BODY_EARTH };
static MvKeep keep;   // the view the map was closed with (only one held on a craft)

int mv_craft_ok(const World *w, int i) {
    return i >= 0 && i < WORLD_MAX_CRAFTS && w->crafts[i].alive &&
           w->crafts[i].soi >= 0 && w->crafts[i].soi < BODY_COUNT;
}

// My craft, or the one I am docked on board of (multiplayer).
int mv_home_craft(const World *w) {
    return mv_craft_ok(w, w->active) ? w->active : netplay_riding();
}

// uids of the selected / followed crafts: a slot reused by a new craft is not the same craft
static int selUid = -1, followUid = -1;
static void note_ids(const World *w) {
    selUid = mv_craft_ok(w, g_map.sel) ? w->crafts[g_map.sel].uid : -1;
    followUid = mv_craft_ok(w, g_map.follow) ? w->crafts[g_map.follow].uid : -1;
}

Vec2d mv_view_centre(const World *w) {
    const MapState *m = &g_map;
    return v2d_add(mv_craft_ok(w, m->follow) ? w->crafts[m->follow].pos : body_pos(m->focus, w->time), m->pan);
}

void mv_frame(MvFrame *f, const World *w) {
    int i;
    f->w = w;
    f->sc = g_map.scale;
    camera_init(&f->cam, MV_CX, MV_CY);
    f->cam.pos = mv_view_centre(w);
    f->cam.scale = f->sc;
    for (i = 0; i < BODY_COUNT; i++) {
        f->body[i] = body_pos(i, w->time);
        f->bp[i] = camera_to_screen(&f->cam, f->body[i]);
    }
}

// Let go of the followed craft: the same view, held by its body.
static void unfollow(const World *w) {
    MapState *m = &g_map;
    if (m->follow < 0) return;
    m->pan = v2d_sub(mv_view_centre(w), body_pos(m->focus, w->time));
    m->follow = -1;
}

void mv_set_focus(int body) {
    MapState *m = &g_map;
    m->focus = body;
    m->follow = -1;
    m->pan = v2d(0.0, 0.0);
    m->scale = (float)mv_scale_clamp(100.0 / mv_fit_radius(body));
}

// Zoom so the craft's orbit (or the body, when landed) fits ~100 px.
void mv_fit_view(const World *w) {
    MapState *m = &g_map;
    const Craft *c;
    Orbit o;
    double fit;
    int idx = mv_craft_ok(w, m->sel) ? m->sel : mv_home_craft(w);
    if (!mv_craft_ok(w, idx)) return;
    c = &w->crafts[idx];
    m->focus = c->soi;
    m->follow = -1;
    m->pan = v2d(0.0, 0.0);
    fit = 1.8 * g_bodies[c->soi].radius;
    if (mv_orbit_of(w, idx, &o)) {
        double ext = isfinite(o.ra) ? o.ra : 4.0 * o.rp;
        double lim = g_bodies[c->soi].soi;
        if (ext > lim) ext = lim;
        if (ext * 1.1 > fit) fit = ext * 1.1;
    }
    m->scale = (float)mv_scale_clamp(95.0 / fit);
}

void mv_follow_craft(const World *w, int idx) {
    MapState *m = &g_map;
    if (!mv_craft_ok(w, idx)) return;
    m->focus = m->cycleHome = w->crafts[idx].soi;
    m->follow = idx;
    m->pan = v2d(0.0, 0.0);
    note_ids(w);
}

// FOCUS CRAFT: follow the selected craft; tapped again with it centred: let go.
void mv_focus_craft(const World *w) {
    MapState *m = &g_map;
    if (m->follow >= 0 && m->follow == m->sel && m->pan.x == 0.0 && m->pan.y == 0.0) unfollow(w);
    else mv_follow_craft(w, m->sel);
}

void mv_select_craft(const World *w, int idx) {
    if (mv_craft_ok(w, idx)) g_map.sel = idx;
    note_ids(w);
}

// Keeps the zoom in range and, when the view is not on a craft, the ground in view: zooming
// in with the middle of a planet in the centre slides the view out to its surface.
void mv_clamp_zoom(const World *w) {
    MapState *m = &g_map;
    double ground;
    int i;
    m->scale = (float)mv_scale_clamp((double)m->scale);
    if (m->follow >= 0 && v2d_len(m->pan) * (double)m->scale > FOLLOW_PX) unfollow(w);
    if (m->follow >= 0) return;
    {   // the view stays within reach of the system (1.5 x the furthest body): dragging no longer loses it in deep space
        Vec2d c, cc;
        if (!isfinite(m->pan.x) || !isfinite(m->pan.y)) m->pan = v2d(0.0, 0.0);
        c = mv_view_centre(w);
        cc = mvr_clamp_centre(c, mvr_pan_limit());
        if (cc.x != c.x || cc.y != c.y) m->pan = v2d_add(m->pan, v2d_sub(cc, c));
    }
    for (i = 0; i < BODY_COUNT; i++) {
        Vec2d bp = body_pos(i, w->time), rel = v2d_sub(mv_view_centre(w), bp), to = v2d(0.0, 1.0);
        if (v2d_len(rel) > 3.0 * g_bodies[i].radius) continue;
        if (i != m->focus) {   // the view is at another body: move along with that one
            m->focus = i;
            m->pan = rel;
        }
        if (mv_craft_ok(w, m->sel)) to = v2d_sub(w->crafts[m->sel].pos, bp);
        if (v2d_len(rel) > 1e-3 * g_bodies[i].radius) to = rel;
        ground = terrain_height(i, atan2(to.y, to.x));
        if (ground < terrain_sea_level(i)) ground = terrain_sea_level(i);
        m->pan = mvg_keep_ground(rel, g_bodies[i].radius + ground, (double)m->scale, to);
        break;
    }
}

void mv_zoom(const World *w, float factor) {
    g_map.scale *= factor;
    mv_clamp_zoom(w);
}

// Drag by (dx,dy) screen pixels: the picture follows the finger.
void mv_pan_px(const World *w, float dx, float dy) {
    MapState *m = &g_map;
    m->pan.x -= (double)dx / (double)m->scale;
    m->pan.y += (double)dy / (double)m->scale;
    mv_clamp_zoom(w);
}

void mapview_open(const World *w) {
    MapState *m = &g_map;
    m->open = 1;
    m->follow = -1;
    m->pan = v2d(0.0, 0.0);
    m->sel = mv_home_craft(w);
    mv_orbit_reset();
    mv_nav_dirty();
    mv_node_open(w);
    mv_list_set(MV_LIST_NONE);
    mv_popup_close();
    mv_panel_reset();
    if (netteam_page()) netteam_show(NTM_CLOSED);
    undock_pick_close();
    mv_fit_view(w);
    note_ids(w);
    m->cycleHome = m->focus;
    {   // closed while holding a craft: the same craft in the middle at the same zoom
        int f = mvk_follow(&keep, w), s = mvk_find(w, keep.selUid);
        if (f >= 0 && mv_craft_ok(w, f)) {
            mv_follow_craft(w, f);
            m->pan = keep.pan;
            m->scale = (float)mv_scale_clamp((double)keep.scale);
            if (s >= 0 && mv_craft_ok(w, s)) m->sel = s;
            note_ids(w);
        }
    }
}

void mapview_close(World *w) {
    MapState *m = &g_map;
    if (m->open) {   // (a close with the map already shut keeps what was kept)
        if (m->follow >= 0 && mv_craft_ok(w, m->follow))
            mvk_save(&keep, w, w->crafts[m->follow].uid, mv_craft_ok(w, m->sel) ? w->crafts[m->sel].uid : 0, m->scale, m->pan);
        else mvk_clear(&keep);
    }
    mv_warp_stop(w, NULL);
    mv_popup_close();
    mv_list_set(MV_LIST_NONE);
    mv_panel_reset();
    if (netteam_page()) netteam_show(NTM_CLOSED);
    undock_pick_close();
    g_map.open = 0;
}

void mapview_update(World *w, float dt) {
    MapState *m = &g_map;
    float k = 0.0f, sx, sy;
    if (!m->open) mapview_open(w);
    if (mv_craft_ok(w, m->sel) && selUid >= 0 && w->crafts[m->sel].uid != selUid) m->sel = -1;
    if (m->follow >= 0 && (!mv_craft_ok(w, m->follow) || (followUid >= 0 && w->crafts[m->follow].uid != followUid))) {
        m->follow = -1;
        m->pan = v2d(0.0, 0.0);
    }
    if (!mv_craft_ok(w, m->sel)) m->sel = mv_home_craft(w);
    if (m->follow >= 0 && m->focus != w->crafts[m->follow].soi) m->focus = m->cycleHome = w->crafts[m->follow].soi;
    ui_update();
    mv_orbit_tick();
    // L zoom out, R zoom in; the longer held, the faster (cap ~5.5 e-folds/s)
    if (input_is_held(KEY_L)) k = -(1.5f + 4.0f * clampf((float)input_held_frames(KEY_L) / 90.0f, 0.0f, 1.0f));
    else if (input_is_held(KEY_R)) k = 1.5f + 4.0f * clampf((float)input_held_frames(KEY_R) / 90.0f, 0.0f, 1.0f);
    if (k != 0.0f) mv_zoom(w, expf(k * dt));
    sx = clampf(input_cpad_x() + input_cstick_x(), -1.0f, 1.0f);   // either stick moves the camera
    sy = clampf(input_cpad_y() + input_cstick_y(), -1.0f, 1.0f);
    if (fabsf(sx) > 0.05f || fabsf(sy) > 0.05f) mv_pan_px(w, -sx * PAN_SPEED * dt, sy * PAN_SPEED * dt);
    mv_panel_update(w, dt);
    mv_warp_step(w);
    mv_clamp_zoom(w);
    note_ids(w);
}
