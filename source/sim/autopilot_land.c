// autopilot_land.c - "LAND HERE" (debug autopilot): from orbit to the ground of the body the
// craft is at. This file: can it land, the de-orbit burn and the coast to the braking point.
// Bodies do not turn and the air stands still, so speed about the body is ground speed.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "atmo.h"
#include "bodies.h"
#include "res_int.h"
#include "simint.h"
#include "terrain.h"

#define WMIN 90.0          // s: least wait before the burn (time to turn)
#define NSCAN 48           // burn times looked at round one orbit (thick air: where it comes down matters)
#define V_AIR 600.0        // m/s left for the air after braking, thick air without a shield
#define CHUTE_V 9.0        // m/s: fastest touchdown on chutes alone
#define TWR_MIN 1.35       // thrust to weight on the ground needed (with the air there pressing on the engine)

// Share of its vacuum thrust an engine of that exhaust speed keeps in the air at the ground.
static double ground_thrust(const Craft *c, double ve, double pfrac) {
    double best = 1e9, share = 1.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const PartDef *d = &g_parts[c->parts[i].def];
        double off = fabs((double)d->ispVac * 9.80665 - ve);
        if (!part_alive(&c->parts[i]) || d->kind != PK_ENGINE || off >= best) continue;
        best = off;
        share = ((double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac) / (double)d->ispVac;
    }
    return share;
}

// Acceleration (m/s^2) the engines give at the ground (air pressure share pfrac): the lit ones, or
// with none lit yet the next stage's, which the run fires when it wants thrust.
static double land_accel(const Craft *c, double pfrac) {
    double lit = 0.0, next = 0.0;
    int i, s = c->nextStage, any = 0;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_ENGINE && c->parts[i].stage == s) any = 1;
    if (!any) s++;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float fu, cap;
        double f;
        if (!part_alive(p) || d->kind != PK_ENGINE || d->ion || d->jetMach > 0.0f) continue;
        craft_fuel_group(c, i, &fu, &cap);
        if (fu <= 0.0f) continue;
        f = (double)d->thrust * ((double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac) / (double)d->ispVac;
        if ((p->state & PS_ACTIVE) && !(p->state & PS_FLAMEOUT)) lit += f;
        else if (p->stage == s) next += f;
    }
    return c->mass > 0.0f ? (lit > 0.0 ? lit : next) / (double)c->mass : 0.0;
}

static int has_engine(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        float fu, cap;
        const PartDef *d = &g_parts[c->parts[i].def];
        if (!part_alive(&c->parts[i]) || d->kind != PK_ENGINE || d->ion || d->jetMach > 0.0f) continue;
        craft_fuel_group(c, i, &fu, &cap);
        if (fu > 0.0f) return 1;
    }
    return 0;
}

// Widest alive heat shield, or -1.
static int find_shield(const Craft *c) {
    int i, b = -1;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_HEATSHIELD &&
            (b < 0 || g_parts[c->parts[i].def].w > g_parts[c->parts[b].def].w)) b = i;
    return b;
}

// Anything in line below the shield? (it must go before the shield can meet the air)
int ap_land_shield_covered(const Craft *c) {
    int i, s = find_shield(c);
    if (s < 0) return 0;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && c->parts[i].y < c->parts[s].y - 0.05f &&
            fabsf(c->parts[i].x - c->parts[s].x) < part_w(&c->parts[s])) return 1;
    return 0;
}

// Chute area and mass of what is at or above height yMin (local).
static void chute_load(const Craft *c, float yMin, double *area, double *mass) {
    int i;
    *area = *mass = 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p) || p->y < yMin) continue;
        *mass += (double)part_mass(p);
        if (d->kind == PK_CHUTE && !d->drogue) *area += (double)d->area;
    }
}

// Speed at which chutes of that area bring that mass down near the ground.
static double chute_speed(const Body *b, double area, double mass) {
    if (area <= 0.0 || b->rho0 <= 0.0) return 1e9;
    return sqrt(2.0 * mass * b->gm / (b->radius * b->radius) / (b->rho0 * area));
}

// Backward burn (m/s) at radius r, speed v (along the path, vt across the radius) that brings the
// low point down to rLow. 0 = it is there already.
static double lower_dv(double gm, double r, Vec2d vel, Vec2d pos, double rLow) {
    double lo = 0.0, hi = 0.999, v = v2d_len(vel);
    int i;
    for (i = 0; i < 40; i++) {
        double k = 0.5 * (lo + hi), s = 1.0 - k, eps = 0.5 * s * s * v * v - gm / r;
        double h = s * v2d_cross(pos, vel), e, rp;
        if (eps >= 0.0) { lo = k; continue; }
        e = sqrt(fmax(0.0, 1.0 + 2.0 * eps * h * h / (gm * gm)));
        rp = h * h / gm / (1.0 + e);
        if (rp > rLow) lo = k; else hi = k;
    }
    return hi * v;
}

// Where a craft that meets the air at state (r, v) comes down: angle on the ground.
static double air_path(const LandAp *la, int body, Vec2d r, Vec2d v) {
    const Body *b = &g_bodies[body];
    int i;
    for (i = 0; i < 1500; i++) {
        double R = v2d_len(r), h = R - b->radius, sp = v2d_len(v), dt = h > 0.6 * b->atmoHeight ? 2.0 : 1.0;
        double k = h < b->atmoHeight ? 0.5 * b->rho0 * exp(-h / b->scaleH) * sp * la->cda : 0.0;
        if (h < 300.0 || (sp < 120.0 && h < 0.5 * b->atmoHeight)) break;
        v = v2d_sub(v, v2d_scale(r, b->gm / (R * R * R) * dt));
        v = v2d_scale(v, 1.0 / (1.0 + k * dt));
        r = v2d_add(r, v2d_scale(v, dt));
    }
    return atan2(r.y, r.x);
}

static int dry_flat(int body, double ang, double half) {
    double s, R = g_bodies[body].radius;
    int i;
    for (i = -2; i <= 2; i++) {
        double a = ang + (double)i * 0.5 * half / R;
        if (terrain_sea_at(body, a)) return 0;
        terrain_height_slope(body, a, &s);
        if (half < 100.0 && fabs(s) / R > 0.1) return 0;
    }
    return 1;
}

// How rough the ground is under a craft's feet at angle a: the steepest slope (tan) over +-6 m.
double ap_site_rough(int body, double a) {
    double R = g_bodies[body].radius, s, m = 0.0, hMin = 1e9, hMax = -1e9;
    int i;
    for (i = -1; i <= 1; i++) {
        double h = terrain_height_slope(body, a + (double)i * 6.0 / R, &s);
        if (h < hMin) hMin = h;
        if (h > hMax) hMax = h;
        m = fmax(m, fabs(s) / R);
    }
    return fmax(m, (hMax - hMin) / 12.0);
}

double ap_land_pick(int body, double ang, double ahead, double back, double step) {
    double best = 1e9, bestA = ang, R = g_bodies[body].radius, x;
    for (x = -back; x <= ahead; x += step) {
        double a = ang + x / R, m = ap_site_rough(body, a);
        m += 0.02 * fabs(x - 0.5 * (ahead - back)) / (ahead + back + 1.0);
        if (terrain_sea_at(body, a)) m += 10.0;
        if (m < best) { best = m; bestA = a; }
    }
    return bestA;
}

// The checks of ap_start_land. NULL = can land; fills la and *dvNeed.
static const char *land_why(const Craft *c, const Body *b, const Orbit *o, double r, Vec2d vel, Vec2d pos, LandAp *la) {
    double g = b->gm / (b->radius * b->radius), area, mass, dvDe, vLow, need, safe = b->radius + 1.2 * b->terrainAmp + 500.0, have, dv = 0.0;
    int sh = find_shield(c), i, engine = has_engine(c), direct;
    double pGround = b->atmoHeight > 0.0 ? atmo_pressure_frac(c->soi, 0.0) : 0.0;
    TransferStages st;
    if (!b->hasSurface) return "NO SURFACE TO LAND ON";
    la->air = b->atmoHeight <= 0.0 ? 0 : b->rho0 < 0.1 ? 1 : 2;
    la->rLow = safe;
    direct = o->rp < safe;   // already coming down
    if (o->e >= 1.0 && !direct) return "NOT IN ORBIT";
    chute_load(c, -1e9f, &area, &mass);
    if (la->air == 2) {
        float w = 0.0f;
        double vOrb = sqrt(b->gm / b->radius);
        if (sh >= 0 && vOrb > 900.0) {   // the shield takes the heat: only what is above it goes down
            chute_load(c, c->parts[sh].y - 0.3f, &area, &mass);
            la->capsule = 1;
            if (chute_speed(b, area, mass) > CHUTE_V) return area > 0.0 ? "NEEDS MORE PARACHUTES" : "NEEDS PARACHUTES";
            w = part_w(&c->parts[sh]);
            la->rLow = b->radius + 0.3 * b->atmoHeight;
            la->vKeep = 0.0;
        } else {
            la->rLow = b->radius + b->atmoHeight;
            la->vKeep = V_AIR;
            for (i = 0; i < c->nparts; i++) w = fmaxf(w, part_w(&c->parts[i]));
        }
        la->cda = 0.9 * (double)(w * w) / mass;
        direct = o->rp < la->rLow && r < b->radius + b->atmoHeight;
    }
    la->powered = engine && !la->capsule;
    if (!engine && !(la->capsule && direct)) return "NO ENGINE WITH FUEL";
    dvDe = direct || o->rp <= la->rLow ? 0.0 : lower_dv(b->gm, r, vel, pos, la->rLow);
    vLow = sqrt(2.0 * b->gm * (1.0 / la->rLow - 1.0 / (o->e < 1.0 ? fmax(r, la->rLow) + la->rLow : 2.0 * la->rLow)));
    if (la->capsule) need = 1.15 * dvDe;
    else if (la->air == 2)
        need = dvDe + 1.3 * fmax(0.0, vLow - V_AIR) + (chute_speed(b, area, mass) < CHUTE_V ? 0.0 : 450.0);
    else {
        double drop = la->rLow - b->radius + 0.4 * b->terrainAmp;
        need = dvDe + 1.12 * vLow + 1.25 * sqrt(2.0 * b->gm * (1.0 / b->radius - 1.0 / (b->radius + drop))) + 15.0;
        if (direct) need = fmin(need, 1.2 * sqrt(v2d_len2(vel) + 2.0 * g * fmax(0.0, r - b->radius)) + 15.0);
    }
    have = transfer_dv_have(c);
    if (have < need) return la->air == 2 && !la->capsule && sh < 0 && have >= dvDe + 100.0 ? "NEEDS A HEAT SHIELD OR FUEL" : "NOT ENOUGH FUEL";
    if (!la->capsule) {
        transfer_stages(c, &st);
        for (i = 0; i < st.n && dv < need; i++) {
            if (st.mdot[i] <= 0.0 || st.dv[i] < 1.0) continue;
            if (dv + st.dv[i] >= need * 0.5 && st.mdot[i] * st.ve[i] * ground_thrust(c, st.ve[i], pGround) / st.m0[i] < TWR_MIN * g)
                return "NOT ENOUGH THRUST";
            dv += st.dv[i];
        }
    }
    if (direct && la->powered) {   // coming down already: is there room to stop?
        double a = land_accel(c, pGround), v = v2d_len(vel);
        if (a > 0.0 && v * v / (2.0 * fmax(0.2, a - g)) > 0.9 * fmax((double)c->altitude - (double)c->halfExtent, 1.0) + (la->air == 2 ? 1e6 : fabs(v2d_cross(pos, vel)) / r * v / fmax(a, 0.2)))
            return "TOO LOW AND TOO FAST";
    }
    return NULL;
}

int ap_start_land(Autopilot *ap, const World *w) {
    const Craft *c;
    const char *why;
    LandAp *la = &ap->la;
    Orbit o;
    Vec2d r, v;
    memset(ap, 0, sizeof *ap);
    la->on = 1;
    ap->target = ap->legTarget = -1;
    ap->tStart = ap->tLast = w->time;
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].kind != CRAFT_ROCKET) {
        ap_abort(ap, "NO ROCKET");
        return 0;
    }
    c = &w->crafts[w->active];
    if ((why = ap_turned_why(c, 1)) != NULL) { ap_abort(ap, why); return 0; }
    ap->craftUid = c->uid;
    ap->lastSoi = c->soi;
    ap->target = ap->legTarget = c->soi;
    ap->tStage = -1e9;
    if (c->grounded || c->parked) { ap_abort(ap, "ALREADY DOWN"); return 0; }
    ap_rel(w, c, &r, &v);
    if (!ap_orbit(w, c, &o)) { ap_abort(ap, "NOT IN ORBIT"); return 0; }
    why = land_why(c, &g_bodies[c->soi], &o, v2d_len(r), v, r, la);
    if (why) { ap_abort(ap, why); return 0; }
    la->bestCost = 1e30;
    la->sub = o.rp <= la->rLow + 50.0 ? LD_COAST : LD_PLAN;
    if (la->air == 0 && g_bodies[c->soi].gm / (la->rLow * la->rLow) < 0.1) la->sub = LD_BRAKE;   // a tiny moon: stop and go straight down
    why = ap_land_ground(c, r, v, la);
    if (why) { ap_abort(ap, why); return 0; }
    why = ap_land_power(w, c, &o, la);
    if (why) { ap_abort(ap, why); return 0; }
    ap_set_phase(ap, w, AP_LAND);
    return 1;
}

// Seconds it can wait before the batteries get too low for the way down (far off: they charge).
static double power_secs(const Craft *c, double period) {
    double net = (double)(c->ecOut - c->ecIn), ec, cap;
    res_pool_get(c, PC_EC, &ec, &cap);
    if (net <= 0.0 && ec > 0.9 * cap && c->ecOut > 0.0f && cap / (double)c->ecOut < 600.0 + 0.6 * period) return 0.0;   // too small for the night: go in the sun
    return net > 0.0 ? ec / (double)c->ecOut - 600.0 - 0.6 * period : 1e18;   // the drain in full shade: panels half lit now may go dark
}

// One burn time a frame. Thick air: every time round the orbit, dry land under the end of the path
// wanted. Without: the top of the orbit (the cheapest place), or at once on a round one.
static void plan(Autopilot *ap, const World *w, const Craft *c, ApControl *k) {
    LandAp *la = &ap->la;
    const Body *b = &g_bodies[c->soi];
    Orbit o, o1;
    Vec2d r, v;
    double t, dv, cost, tA, tPow;
    snprintf(k->status, sizeof k->status, "PLANNING LANDING");
    if (!ap_orbit(w, c, &o)) { ap_abort(ap, "NOT IN ORBIT"); return; }
    tPow = power_secs(c, o.period);
    if (la->air < 2) {
        tA = o.e > 0.02 ? orbit_next_apoapsis(&o, w->time + WMIN) : w->time + WMIN;
        if (tA - w->time > tPow) tA = w->time + WMIN;
        orbit_state_at(&o, tA, &r, &v);
        la->bestT = tA;
        la->bestDv = lower_dv(o.gm, v2d_len(r), v, r, la->rLow);
        la->scan = NSCAN;
    } else {
        t = w->time + WMIN + o.period * (double)la->scan / (double)NSCAN;
        orbit_state_at(&o, t, &r, &v);
        dv = lower_dv(o.gm, v2d_len(r), v, r, la->rLow);
        v = v2d_scale(v, 1.0 - dv / v2d_len(v));
        cost = dv + 0.005 * (t - w->time) + (t - w->time > tPow ? 2e6 : 0.0);
        if (orbit_from_state(&o1, c->soi, o.gm, r, v, t) == 0) {
            double ang;
            if (la->capsule) tA = orbit_time_to_radius(&o1, t, b->radius + b->atmoHeight, 0);
            else tA = orbit_next_periapsis(&o1, t);
            if (tA < 0.0) tA = t;
            orbit_state_at(&o1, tA, &r, &v);
            if (!la->capsule) v = v2d_scale(v2d_norm(v), fmin(v2d_len(v), V_AIR));
            ang = air_path(la, c->soi, r, v);
            if (!dry_flat(c->soi, ang, 3000.0)) cost += 1e6;
        } else cost += 1e9;
        if (cost < la->bestCost) { la->bestCost = cost; la->bestT = t; la->bestDv = dv; }
        la->scan++;
    }
    if (la->scan < NSCAN) return;
    la->tBurn = la->bestT;
    ap->tm = transfer_burn_time(c, la->bestDv);
    if (!isfinite(ap->tm)) { ap_abort(ap, "NOT ENOUGH FUEL"); return; }
    orbit_state_at(&o, la->tBurn, &r, &v);
    ap->dvWant = v2d_scale(v2d_norm(v), -la->bestDv);
    ap->dvPlanned = la->bestDv;
    ap->burning = 0;
    la->sub = LD_BURN;
}

static void burn(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    LandAp *la = &ap->la;
    Vec2d rem = v2d_sub(ap->dvWant, ap->dvDone);
    Orbit o;
    double n, tLeft = la->tBurn - 0.5 * ap->tm - w->time, off;
    char tt[16];
    if (!ap->burning) {
        ap->dvDone = v2d(0.0, 0.0);
        rem = ap->dvWant;
        if (tLeft > AP_POINT_LEAD) {
            if (tLeft > 2.0 * WMIN && ap_orbit(w, c, &o) && tLeft > power_secs(c, o.period)) { la->scan = 0; la->bestCost = 1e30; la->sub = LD_PLAN; return; }   // sooner
            tr_fmt_time(tt, (int)sizeof tt, tLeft);
            snprintf(k->status, sizeof k->status, "WAITING FOR BURN %s", tt);
            k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
            if (k->warp > WORLD_PHYS_WARP_MAX) return;   // on rails: the nose cannot turn
            ap_steer(c, ap_heading_of(rem), 0.0, k);
            return;
        }
        snprintf(k->status, sizeof k->status, "TURNING FOR BURN");
        ap_steer(c, ap_heading_of(rem), 0.0, k);
        k->warp = ap_warp_for(dt, tLeft, 0);
        if (tLeft <= 0.0 && ap_off(c, rem) < 0.06) ap->burning = 1;
        else if (tLeft < -120.0) { la->scan = 0; la->bestCost = 1e30; la->sub = LD_PLAN; }
        return;
    }
    n = v2d_len(rem);
    snprintf(k->status, sizeof k->status, "LEAVING ORBIT");
    if (n < 0.02 || v2d_dot(rem, ap->dvWant) <= 0.0) {
        k->throttle = 0.0f;
        ap->burning = 0;
        la->sub = LD_COAST;
        return;
    }
    ap_steer(c, ap_heading_of(rem), 1.0, k);
    off = ap_off(c, rem);
    if (off < 0.05 || (n < 0.5 && off < 0.15)) k->throttle = (float)ap_throttle_for(c, n, w->time - ap->tLast);
}

// Wait for the braking point (or the top of the air), tail first.
static void coast(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    LandAp *la = &ap->la;
    const Body *b = &g_bodies[c->soi];
    Orbit o;
    Vec2d r, v;
    double tGo = 0.0, tb, a = ap_accel(c), R, vr;
    ap_rel(w, c, &r, &v);
    R = v2d_len(r);
    vr = v2d_dot(r, v) / R;
    if (!ap_orbit(w, c, &o)) { la->sub = LD_BRAKE; return; }
    if (la->capsule) {   // the burned-out stages go just before the air
        double tA = R > b->radius + b->atmoHeight ? orbit_time_to_radius(&o, w->time, b->radius + b->atmoHeight, 0) : w->time;
        tGo = tA - w->time - 60.0;
        if (tA < 0.0) { la->scan = 0; la->bestCost = 1e30; la->sub = LD_PLAN; return; }
        if (tGo <= 0.0) { la->sub = LD_ENTRY; return; }
    } else {
        double vEnd = la->vKeep;
        if (a <= 0.0) a = 5.0;
        tb = fmax(0.0, v2d_len(v) - vEnd) / a;
        if (o.rp > b->radius + 0.3 * b->terrainAmp && (R > o.rp + 30.0 || vr < 0.0) && vr <= 0.5 * v2d_len(v)) {
            tGo = orbit_next_periapsis(&o, w->time) - w->time - 0.6 * tb;
            if (tGo > 0.75 * o.period && vr > -0.02 * v2d_len(v)) tGo = 0.0;   // just past the low point
        } else {   // on the way into the ground: start where stopping still fits
            double sp2 = v2d_len2(v), hStop = fmax(sp2 / (2.0 * 0.45 * a), 200.0);
            double rs = fmin(b->radius + fmax(la->rLow - b->radius, hStop), R - 1.0);
            tGo = vr > 0.0 && o.e < 1.0 ? orbit_next_apoapsis(&o, w->time) - w->time : (R - rs) < 2.0 ? 0.0 : orbit_time_to_radius(&o, w->time, rs, 0) - w->time;
            if (R <= b->radius + fmax(la->rLow - b->radius, hStop) && vr <= 0.0) tGo = 0.0;
        }
        if (tGo <= 0.0) { la->sub = LD_BRAKE; return; }
    }
    snprintf(k->status, sizeof k->status, "COASTING DOWN");
    if (tGo > 60.0) {
        k->warp = ap_warp_for(dt, tGo - 60.0, R > transfer_safe_radius(c->soi) + 500.0);   // rails end at the air: stay clear of the edge
        if (k->warp > WORLD_PHYS_WARP_MAX) return;
    }
    ap_steer(c, ap_heading_of(v2d_scale(v, -1.0)), 0.0, k);
    if (tGo <= 60.0) k->warp = ap_warp_for(dt, tGo, 0);
}

void ap_land(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    LandAp *la = &ap->la;
    if (w->time - ap->tStart > 6.0e6 || c->soi != ap->target) { ap_abort(ap, "LEFT THE PLANET"); return; }
    switch ((LandSub)la->sub) {
    case LD_PLAN: plan(ap, w, c, k); break;
    case LD_BURN: burn(ap, w, c, dt, k); break;
    case LD_COAST: coast(ap, w, c, dt, k); break;
    default: ap_land_down(ap, w, c, dt, k); break;
    }
}
