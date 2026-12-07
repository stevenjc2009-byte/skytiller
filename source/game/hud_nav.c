// hud_nav.c - see hud_nav.h. Collects what the ball needs (the nose, local up, the velocity, the
// first planned burn, the SAS hold) and hands it to render/navball_draw.c; moves the velocity
// arrow along its track (core/velarrow_logic.c) and draws it.
#include <math.h>

#include "flight.h"
#include "game.h"
#include "hud_layout.h"
#include "hud_nav.h"
#include "mapview_int.h"
#include "../core/navball_logic.h"
#include "../core/velarrow_logic.h"
#include "../platform/timing.h"
#include "../render/navball_draw.h"
#include "../render/velarrow.h"
#include "../sim/bodies.h"
#include "../sim/maneuver.h"
#include "../sim/resources.h"
#include "../ui/ui.h"

#define NAV_MIN_V 1.0   // m/s: slower than this there is no clear prograde

// Direction of the first planned burn, for the craft being flown (the same test as the PLANNED
// BURN readout in hud_extra.c). 1 and *ang set when there is one.
static int node_angle(const World *w, const Craft *c, float *ang) {
    const MvNode *n = &g_plan.n[0];
    if (g_plan.count <= 0 || !n->has || n->serial != w->serial || !mv_craft_ok(w, w->active) || c->uid != n->uid)
        return 0;
    if (n->bad || !n->pr.ok || !(n->pr.dv > 0.05)) return 0;
    *ang = nb_vec_angle(n->pr.dvVec.x, n->pr.dvVec.y);
    return 1;
}

void hud_nav_ball(const World *w, const Craft *c, Vec2d r, Vec2d v) {
    NavballIn in;
    const Body *b = &g_bodies[c->soi];
    double sas;
    if (g_game.settings.noNavball) return;
    ui_panel((float)HUD_DIAL_X, (float)HUD_DIAL_Y, (float)HUD_DIAL_W, (float)HUD_DIAL_H);
    in.cx = (float)HUD_DIAL_CX;
    in.cy = (float)HUD_DIAL_CY;
    in.r = (float)HUD_DIAL_R;
    in.body = c->soi;
    in.altFrac = b->atmoHeight > 0.0 ? (float)((v2d_len(r) - b->radius) / b->atmoHeight) : 1.0f;
    in.noseRot = (float)c->rot;
    in.upAng = nb_vec_angle(r.x, r.y);
    in.hasVel = v2d_len(v) >= NAV_MIN_V;
    in.velAng = nb_vec_angle(v.x, v.y);
    in.hasNode = node_angle(w, c, &in.nodeAng);
    sas = res_sas_target(c, w->time);
    in.hasSas = !isnan(sas);
    in.sasAng = (float)sas;
    navball_draw(&in);
}

void hud_nav_arrow(const Craft *c, Vec2d v) {
    static VelArrow s;
    float dt = g_fl.paused ? 0.0f : 1.0f / (float)timing_mode(), x, y;
    if (g_game.settings.noVelArrow) {
        s.shown = 0;   // off: it comes back with a snap, not from wherever it was
        return;
    }
    if (!velarrow_step(&s, v.x, v.y, g_fl.cam.rot, c->grounded || c->parked, c->uid, dt)) return;
    velarrow_place(s.ang, g_fl.cam.cx, g_fl.cam.cy, VELARROW_L, VELARROW_T, VELARROW_R, VELARROW_B, &x, &y);
    velarrow_draw(x, y, s.ang);
}
