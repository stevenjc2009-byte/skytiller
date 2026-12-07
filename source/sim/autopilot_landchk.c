// autopilot_landchk.c - asked before a landing run starts: will the batteries last to the ground,
// and is the ground it is coming down on too steep to stand on?
// A flat battery means nothing turns the craft, and the run would give up half way down.
#include <math.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "res_int.h"
#include "resources.h"
#include "simint.h"

#define NLOOK 64        // moments looked at along the way down
#define TURN_S 15.0     // s of full wheel drain kept back for the turns
#define BRAKE_S 300.0   // s from the low point to the ground
#define TINY_DOWN 450.0 // s a tiny moon's straight-down landing takes
#define SLOPE_MAX 0.20  // tan: the flattest ground it can reach is steeper than this (~11 deg) = no landing (the starter lander's fixed legs stand to 14 deg: tests/test_audit_aulegs.c)

// Power made by the generators (always) and the panels (only in the sun).
static void made(const Craft *c, double *gen, double *panels) {
    int i;
    *gen = *panels = 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p)) continue;
        if (d->kind == PK_GENERATOR) *gen += (double)d->ecRate;
        else if (d->kind != PK_SOLAR) continue;
        else if (d->nodes & NODE_TOP) *panels += (double)d->ecRate;   // stack band: always a lit side
        else if (d->deployLen <= 0.0f) *panels += 0.3 * (double)d->ecRate;   // flat tile: as it happens to face
        else if (p->anim >= 1.0f && (p->state & PS_DEPLOYED)) *panels += 0.5 * (double)d->ecRate;
    }
}

static double sun_on(const Craft *c, const Orbit *o, double t) {
    Vec2d r, v;
    orbit_state_at(o, t, &r, &v);
    return res_sunlight(c->soi, v2d_add(body_pos(c->soi, t), r), t);
}

const char *ap_land_power(const World *w, const Craft *c, const Orbit *o, const LandAp *la) {
    double full, torque, ec, cap, gen, panels, T, dt, tDown;
    int i;
    if (c->rcsOn && res_rcs_torque_cap(c, 1.0) > 0.0) return NULL;   // the jets can turn it
    if (!res_powered(c)) return "BATTERY EMPTY";
    res_cmd_rates(c, &full, &torque);
    res_pool_get(c, PC_EC, &ec, &cap);
    made(c, &gen, &panels);
    if (la->sub == LD_BRAKE) T = TINY_DOWN;
    else if (!isfinite(o->period)) {   // an open path never comes round: to the low point, then down
        double tp = orbit_next_periapsis(o, w->time);
        T = (tp < 0.0 ? 0.0 : tp - w->time) + BRAKE_S;
    }
    else if (la->capsule) T = 300.0 + 0.1 * o->period;   // only until the air: it and the chutes do the rest
    else if (la->air == 2) T = 300.0 + 0.6 * o->period;
    else {
        double tb = w->time + 90.0, a;
        Vec2d r, v;
        // charging now, with a battery big enough for the night: it waits for the top of the orbit first
        if (o->e > 0.02 && gen + panels * sun_on(c, o, w->time) >= full * RES_CMD_IDLE_FRAC &&
            !(ec > 0.9 * cap && cap < full * RES_CMD_IDLE_FRAC * (600.0 + 0.6 * o->period)))
            tb = orbit_next_apoapsis(o, tb);
        orbit_state_at(o, tb, &r, &v);
        a = 0.5 * (v2d_len(r) + la->rLow);
        T = tb - w->time + 3.141592653589793 * sqrt(a * a * a / o->gm) + BRAKE_S;   // half an orbit down, then braking
    }
    tDown = o->rp < g_bodies[c->soi].radius ? orbit_time_to_radius(o, w->time, g_bodies[c->soi].radius, 0) : -1.0;
    if (tDown >= 0.0) T = fmin(T, tDown - w->time + 60.0);   // already falling: not long to go
    dt = T / NLOOK;
    for (i = 0; i < NLOOK; i++) {
        double net = gen + panels * sun_on(c, o, w->time + ((double)i + 0.5) * dt) - full * RES_CMD_IDLE_FRAC;
        ec = fmin(cap, ec + net * dt);
        if (net < 0.0 && ec < full * TURN_S) return "BATTERY TOO LOW";
    }
    return NULL;
}

// A craft already coming down slowly (the run takes over low and slow) lands within reach of where it
// is: if even the flattest ground it can drift to is steeper than a lander can stand, say so now.
// From orbit the place is not known yet (it depends on the burn), so nothing is asked there.
const char *ap_land_ground(const Craft *c, Vec2d r, Vec2d v, const LandAp *la) {
    const Body *b = &g_bodies[c->soi];
    double R = v2d_len(r), g = b->gm / (R * R), hb = (double)c->altitude, vh, reach, ang, best;
    if (la->air == 2 || la->capsule || !la->powered || !b->hasSurface) return NULL;
    vh = fabs(v2d_cross(r, v)) / R;
    if (hb > 4000.0 || vh > 40.0 || R - b->radius > 4000.0 + 1.2 * b->terrainAmp) return NULL;   // from orbit: not known yet
    reach = 0.2 * hb + 10.0 + vh * 1.2 * sqrt(2.0 * fmax(hb, 1.0) / fmax(g, 1e-3));
    ang = atan2(r.y, r.x);
    best = ap_site_rough(c->soi, ap_land_pick(c->soi, ang, reach, reach, fmax(3.0, reach / 30.0)));
    return best > SLOPE_MAX ? "GROUND TOO STEEP" : NULL;
}
