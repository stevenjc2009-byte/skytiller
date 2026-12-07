// heat.c - q = K * sqrt(rho) * v^3 on each part's exposed fraction (frontal area w*w),
// ramped in from 800 to 1300 m/s so ordinary climbs do not cook the nose.
// cap dT/dt = q*exposed*A_front + equipment heat - h*A*(T - Tamb), advanced with the exact solution
// (heat_relax.c) so any step length, from one physics frame to a 60 s warp step, is stable and gives
// the same temperature. Heat shields have a much bigger heat capacity (ablative) and maxTemp 3400 K.
// Equipment heat, radiators and the thermostat live in heat_equip.c.
#include <math.h>
#include "heat_int.h"
#include "heat_relax.h"
#include "bodies.h"
#include "atmo.h"
#include "orbit.h"
#include "simint.h"

float g_heatK = 2.0e-2f;

#define RAMP_V0 800.0
#define RAMP_V1 1300.0

// Ambient temperature (K) around craft c: its body's air / surface, Sun distance and side.
static double craft_ambient(const World *w, const Craft *c, double pfrac, int orbitAvg) {
    return heat_ambient(c->soi, body_pos(c->soi, w->time), c->pos, pfrac, orbitAvg);
}

double heat_sun_warn_radius(void) { return 20.0 * g_bodies[BODY_SUN].radius; }

int event_is_blast(EventType t) { return t == EV_EXPLODE || t == EV_BURNUP; }

// A part past maxTemp blows up: EV_BURNUP is an explosion-class event (event_is_blast): fireball and
// sparks (fx_sim.c), camera shake (flight.c), boom (flight_snd_logic.c). death_why.c and the "PART
// BURNED UP" notice still key on the type.
static void burn_up(World *w, int ci, Part *p, double size) {
    Craft *c = &w->crafts[ci];
    p->state |= PS_DESTROYED;
    c->needSplit = 1;
    world_push_event(w, EV_BURNUP, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, (float)size, ci, p->def);
}

// One part over dt seconds, exact for the whole step: relaxes under qExt (W, re-entry) plus the
// equipment heat it makes, cooled by the spare radiators. Equipment that reaches its trip
// temperature during the step stops making heat from there on (thermostat, heat_equip_hot) and its
// kind is marked TOO HOT, so a long step cannot carry it past maxTemp. rad: Sun radiation law.
static double part_advance(Craft *c, const Part *p, const Equip *e, double tamb, double qExt, int rad, double dt) {
    double A = heat_part_area(p), cap = heat_part_cap(p), qEq = heat_equip_w(e, p);
    double hmin = COOL + heat_equip_g(e, p) / A, T0 = (double)p->temp, T1;
    T1 = heat_relax(T0, tamb, qExt + qEq, A, cap, hmin, rad, dt);
    if (T1 != T1) T1 = tamb;
    if (qEq > 0.0 && T1 > heat_trip_temp(p)) {
        double tr = heat_trip_temp(p), t = heat_relax_reach(T0, tr, tamb, qExt + qEq, A, cap, hmin, rad, dt);
        T1 = heat_relax(T0 > tr ? T0 : tr, tamb, qExt, A, cap, hmin, rad, dt - t);
        if (T1 != T1) T1 = tamb;
        heat_equip_trip(c, g_parts[p->def].kind);
    }
    return T1;
}

// Over maxTemp: burn up (or, with the NO HEAT DAMAGE cheat, hold at the limit).
static void check_burn(World *w, int ci, Part *p) {
    Craft *c = &w->crafts[ci];
    const PartDef *d = &g_parts[p->def];
    if (!(p->temp > d->maxTemp)) return;
    if (c->cheat & CHEAT_HEAT) p->temp = d->maxTemp;
    else {
        double pw = (double)part_w(p), ph = (double)part_h(p);
        burn_up(w, ci, p, pw > ph ? pw : ph);
    }
}

// On rails round the Sun: follow the path in short steps, so a fast pass at high warp still cooks.
#define SUN_STEPS 16
static void sun_rails(World *w, int ci, double dt) {
    Craft *c = &w->crafts[ci];
    int s, i;
    for (s = 0; s < SUN_STEPS; s++) {
        Vec2d r = v2d_sub(c->pos, body_pos(BODY_SUN, w->time)), v;
        double tamb, h = dt / SUN_STEPS;
        Equip eq;
        if (c->onRails) orbit_state_at(&c->orbit, w->time - dt + h * (s + 0.5), &r, &v);
        tamb = heat_ambient(BODY_SUN, v2d(0.0, 0.0), r, 0.0, 0);
        heat_equip_begin(c, &eq);   // working equipment heats here too (and a burnt radiator stops cooling it)
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            if (!part_alive(p)) continue;
            p->temp = (float)part_advance(c, p, &eq, tamb, 0.0, 1, h);
            p->heatFlux = 0.0f;
            check_burn(w, ci, p);
        }
    }
}

// On rails round a body the step can span sun and shadow: the outside temperature is read at up to
// RAIL_SAMPLES points of the path, and each part takes the average its own time constant gives them
// (ambient_eff, exact for a piecewise-constant outside). From one whole orbit up, the orbit average
// (heat_ambient orbitAvg) stands in. So the answer no longer jumps when the step passes some length.
#define RAIL_SAMPLES 24

// How many outside temperatures (1..RAIL_SAMPLES) were read into ta[] for the step of dt seconds that ends now.
static int rail_ambient(const World *w, const Craft *c, double dt, double *ta) {
    double per = c->orbit.period, h;
    int n, m;
    if (!c->onRails || !(c->orbit.gm > 0.0) || !(c->orbit.p > 0.0) || !isfinite(per) || !(per > 0.0)) {
        ta[0] = craft_ambient(w, c, 0.0, dt > 60.0);   // no closed orbit to walk: the old rule (long step = average)
        return 1;
    }
    ta[0] = craft_ambient(w, c, 0.0, dt >= per);   // at the end of the step (callers have moved the craft)
    if (dt >= per) return 1;
    h = per / RAIL_SAMPLES;
    n = (int)ceil(dt / h);
    if (n <= 1) return 1;
    if (n > RAIL_SAMPLES) n = RAIL_SAMPLES;
    for (m = 0; m < n; m++) {
        double t = w->time - dt + dt * ((double)m + 0.5) / (double)n;
        Vec2d r, v;
        orbit_state_at(&c->orbit, t, &r, &v);
        ta[m] = heat_ambient(c->soi, body_pos(c->soi, t), v2d_add(body_pos(c->soi, t), r), 0.0, 0);
    }
    return n;
}

// Outside temperature a part with time constant 1/k takes from the n samples (equal-length pieces).
static double ambient_eff(const double *ta, int n, double k, double h) {
    double g = exp(-k * h), s = 0.0, sum = 0.0;
    int j;
    for (j = 0; j < n; j++) { s = s * g + ta[j]; sum = sum * g + 1.0; }
    return s / sum;
}

void heat_cool_rails(World *w, int ci, double dt) {
    Craft *c = &w->crafts[ci];
    double ta[RAIL_SAMPLES], pfrac = 0.0;   // rails runs above the air: pfrac 0 (a parked craft sits in it)
    Equip eq;
    int i, n = 1;
    if (dt <= 0.0) return;
    if (c->soi == BODY_SUN && (!c->onRails || c->orbit.rp < 2.0 * heat_sun_warn_radius())) {
        sun_rails(w, ci, dt);
        return;
    }
    if (c->parked) {   // the pad's place is parkRel (body-relative): c->pos is still one move behind w->time
        pfrac = atmo_pressure_frac(c->soi, v2d_len(c->parkRel) - g_bodies[c->soi].radius);
        ta[0] = heat_ambient(c->soi, body_pos(c->soi, w->time), v2d_add(body_pos(c->soi, w->time), c->parkRel), pfrac, 0);
    } else {           // on rails: callers update c->pos to w->time first, so pos and body_pos match
        n = rail_ambient(w, c, dt, ta);
    }
    heat_equip_begin(c, &eq);
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        double tamb = ta[0];
        if (!part_alive(p)) continue;
        if (n > 1) tamb = ambient_eff(ta, n, (heat_part_area(p) * COOL + heat_equip_g(&eq, p)) / heat_part_cap(p), dt / (double)n);
        p->temp = (float)part_advance(c, p, &eq, tamb, 0.0, 0, dt);   // exact, any dt
        p->heatFlux = 0.0f;
        check_burn(w, ci, p);
    }
}

void heat_step(World *w, int ci, double speed, double rho, double pfrac, double dt) {
    Craft *c = &w->crafts[ci];
    double tamb = craft_ambient(w, c, pfrac, 0), q = 0.0, ramp;
    int i, rad = c->soi == BODY_SUN;
    Equip eq;
    heat_equip_begin(c, &eq);
    if (rho > 0.0 && speed > RAMP_V0) {
        ramp = (speed - RAMP_V0) / (RAMP_V1 - RAMP_V0);
        if (ramp > 1.0) ramp = 1.0;
        q = (double)g_heatK * sqrt(rho) * speed * speed * speed * ramp;
    }
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        double pw = (double)part_w(p), in;
        if (!part_alive(p)) continue;
        in = (p->state & PS_SHIELDED) ? 0.0 : q * (double)p->exposed;
        p->heatFlux = (float)in;
        p->temp = (float)part_advance(c, p, &eq, tamb, in * pw * pw, rad, dt);
        if (p->temp < 3.0f) p->temp = 3.0f;
        check_burn(w, ci, p);
    }
}
