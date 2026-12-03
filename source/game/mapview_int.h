// mapview_int.h - private state shared by the mapview_*.c files.
#ifndef SKY_MAPVIEW_INT_H
#define SKY_MAPVIEW_INT_H

#include "mapview.h"
#include "mapview_fmt.h"
#include "mapview_geom.h"
#include "mapview_touch.h"
#include "../gfx/font.h"
#include "../render/camera.h"
#include "../sim/maneuver.h"
#include "../sim/orbit.h"

#define MV_W 320.0f       // the map picture: the bottom screen
#define MV_H 240.0f
#define MV_CX 160.0f       // view centre: the middle of the part above the button bar
#define MV_CY 109.0f
#define MV_BAR_Y 218.0f   // button bar along the bottom edge
#define MV_LAB_Y 206.0f   // lowest label (an 8 px line clear of the bar)

#define MV_ORB_N 129      // samples cached per craft orbit (2^k + 1: thinned by powers of two)
#define MV_INNER_N 65     // ... of the path inside an encounter SOI
#define MV_NODE_N 129     // ... of the path after the maneuver node's burn
#define MV_NODE_OUT_N 65  // ... of its orbit around the parent after leaving the SOI

#define COL_ENC RGB(110, 235, 210)
#define COL_NODE RGB(225, 150, 255)

typedef struct {
    int open;
    int focus;            // body id the view is centred on
    int follow;           // craft index the view tracks (-1 = none)
    Vec2d pan;            // view centre offset from the followed craft / focus body (m)
    float scale;          // pixels per metre
    int sel;              // selected craft index (-1 = none)
    int cycleHome;        // the body list is built around this body
} MapState;

extern MapState g_map;

// What a frame of the map picture is drawn with.
typedef struct {
    const World *w;
    Camera cam;
    Vec2d body[BODY_COUNT];   // body centres (world)
    Vec2f bp[BODY_COUNT];     // ... on screen
    float sc;
} MvFrame;

// The player's maneuver node (one, on the active craft). Prediction and drawing samples
// are cached: redone only when the node or the orbit under it changes (mapview_node.c).
typedef struct {
    int serial;               // the world it belongs to (uids start at 1 again in each)
    int has, uid, body;       // craft uid and the body the node's orbit goes round
    int via;                  // 1 = that body's SOI is still ahead (node on the encounter path)
    int from;                 //   the SOI the craft is in now
    Vec2d at;                 //   the body at entry, relative to `from` (where it is drawn)
    double tIn;               //   entry time
    double t, pro, rad;       // node time (universal); burn prograde / radial-out (m/s)
    Orbit base;               // the orbit the node sits on (frozen in the burn window)
    double burnTime;          // s at full throttle (INFINITY: not enough delta-v)
    double tWhen;             // world time last seen (time going back = another world)
    int frozen;               // inside the burn window: base no longer follows the craft
    double left;              // delta-v still to burn along the node (m/s)
    int dirty, lastCalc;      // prediction to redo / step count of the last one
    MnvPredict pr;
    MvPath path, inner, outer;    // after the burn; inside the encounter SOI; after leaving
    Vec2d pathP[MV_NODE_N], innerP[MV_INNER_N], outerP[MV_NODE_OUT_N];
    int editing;              // handles shown
    int execReq;              // AUTO BURN tapped (taken by flight.c)
} MvNode;

extern MvNode g_node;

// Predicted SOI change of a craft.
typedef struct {
    int has;              // 1 = encounter found
    int child;            // body entered
    double tEnter;        // universal time of entry
    Vec2d craftRel;       // craft position at entry, relative to the parent body
    Vec2d childRel;       // child position at entry, relative to the parent body
    int inOk;
    Orbit in;             // orbit inside the child SOI
    MvPath path;          // ... its samples from entry to exit / ground
    Vec2d pts[MV_INNER_N];
    double peAlt;         // closest approach altitude above the child's surface (m)
    int uid;
    Orbit key;
    double nextCheck;     // universal time of the next re-search
    int lastStep;
} Encounter;

// ---- mapview.c: view
Vec2d mv_view_centre(const World *w);
void mv_frame(MvFrame *f, const World *w);
int mv_home_craft(const World *w);      // the one I fly or ride on, -1 = none
int mv_craft_ok(const World *w, int i);
void mv_set_focus(int body);
void mv_follow_craft(const World *w, int idx);
void mv_focus_craft(const World *w);
void mv_select_craft(const World *w, int idx);
void mv_zoom(const World *w, float factor);
void mv_clamp_zoom(const World *w);
void mv_pan_px(const World *w, float dx, float dy);
void mv_fit_view(const World *w);

// ---- mapview_orbit.c
// Orbit of craft i about its SOI body (c->orbit when on rails). 0 = no orbit to show.
int mv_orbit_of(const World *w, int i, Orbit *o);
// Cached path of craft i's orbit o (NULL = nothing to draw); *slack = how far (relative)
// the cached samples may be off o.
const MvPath *mv_orbit_path(int i, int uid, const Orbit *o, double *slack);
// Encounter prediction for craft i (cached, re-searched when the orbit changes).
const Encounter *mv_encounter(const World *w, int i, const Orbit *o);
void mv_orbit_reset(void);
void mv_orbit_tick(void);   // once a step

// ---- mapview_line.c: lines
void mv_win(const MvFrame *f, Vec2d centre, MvWin *v);    // centre: world position of a body
void mv_ring(double cx, double cy, double r, uint32_t col);
// A conic round `centre`. dash: 0 solid, 1 dashed. minR: ground radius (0 = none).
void mv_conic(const MvFrame *f, Vec2d centre, const MvPath *p, const Orbit *cur, double slack, double minR,
              int dash, uint32_t col);

// ---- mapview_body.c: sky, planets, flags
uint32_t mv_shade(Rgb8 c, float k, int a);
int mv_body_shown(int id, const MvFrame *f);
void mv_draw_sky(float w, float h);
void mv_draw_view_sky(const MvFrame *f);
void mv_draw_bodies(const MvFrame *f);
void mv_draw_flags(const MvFrame *f);

// ---- mapview_draw.c
// Map label: clamped on screen, skipped (returns 0) when it would overlap a label already
// drawn this frame.
int mv_label(float x, float y, uint32_t col, int flags, const char *s);
void mv_label_reset(void);
void mv_label_block(float x0, float y0, float x1, float y1);   // keep labels out of a box
const char *mv_upper(const char *name);   // name in capitals ('_' a space), static buffer
int mv_on_screen(Vec2f p, float m);
// AP / PE marker of an orbit round `centre` (world).
void mv_apsis(const MvFrame *f, Vec2d centre, const Orbit *o, int ap, uint32_t col, const char *pre);
void mv_cross(Vec2f p, uint32_t col);         // impact
void mv_ghost(const MvFrame *f, Vec2d centre, int body, uint32_t col);   // a body where it will be
// A path inside a body's SOI: to the ground (impact) or with its PE marked.
void mv_inner(const MvFrame *f, Vec2d centre, const MvPath *p, int impact, uint32_t col, int dash);

// ---- mapview_panel.c: buttons + touch dispatch
void mv_panel_update(World *w, float dt);
void mv_panel_reset(void);
void mv_panel_draw(const World *w);
void mv_panel_block(const World *w);       // labels keep off the buttons over the picture

// ---- mapview_popup.c: ADD NODE / TIME WARP HERE
void mv_popup_close(void);
int mv_popup_open(void);
int mv_popup_hit(int x, int y);
void mv_popup_update(World *w, int own);
int mv_popup_tap_map(World *w, int x, int y);     // tap on the map: opens on an orbit; 1 = did
void mv_popup_draw(const MvFrame *f);
int mv_warp_active(void);
double mv_warp_time(void);        // when TIME WARP HERE ends, 1e300 = not on
void mv_warp_stop(World *w, const char *msg);
void mv_warp_step(World *w);

// ---- mapview_nav.c: NAVIGATE TO (tap a body in the body list)
int mv_nav_open(void);
void mv_nav_set(int body);            // open (or switch) the panel for body
void mv_nav_close(void);
void mv_nav_dirty(void);              // plan again (the map was reopened)
void mv_nav_update(World *w);         // planner slice (time-budgeted)
int mv_nav_fly_shown(void);           // FLY HERE is offered
int mv_nav_fly_ok(void);              // ... and can be tapped
int mv_nav_flying(void);              // the autopilot is flying to that body
void mv_nav_fly_tap(void);
void mv_nav_draw_panel(const World *w, float x, float y);   // top screen: numbers, 194 x 132
void mv_nav_draw_map(const MvFrame *f);                     // target ring, burn point, path

// ---- mapview_node.c: maneuver node state (prediction cached, see MvNode)
void mv_node_open(const World *w);            // map opened: drop a node that no longer fits
void mv_node_update(World *w);                // once a step: rebase, burn progress, prediction
int mv_node_can(const World *w);              // the active craft can take a node
// New node (or the old one moved, burn kept) on orbit o at t; enc: o is its inner path.
int mv_node_add(const World *w, const Orbit *o, const Encounter *enc, double t);
void mv_node_set_t(const World *w, double t);
double mv_node_turn(const World *w, int dir); // node time one turn of the orbit later / sooner
void mv_node_range(const World *w, double *lo, double *hi);   // times the node may sit at
void mv_node_changed(void);                   // burn or time changed by the player
void mv_node_clear(const char *why);
Vec2d mv_node_centre(const World *w);         // world position the node's orbit is drawn round
Vec2d mv_node_pos(const World *w);            // ... and of the node itself
int mv_node_auto_shown(void);                 // AUTO BURN is offered
int mv_node_auto_ok(const World *w);
void mv_node_auto_tap(const World *w);
void mv_node_draw(const MvFrame *f);          // orbit after the burn, its markers

// ---- mapview_gizmo.c: the node's handles
int mv_gizmo_over(const World *w, float x0, float y0, float x1, float y1);
int mv_gizmo_hit(const World *w, int x, int y);
void mv_gizmo_update(World *w, int own, float dt);
void mv_gizmo_reset(void);
void mv_gizmo_draw(const MvFrame *f);
void mv_gizmo_block(const MvFrame *f);

// ---- mapview_info.c: top screen node numbers
void mv_info_node(const World *w, float x, float y);

// ---- mapview_list.c: CRAFTS / BODIES lists over the map
enum { MV_LIST_NONE, MV_LIST_CRAFTS, MV_LIST_BODIES };
int mv_list_which(void);
void mv_list_set(int which);
void mv_list_update(World *w, int own);
void mv_list_draw(const World *w);
void mv_list_block(void);
int mv_list_hit(int x, int y);

// ---- mapview_dock.c: the DOCK autopilot panel (DEBUG MENU > AUTOPILOT ON; the whole bottom screen)
int mv_auto_offered(void);
int mv_dock_open(void);
void mv_dock_show(int on);
void mv_dock_update(World *w);
void mv_dock_draw_bottom(const World *w);

#endif
