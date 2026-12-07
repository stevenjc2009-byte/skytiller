// mapview_touch.h - pure logic of the map's touch parts: node handles, pop-up place, zoom
// limits, TIME WARP HERE, and the ship lock. Header-only: tests/test_mapgeom.c.
#ifndef SKY_MAPVIEW_TOUCH_H
#define SKY_MAPVIEW_TOUCH_H

#include <math.h>
#include "../core/vec.h"

// ---------- node handles ----------

#define MVG_REST 36.0f        // px from the node to a handle at rest
#define MVG_HIT 16.0f         // finger radius of a handle
#define MVG_DEAD 4.0f         // px of pull that do nothing
#define MVG_PULL_MAX 80.0f
#define MVG_PUSH_MAX 22.0f    // pushed in toward the node
#define MVG_TAP_STEP 0.5      // m/s for a tap on a handle

enum { MVG_PRO, MVG_RETRO, MVG_ROUT, MVG_RIN, MVG_DEL, MVG_CENTRE, MVG_NONE = -1 };

// Unit screen direction of a handle; pro / rad are the node's directions on screen (y down).
static inline Vec2f mvg_dir(int handle, Vec2f pro, Vec2f rad) {
    switch (handle) {
    case MVG_PRO: return pro;
    case MVG_RETRO: return v2f(-pro.x, -pro.y);
    case MVG_ROUT: return rad;
    case MVG_RIN: return v2f(-rad.x, -rad.y);
    default: return v2f(0.7071f * (pro.x + rad.x), 0.7071f * (pro.y + rad.y));   // delete
    }
}

// Which handle a finger at (dx, dy) px from the node touches: the closest inside MVG_HIT.
static inline int mvg_handle_hit(float dx, float dy, Vec2f pro, Vec2f rad) {
    float best = MVG_HIT;
    int i, hit = MVG_NONE;
    for (i = MVG_PRO; i <= MVG_CENTRE; i++) {
        Vec2f d = mvg_dir(i, pro, rad);
        float k = i == MVG_CENTRE ? 0.0f : MVG_REST, l = hypotf(dx - d.x * k, dy - d.y * k);
        if (l < best) {
            best = l;
            hit = i;
        }
    }
    return hit;
}

// Handles round node q (one pulled out by `pull` px) reach into the box (x0,y0)-(x1,y1).
static inline int mvg_gizmo_over(Vec2f q, float pull, float x0, float y0, float x1, float y1) {
    float r = MVG_REST + 12.0f + (pull > 0.0f ? pull : 0.0f);
    return hypotf(q.x - clampf(q.x, x0, x1), q.y - clampf(q.y, y0, y1)) < r;
}

// Where the handles go for a node at q: moved in from the screen's edges so that each can be
// touched whole. top: y under the chips; bottom: y of the button bar.
static inline Vec2f mvg_anchor(Vec2f q, float top, float w, float bottom) {
    const float m = MVG_REST + MVG_HIT;
    return v2f(clampf(q.x, m, w - m), clampf(q.y, top + m, bottom - m));
}

// How much a finger at (x, y) counts for when it pulls along unit d: more than 1 where the
// edge of the w x h screen is nearer than MVG_PULL_WANT px.
#define MVG_PULL_WANT 60.0f
static inline float mvg_gain(float x, float y, Vec2f d, float w, float h) {
    float a = d.x > 1e-3f ? (w - 2.0f - x) / d.x : d.x < -1e-3f ? (2.0f - x) / d.x : 1e6f;
    float b = d.y > 1e-3f ? (h - 2.0f - y) / d.y : d.y < -1e-3f ? (2.0f - y) / d.y : 1e6f;
    float room = a < b ? a : b;
    return room >= MVG_PULL_WANT ? 1.0f : MVG_PULL_WANT / (room > 12.0f ? room : 12.0f);
}

// Pull of a handle whose finger moved by (mx, my) px since it was touched.
static inline float mvg_pull(int handle, float mx, float my, Vec2f pro, Vec2f rad) {
    Vec2f d = mvg_dir(handle, pro, rad);
    return clampf(mx * d.x + my * d.y, -MVG_PUSH_MAX, MVG_PULL_MAX);
}

// Delta-v a second (m/s per s) while a handle is held pulled out by `pull` px (in: negative).
static inline double mvg_rate(float pull) {
    double p = fabs((double)pull) - (double)MVG_DEAD, r;
    if (p <= 0.0) return 0.0;
    r = 0.5 * (exp(p / 11.0) - 1.0);
    return pull > 0.0f ? r : -r;
}

// dv more along the handle's way, on the node's prograde / radial-out numbers.
static inline void mvg_add(int handle, double dv, double *pro, double *rad) {
    if (handle == MVG_PRO) *pro += dv;
    else if (handle == MVG_RETRO) *pro -= dv;
    else if (handle == MVG_ROUT) *rad += dv;
    else if (handle == MVG_RIN) *rad -= dv;
}

// ---------- pop-up, zoom ----------

// A w x h box beside point (px, py), kept between x 2..sw-2 and y 2..yMax.
static inline Vec2f mvg_popup_at(float px, float py, float w, float h, float sw, float yMax) {
    float x = px + 12.0f, y = py - h * 0.5f;
    if (x + w > sw - 2.0f) x = px - 12.0f - w;
    return v2f(clampf(x, 2.0f, sw - 2.0f - w), clampf(y, 2.0f, yMax - h));
}

// Zoom limits, px per metre: the whole Sun system .. right up to the craft (its parts at the
// size they have in flight).
#define MV_SCALE_MIN 1.2e-9
#define MV_SCALE_TOP 16.0
#define MV_GROUND_PX 100.0    // furthest the surface may be over the view centre (px)

// A scale that is not a number (0/0 from a pinch with no spread) is the widest view, not a NaN that the
// comparisons in clampd() let through to every later multiply.
static inline double mv_scale_clamp(double s) { return s == s ? clampd(s, MV_SCALE_MIN, MV_SCALE_TOP) : MV_SCALE_MIN; }

// View centre `rel` (from a body's centre, radius R) moved straight out until the surface is
// at most MV_GROUND_PX px above it. From the middle of the body it goes toward `to`.
static inline Vec2d mvg_keep_ground(Vec2d rel, double R, double scale, Vec2d to) {
    double want = R - MV_GROUND_PX / scale, d = v2d_len(rel);
    if (d >= want) return rel;
    if (d < 1e-3 * R) {
        rel = to;
        d = v2d_len(rel);
        if (d < 1e-9) { rel = v2d(0.0, 1.0); d = 1.0; }
    }
    return v2d_scale(rel, want / d);
}

// ---------- TIME WARP HERE ----------

// Fastest warp level that still leaves a quarter of a second of real time to slow down in.
static inline int mvg_warp_level(double left, const float *levels, int count) {
    int i;
    for (i = count - 1; i > 0; i--)
        if (left >= (double)levels[i] * 0.25) return i;
    return 0;
}

// ---------- ship lock ----------

// Keys the ship may read: none while the map is open, and after it closed none of the keys
// that were held then until each has been let go.
static inline unsigned int mvg_ship_keys(int mapOpen, unsigned int keys, unsigned int stale) {
    return mapOpen ? 0u : keys & ~stale;
}

// Circle pad for the ship: dead while the map is open and, after it closed, until the pad
// has been back in the middle (*lock).
static inline float mvg_ship_pad(int mapOpen, float x, float y, int *lock, float v) {
    if (mapOpen) *lock = 1;
    else if (fabsf(x) < 0.15f && fabsf(y) < 0.15f) *lock = 0;
    return *lock ? 0.0f : v;
}

#endif
