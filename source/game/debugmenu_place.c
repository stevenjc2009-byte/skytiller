// debugmenu_place.c - DEBUG MENU teleport maths (see debugmenu_place.h). Moved out of debugmenu_move.c so the
// host tests can run it; the only change in single player is that World comes in as an argument.
#include <math.h>
#include <string.h>
#include "debugmenu_place.h"
#include "debugmenu_net.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#define PI_D 3.14159265358979323846
#define T_SPAWN 290.0f      // K, cold craft (same as a fresh launch)
#define ORBIT_SEP 800.0     // m: online, the nearest another player's craft may be to my new orbit spot
#define LAND_SEP 150.0      // m: online, the same on the ground (plus the craft's own half size)

// Direction (polar angle on the body) of the Sun: the sub-solar point, so everything is in daylight.
double dbg_sun_angle(const World *w, int body) {
    Vec2d d;
    if (body == BODY_SUN) return PI_D * 0.5;
    d = v2d_sub(body_pos(BODY_SUN, w->time), body_pos(body, w->time));
    return atan2(d.y, d.x);
}

// Height of a stable circular orbit above the mean radius: clear of the air and of the highest
// hills, and well inside the sphere of influence (Phobos / Deimos have a tiny one).
double dbg_orbit_alt(int body) {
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
void dbg_settle(World *w, Craft *c, int body, int landed, int online) {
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
    if (!online) {   // online the relay decides the warp (the caller wishes 1x) and events of this frame stay
        w->warpIndex = 0;
        w->nevents = 0;
    }
}

// First angle from ang on, going on round the orbit, whose spot no other player's craft is near.
static double orbit_angle_clear(const World *w, int body, double ang, double R) {
    double step = ORBIT_SEP * 1.5 / R, a;
    int k, n = (int)(2.0 * PI_D / step);
    if (n > 256) n = 256;
    for (k = 0; k <= n; k++) {
        a = ang + step * (double)k;
        if (!dbg_remote_near(w, v2d_add(body_pos(body, w->time), v2d(R * cos(a), R * sin(a))), ORBIT_SEP)) return a;
    }
    return ang;   // the whole orbit is crowded (a tiny moon): the old spot
}

void dbg_place_orbit(World *w, Craft *c, int body, int online) {
    double ang = dbg_sun_angle(w, body), R = g_bodies[body].radius + dbg_orbit_alt(body);
    double vt = sqrt(g_bodies[body].gm / R);
    Vec2d e, t;
    if (online) ang = orbit_angle_clear(w, body, ang, R);
    e = v2d(cos(ang), sin(ang));
    t = v2d(-sin(ang), cos(ang));
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_scale(t, vt));
    c->rot = ang;   // nose along +tangent = prograde (counter-clockwise)
    dbg_settle(w, c, body, 0, online);
}

// Online: not on a pad, and no other player's craft near the spot.
static int spot_ok(const World *w, const Craft *c, int body, double ang, int online) {
    Vec2d p;
    if (!online) return 1;
    if (dbg_pad_zone(body, ang)) return 0;
    p = v2d_add(body_pos(body, w->time),
                v2d_scale(v2d(cos(ang), sin(ang)), g_bodies[body].radius + terrain_height(body, ang)));
    return !dbg_remote_near(w, p, LAND_SEP + (double)c->halfExtent);
}

void dbg_place_land(World *w, Craft *c, int body, int online, DbgLand *info) {
    double base = dbg_sun_angle(w, body), best = base, bestS = 1e30, ang, s, h, win;
    int i, pass;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS) {   // legs out
            c->parts[i].state |= PS_ACTIVE;
            c->parts[i].anim = 1.0f;
        }
    craft_recompute(c);
    // flattest footprint within a window around the sub-solar point (still full daylight there)
    win = 0.06 + 4.0 * (double)c->halfExtent / g_bodies[body].radius;
    if (win > 0.5) win = 0.5;
    for (pass = 0; pass < (online ? 4 : 1) && bestS > 1e29; pass++) {   // online: a crowded window is widened
        for (i = -80; i <= 80; i++) {
            ang = base + win * (double)i / 80.0;
            if (terrain_sea_at(body, ang)) continue;   // dry land only (Earth's sea)
            if (!spot_ok(w, c, body, ang, online)) continue;
            s = footprint_slope(body, ang, (double)c->halfExtent * 0.6);
            if (s < bestS) { bestS = s; best = ang; }
        }
        win = win * 2.0 > 0.5 ? 0.5 : win * 2.0;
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
    dbg_settle(w, c, body, 1, online);
    if (info) {
        info->ang = best;
        info->slope = bestS;
        info->clear = min_clearance(c, body, v2d_sub(c->pos, body_pos(body, w->time)));
    }
}
