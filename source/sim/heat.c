// heat.c - q = K * sqrt(rho) * v^3 on each part's exposed fraction (frontal area w*w),
// ramped in from 800 to 1300 m/s so ordinary climbs do not cook the nose.
// dT/dt = (q*exposed*A - cool*(T - Tamb)) / heatCap. Heat shields have a much bigger
// heat capacity (ablative) as well as maxTemp 3400 K.
#include <math.h>
#include "heat.h"
#include "bodies.h"
#include "atmo.h"
#include "orbit.h"
#include "simint.h"

float g_heatK = 2.0e-2f;

#define HEAT_C 600.0          // J/(kg K)
#define SHIELD_CAP_MULT 8.0
#define COOL 40.0             // W/(m^2 K)
#define RAMP_V0 800.0
#define RAMP_V1 1300.0

// Ambient temperature (K) around craft c: its body's air / surface, Sun distance and side.
static double craft_ambient(const World *w, const Craft *c, double pfrac, int orbitAvg) {
    return heat_ambient(c->soi, body_pos(c->soi, w->time), c->pos, pfrac, orbitAvg);
}

double heat_sun_warn_radius(void) { return 20.0 * g_bodies[BODY_SUN].radius; }

// Heat exchange coefficient (W/m^2 K). Round the Sun a part trades heat by radiation, which grows
// steeply with temperature: sigma * (T + Ta) * (T^2 + Ta^2), never below the everyday value.
static double exchange(const Craft *c, double T, double tamb) {
    double h;
    if (c->soi != BODY_SUN) return COOL;
    h = 5.67e-8 * (T + tamb) * (T * T + tamb * tamb);
    return h > COOL ? h : COOL;
}

static void burn_up(World *w, int ci, Part *p, double size) {
    Craft *c = &w->crafts[ci];
    p->state |= PS_DESTROYED;
    c->needSplit = 1;
    world_push_event(w, EV_BURNUP, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, (float)size, ci, p->def);
}

// On rails round the Sun: follow the path in short steps, so a fast pass at high warp still cooks.
#define SUN_STEPS 16
static void sun_rails(World *w, int ci, double dt) {
    Craft *c = &w->crafts[ci];
    int s, i;
    for (s = 0; s < SUN_STEPS; s++) {
        Vec2d r = v2d_sub(c->pos, body_pos(BODY_SUN, w->time)), v;
        double tamb, h = dt / SUN_STEPS;
        if (c->onRails) orbit_state_at(&c->orbit, w->time - dt + h * (s + 0.5), &r, &v);
        tamb = heat_ambient(BODY_SUN, v2d(0.0, 0.0), r, 0.0, 0);
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            const PartDef *d = &g_parts[p->def];
            double pw = (double)part_w(p), ph = (double)part_h(p), T = (double)p->temp;
            double cap = (double)part_dry(p) * HEAT_C * (d->kind == PK_HEATSHIELD ? SHIELD_CAP_MULT : 1.0);
            if (!part_alive(p)) continue;
            if (cap < 1000.0) cap = 1000.0;
            T = tamb + (T - tamb) * exp(-exchange(c, T, tamb) * (pw * pw + pw * ph) / cap * h);
            p->temp = (float)T;
            p->heatFlux = 0.0f;
            if (T > (double)d->maxTemp) {
                if (c->cheat & CHEAT_HEAT) p->temp = d->maxTemp;   // debug NO HEAT DAMAGE: holds at the limit
                else burn_up(w, ci, p, pw > ph ? pw : ph);
            }
        }
    }
}

void heat_cool_rails(World *w, int ci, double dt) {
    Craft *c = &w->crafts[ci];
    double tamb, pfrac = 0.0;   // rails runs above the air: pfrac 0 (a parked craft sits in it)
    int i;
    if (dt <= 0.0) return;
    if (c->soi == BODY_SUN && (!c->onRails || c->orbit.rp < 2.0 * heat_sun_warn_radius())) {
        sun_rails(w, ci, dt);
        return;
    }
    if (c->parked) {
        Vec2d rel = v2d_sub(c->pos, body_pos(c->soi, w->time));
        pfrac = atmo_pressure_frac(c->soi, v2d_len(rel) - g_bodies[c->soi].radius);
    }
    tamb = craft_ambient(w, c, pfrac, dt > 60.0 && !c->parked);
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        double cap = (double)part_dry(p) * HEAT_C * (d->kind == PK_HEATSHIELD ? SHIELD_CAP_MULT : 1.0);
        double k, pw = (double)part_w(p), ph = (double)part_h(p);   // own size (resized tanks)
        if (!part_alive(p)) continue;
        if (cap < 1000.0) cap = 1000.0;
        k = COOL * (pw * pw + pw * ph) / cap;
        p->temp = (float)(tamb + ((double)p->temp - tamb) * exp(-k * dt));
        p->heatFlux = 0.0f;
    }
}

void heat_step(World *w, int ci, double speed, double rho, double pfrac, double dt) {
    Craft *c = &w->crafts[ci];
    double tamb = craft_ambient(w, c, pfrac, 0), q = 0.0, ramp;
    int i;
    if (rho > 0.0 && speed > RAMP_V0) {
        ramp = (speed - RAMP_V0) / (RAMP_V1 - RAMP_V0);
        if (ramp > 1.0) ramp = 1.0;
        q = (double)g_heatK * sqrt(rho) * speed * speed * speed * ramp;
    }
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        double pw = (double)part_w(p), ph = (double)part_h(p);   // own size (resized tanks)
        double area = pw * pw, cap, in, out;
        if (!part_alive(p)) continue;
        in = (p->state & PS_SHIELDED) ? 0.0 : q * (double)p->exposed;
        p->heatFlux = (float)in;
        cap = (double)part_dry(p) * HEAT_C * (d->kind == PK_HEATSHIELD ? SHIELD_CAP_MULT : 1.0);
        if (cap < 1000.0) cap = 1000.0;
        out = exchange(c, (double)p->temp, tamb) * (area + pw * ph) * ((double)p->temp - tamb);
        p->temp += (float)((in * area - out) * dt / cap);
        if (p->temp < 3.0f) p->temp = 3.0f;
        if (p->temp > d->maxTemp) {
            if (c->cheat & CHEAT_HEAT) p->temp = d->maxTemp;   // debug NO HEAT DAMAGE: holds at the limit
            else burn_up(w, ci, p, pw > ph ? pw : ph);
        }
    }
}
