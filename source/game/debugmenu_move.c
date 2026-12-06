// debugmenu_move.c - DEBUG MENU teleport: put the active craft in orbit or on the ground (split from debugmenu.c).
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "debugmenu_int.h"
#include "flight.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/world.h"
#define PI_D 3.14159265358979323846
#define T_SPAWN 290.0f      // K, cold craft (same as a fresh launch)
#define SLOPE_OK 0.12       // tan of the steepest ground we will happily stand on (~7 degrees)

// ---------- teleport ----------

Craft *debug_active_craft(void) {
    World *w = &g_game.world;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) return NULL;
    return &w->crafts[w->active];
}

// Direction (polar angle on the body) of the Sun: the sub-solar point, so everything is in daylight.
double debug_sun_angle(int body) {
    Vec2d d;
    if (body == BODY_SUN) return PI_D * 0.5;
    d = v2d_sub(body_pos(BODY_SUN, g_game.world.time), body_pos(body, g_game.world.time));
    return atan2(d.y, d.x);
}

// Height of a stable circular orbit above the mean radius: clear of the air and of the highest
// hills, and well inside the sphere of influence (Phobos / Deimos have a tiny one).
double debug_orbit_alt(int body) {
    const Body *b = &g_bodies[body];
    double a = b->atmoHeight * 1.15, t = b->terrainAmp * 1.6, alt;
    alt = a > t ? a : t;
    if (alt < 0.02 * b->radius) alt = 0.02 * b->radius;
    alt += 50.0;
    if (b->radius + alt > 0.5 * b->soi) alt = 0.5 * b->soi - b->radius;
    return alt;
}

// Lowest point of the craft below its centre of mass (local y; legs at their feet).
static float lowest_below_com(const Craft *c) {
    float lo = 1e9f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float y = p->y - g_parts[p->def].h * 0.5f;   // legs: the foot when it swings below the part
        if (g_parts[p->def].kind == PK_LEGS && part_leg_foot(p).y < y) y = part_leg_foot(p).y;
        if (y < lo) lo = y;
    }
    return c->com.y - lo;
}

// Lowest ground clearance (m, < 0 = in the ground) of every point collide.c tests: the 4
// corners of each intact part and each deployed leg's foot. r = craft centre - body centre.
static double min_clearance(const Craft *c, int body, Vec2d r) {
    double cs = cos(c->rot), sn = sin(c->rot), lo = 1e30;
    int i, k;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        Vec2f pts[5];
        float cx, cy, pw, ph;
        int np = 0;
        if (p->state & PS_DESTROYED) continue;
        part_rect(p, &cx, &cy, &pw, &ph);
        for (k = 0; k < 4; k++)
            pts[np++] = v2f(cx + ((k & 1) ? 0.5f : -0.5f) * pw, cy + ((k & 2) ? 0.5f : -0.5f) * ph);
        if (g_parts[p->def].kind == PK_LEGS && p->anim > 0.01f) pts[np++] = part_leg_foot(p);
        for (k = 0; k < np; k++) {
            double lx = (double)pts[k].x - (double)c->com.x, ly = (double)pts[k].y - (double)c->com.y;
            Vec2d q = v2d_add(r, v2d(lx * cs - ly * sn, lx * sn + ly * cs));
            double cl = v2d_len(q) - (g_bodies[body].radius + terrain_height(body, atan2(q.y, q.x)));
            if (cl < lo) lo = cl;
        }
    }
    return lo;
}

// Steepest ground slope (tan) under the craft's footprint around polar angle ang.
static double footprint_slope(int body, double ang, double halfW) {
    double d = halfW / g_bodies[body].radius, s, worst = 0.0;
    int i;
    for (i = -1; i <= 1; i++) {
        terrain_height_slope(body, ang + d * (double)i, &s);
        s = fabs(s) / g_bodies[body].radius;
        if (s > worst) worst = s;
    }
    return worst;
}

// Clean state after any teleport, shared by every mode.
static void finish_move(Craft *c, int body, int landed) {
    World *w = &g_game.world;
    int i;
    c->soi = body;
    c->teleported = 1;          // ticks no goals, sets no records from now on
    c->rec.flying = 0;          // the flight in progress ends here (records kept as they were)
    c->angv = 0.0;
    c->throttle = 0.0f;
    c->rotInput = 0.0f;
    c->evaWalkDir = 0;
    c->onRails = 0;
    c->parked = 0;
    c->grounded = 0;
    c->restFrames = landed ? 100000 : 0;   // landed: already at rest (no "LANDED" notice)
    c->needSplit = 0;
    c->thrustNow = 0.0f;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].temp = T_SPAWN;
        c->parts[i].heatFlux = 0.0f;
        c->parts[i].exposed = 0.0f;
    }
    w->warpIndex = 0;
    w->nevents = 0;
    g_game.savedTime = -1.0;   // the flight changed: leaving it must ask about saving
    g_fl.prevValid = 0;
    g_fl.gforce = 0.0f;
    g_fl.wasGrounded = 0;
    g_fl.destroyedT = -1.0f;
    flight_map_close();
    g_fl.jetTouch = 0;
    g_fl.camUid = 0;            // follow the active craft ...
    g_fl.camLastUid = 0;        // ... straight there: no slide across the system
    g_fl.camOff = v2d(0.0, 0.0);
    g_fl.activeUid = c->uid;
    flight_view_fit_zoom();
    g_fl.zoom = g_fl.zoomTarget;
    fx_clear();
    if (body_soi_at(c->pos, w->time) != body)
        log_printf("debug: WARNING soi mismatch: placed in %s, world says %s", g_bodies[body].name,
                   g_bodies[body_soi_at(c->pos, w->time)].name);
}

void debug_put_orbit(Craft *c, int body) {
    World *w = &g_game.world;
    double ang = debug_sun_angle(body), R = g_bodies[body].radius + debug_orbit_alt(body);
    double vt = sqrt(g_bodies[body].gm / R);
    Vec2d e = v2d(cos(ang), sin(ang)), t = v2d(-sin(ang), cos(ang));
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_scale(t, vt));
    c->rot = ang;   // nose along +tangent = prograde (counter-clockwise)
    finish_move(c, body, 0);
}

int debug_put_land(Craft *c, int body, char *msg, int msgLen) {
    World *w = &g_game.world;
    double base = debug_sun_angle(body), best = base, bestS = 1e30, ang, s, h, win;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS) {   // legs out
            c->parts[i].state |= PS_ACTIVE;
            c->parts[i].anim = 1.0f;
        }
    craft_recompute(c);
    // flattest footprint within a window around the sub-solar point (still full daylight there)
    win = 0.06 + 4.0 * (double)c->halfExtent / g_bodies[body].radius;
    if (win > 0.5) win = 0.5;
    for (i = -80; i <= 80; i++) {
        ang = base + win * (double)i / 80.0;
        if (terrain_sea_at(body, ang)) continue;   // dry land only (Earth's sea)
        s = footprint_slope(body, ang, (double)c->halfExtent * 0.6);
        if (s < bestS) { bestS = s; best = ang; }
    }
    h = terrain_height(body, best);
    c->rot = best - PI_D * 0.5;   // nose straight up from the ground
    {
        // Lowest point exactly on the ground: a drop (even 2 cm) left contact for some frames,
        // which reset the rest count (a "LANDED" toast) and on Deimos (g 0.005) took ~3 s.
        Vec2d e = v2d(cos(best), sin(best));
        Vec2d r = v2d_scale(e, g_bodies[body].radius + h + (double)lowest_below_com(c));
        for (i = 0; i < 3; i++) r = v2d_sub(r, v2d_scale(e, min_clearance(c, body, r)));
        c->pos = v2d_add(body_pos(body, w->time), r);
    }
    c->vel = body_vel(body, w->time);
    finish_move(c, body, 1);
    log_printf("debug: land %s ang=%.4f slope=%.3f clear=%.5f", g_bodies[body].name, best, bestS,
               min_clearance(c, body, v2d_sub(c->pos, body_pos(body, w->time))));
    if (bestS > SLOPE_OK) snprintf(msg, (size_t)msgLen, "STEEP GROUND %.0f DEG", atan(bestS) * 180.0 / PI_D);
    return 0;
}
