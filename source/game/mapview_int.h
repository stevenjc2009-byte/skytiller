// mapview_int.h - private state shared by the mapview_*.c files.
#ifndef SKY_MAPVIEW_INT_H
#define SKY_MAPVIEW_INT_H

#include "mapview.h"
#include "mapview_fmt.h"
#include "../render/camera.h"
#include "../sim/maneuver.h"
#include "../sim/orbit.h"

#define MV_ORB_N 200      // samples cached per craft orbit
#define MV_INNER_N 64     // samples of the predicted path inside an encounter SOI
#define MV_NODE_N 128     // samples of the path after the maneuver node's burn
#define MV_NODE_OUT_N 64  // samples of its orbit around the parent after leaving the SOI

typedef struct {
    int open;
    int focus;            // body id the view is centred on
    int follow;           // craft index the view tracks (-1 = none)
    Vec2d pan;            // view centre offset from the focus body (m)
    float scale;          // top screen pixels per metre
    int sel;              // selected craft index (-1 = none)
    int cycleHome, cycleIdx;   // body cycle: list built around cycleHome
    int anchorBody;       // >= 0: view centre is fixed in this body's frame at anchorRel
    Vec2d anchorRel;      //   (used to look at a predicted encounter: the moving child is not there yet)
} MapState;

extern MapState g_map;

// The player's maneuver node (one, on the active craft). Prediction and drawing samples
// are cached: redone only when the node or the orbit under it changes (mapview_node.c).
typedef struct {
    int has, uid, body;       // craft uid and SOI body the node belongs to
    double t, pro, rad;       // node time (universal); burn prograde / radial-out (m/s)
    Orbit base;               // the orbit the node sits on (frozen in the burn window)
    double burnTime;          // s at full throttle (INFINITY: not enough delta-v)
    double tWhen;             // world time last seen (time going back = another world)
    int frozen;               // inside the burn window: base no longer follows the craft
    double left;              // delta-v still to burn along the node (m/s)
    int dirty, lastCalc;      // prediction to redo / step count of the last one
    MnvPredict pr;
    int nPath, nInner, nOuter;
    Vec2f path[MV_NODE_N];    // after the burn, relative to `body`, node -> end of the path
    Vec2f inner[MV_INNER_N];  // inside the encounter SOI, relative to pr.child
    Vec2f outer[MV_NODE_OUT_N];   // around the parent after leaving, relative to the parent
    int editing, step;        // editor open; delta-v step index (0.1 / 1 / 10 / 100 m/s)
    int execReq;              // AUTO BURN tapped (taken by flight.c)
} MvNode;

extern MvNode g_node;

// One craft orbit with cached drawing samples (relative to the central body).
typedef struct {
    int valid, uid;
    Orbit key;
    int n;
    Vec2f pts[MV_ORB_N];
} OrbitCache;

// Predicted SOI change of the selected craft.
typedef struct {
    int has;              // 1 = encounter found
    int child;            // body entered
    double tEnter;        // universal time of entry
    Vec2d craftRel;       // craft position at entry, relative to the parent body
    Vec2d childRel;       // child position at entry, relative to the parent body
    int nInner;           // samples of the path inside the child SOI (relative to child)
    Vec2f inner[MV_INNER_N];
    double peAlt;         // closest approach altitude above the child's surface (m)
    int uid;
    Orbit key;
    double nextCheck;     // universal time of the next re-search
    int lastFrame;
} Encounter;

// ---- mapview.c
Vec2d mv_view_centre(const World *w);
void mv_camera(Camera *c, const World *w, float scale, float cx, float cy);
int mv_craft_ok(const World *w, int i);
void mv_set_focus(int body, int keepScale);
void mv_focus_craft(const World *w);
void mv_cycle_body(int dir);
void mv_focus_encounter(int parent, int child, Vec2d childRel);
void mv_select_craft(const World *w, int idx);
void mv_zoom(float factor);
void mv_pan_px(const World *w, float dx, float dy);
void mv_fit_view(const World *w);

// ---- mapview_orbit.c
// Orbit of craft i about its SOI body (c->orbit when on rails). 0 = no orbit to show.
int mv_orbit_of(const World *w, int i, Orbit *o);
// Cached drawing samples of craft i's orbit; returns count (0 if none).
int mv_orbit_pts(int i, int uid, const Orbit *o, const Vec2f **pts);
// Encounter prediction for craft i (cached, re-searched when the orbit changes).
const Encounter *mv_encounter(const World *w, int i, const Orbit *o);
void mv_orbit_reset(void);

// ---- mapview_panel.c
void mv_panel_update(World *w);

// ---- mapview_nav.c: NAVIGATE TO panel (tap a body in the body list)
// Map label (mapview_draw.c): clamped on screen, skipped (returns 0) when it would
// overlap a label already drawn this frame.
int mv_label(float x, float y, uint32_t col, int flags, const char *s);
int mv_nav_open(void);
int mv_nav_target(void);              // -1 when closed
void mv_nav_set(int body);            // open (or switch) the panel for body
void mv_nav_close(void);
void mv_nav_dirty(void);              // plan again (the map was reopened)
void mv_nav_update(World *w);         // B closes, FLY HERE tap, planner slice (time-budgeted)
int mv_nav_hit(int x, int y);         // touch on the panel or its button
int mv_nav_fly_area(void);            // FLY HERE button shown (it covers the craft list)
void mv_nav_draw_bottom(const World *w);              // replaces the orbit numbers panel
void mv_nav_draw_fly(void);                           // FLY HERE button (over the craft list)
void mv_nav_draw_top(const World *w, const Vec2f *bp, float sc);   // target ring, burn point, path

// ---- mapview_draw.c: shared line helpers
void mv_ring(float cx, float cy, float r, uint32_t col);
void mv_poly(const Vec2f *pts, int n, int stride, float ox, float oy, float sc, float minR2, uint32_t col);

// ---- mapview_node.c: maneuver node state (prediction cached, see MvNode)
void mv_node_open(const World *w);            // map opened: drop a node that no longer fits
void mv_node_update(World *w);                // once a step: rebase, burn progress, prediction
int mv_node_edit(const World *w);             // open the editor (makes a node if none); 0 = can't
int mv_node_can(const World *w);              // the active craft can take a node
int mv_node_place(const World *w, int where); // 0 = next Ap, 1 = next Pe; 1 = moved
int mv_node_slide(const World *w, double frac);   // along the orbit by frac of a period
void mv_node_clear(const char *why);
void mv_node_draw_top(const World *w, const Vec2f *bp, float sc);

// ---- mapview_node_panel.c: the node editor (bottom screen, replaces the panels + buttons)
void mv_node_panel_update(World *w);
void mv_node_draw_bottom(const World *w);
int mv_node_panel_hit(int x, int y);

// ---- mapview_list.c: right panel (CRAFTS / BODIES tabs, PREV / NEAREST / NEXT)
void mv_list_open(void);
void mv_list_update(World *w);
void mv_list_draw(const World *w);
int mv_list_hit(int x, int y);

#endif
