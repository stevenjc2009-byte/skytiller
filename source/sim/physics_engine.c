// physics_engine.c - engines: constant mass flow mdot = Fvac / (IspVac * g0), thrust =
// mdot * Isp(p) * g0 (Isp blends vacuum -> sea level with pressure). Liquid engines draw
// proportionally from every tank of their fuel group. Gimbal deflects thrust to turn the craft.
// SRBs: once lit (PS_ACTIVE) full thrust from their own Part.fuel, ignoring the throttle,
// until empty (PS_FLAMEOUT); they cannot be stopped.
// Ion engines (PartDef.ion): thrust = mdot * Isp * g0 like the others, but the propellant is the
// craft-wide gas pool (PC_GAS) and every burning second draws EC (-ecRate at full throttle) from
// the battery pool. Short of either, the engine runs at the share it can feed; below 2% of what
// was asked it counts as stopped (PS_FLAMEOUT + RES_WHY_ION_SHIFT code, the flight HUD says why).
// Jets (jetMach > 0, jet.c): the throttle sets a spool target (Part.anim) the engine follows over
// a few seconds; thrust and fuel flow = rated * spool * the air factor (0 in vacuum / too fast).
#include <math.h>
#include "physics.h"
#include "res_int.h"
#include "jet.h"
#include "simint.h"
#include "crossfeed.h"

// One ion engine for dt: returns the share of the wanted throttle it could feed (0..1) and
// takes the gas and EC it used from the pools. *why gets RES_WHY_NO_POWER / RES_WHY_NO_GAS.
static double ion_feed(Craft *c, const PartDef *d, double dt, double *why) {
    double thr = (double)c->throttle, mdot, gasNeed, ecNeed, gas, gasCap, ec, ecCap, frac = 1.0;
    if (thr <= 0.0 || dt <= 0.0) return 0.0;
    mdot = (double)d->thrust / ((double)d->ispVac * SIM_G0);
    gasNeed = mdot * thr * dt;
    ecNeed = -(double)d->ecRate * thr * dt;
    res_pool_get(c, PC_GAS, &gas, &gasCap);
    res_pool_get(c, PC_EC, &ec, &ecCap);
    if (gasNeed > gas) frac = gas / gasNeed;
    if (ecNeed > ec && ec / ecNeed < frac) frac = ec / ecNeed;
    if (frac < 0.02) {
        *why = gas <= gasNeed * 0.02 ? (double)RES_WHY_NO_GAS : (double)RES_WHY_NO_POWER;
        return 0.0;
    }
    if (!(c->cheat & CHEAT_FUEL)) res_pool_add(c, PC_GAS, -gasNeed * frac);   // debug INFINITE FUEL: kept
    res_pool_add(c, PC_EC, -ecNeed * frac);
    c->ecOut += (float)(ecNeed * frac / dt);   // shows in the HUD power flow
    return frac * thr;
}

double physics_wheel_torque(const Craft *c) {
    double t = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (part_alive(p) && (k == PK_POD || k == PK_PROBE || k == PK_ASTRONAUT))
            t += (double)g_parts[p->def].torque;
    }
    // heavy craft: never weaker than a slow but usable turn (FLY-2); lighter ones are untouched
    if (t > 0.0 && t < WHEEL_MIN_ACC * (double)c->inertia) t = WHEEL_MIN_ACC * (double)c->inertia;
    return t;
}

double physics_engines(Craft *c, double pfrac, double vAir, double dt, double u, double sasTorque,
                       Vec2d *forceLocal, double *torque) {
    int lab[CRAFT_MAX_PARTS], eng[CRAFT_MAX_PARTS];
    double fmag[CRAFT_MAX_PARTS], cmd[CRAFT_MAX_PARTS];
    double demand[CRAFT_MAX_PARTS], avail[CRAFT_MAX_PARTS], take[CRAFT_MAX_PARTS], reach[CRAFT_MAX_PARTS];
    FeedEdge fe[FEED_MAX_EDGES];
    int nfe = 0;
    double total = 0.0, cap = 0.0, fx = 0.0, fy = 0.0, tq = 0.0;
    int srb[CRAFT_MAX_PARTS];
    int i, n = 0, haveLiquid = 0;
    double ionWhy = 0.0;
    *forceLocal = v2d(0.0, 0.0);
    *torque = 0.0;
    c->resWhy &= ~(15 << RES_WHY_ION_SHIFT);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (k == PK_ENGINE && (p->state & PS_ACTIVE) && part_alive(p)) {
            srb[n] = g_parts[p->def].ion ? 2 : 0;   // 0 liquid, 1 solid, 2 ion
            eng[n++] = i;
            if (!srb[n - 1]) haveLiquid = 1;
        } else if (k == PK_SRB && (p->state & PS_ACTIVE) && part_alive(p)) {
            srb[n] = 1;
            eng[n++] = i;
        }
    }
    if (n == 0) return 0.0;
    if (haveLiquid) {
        sim_label(c, lab, 1);
        for (i = 0; i < c->nparts; i++) demand[i] = avail[i] = 0.0;
        for (i = 0; i < c->nparts; i++)
            if (lab[i] >= 0 && g_parts[c->parts[i].def].kind == PK_TANK)
                avail[lab[i]] += (double)c->parts[i].fuel;
        nfe = sim_feed_edges(c, lab, fe, FEED_MAX_EDGES);
    }
    for (i = 0; i < n; i++) { // demand per fuel group
        Part *p = &c->parts[eng[i]];
        const PartDef *d = &g_parts[p->def];
        if (srb[i]) continue;
        cmd[i] = (double)c->throttle;
        if (d->jetMach > 0.0f) {   // jet: spool toward the throttle while it has air and fuel
            double air = jet_air_factor(d, pfrac, vAir), fuel = 0.0;
            int src[CRAFT_MAX_PARTS], ns = nfe ? sim_feed_sources(fe, nfe, lab[eng[i]], src, CRAFT_MAX_PARTS) : 0, k;
            float tgt;
            if (!ns) { src[0] = lab[eng[i]]; ns = 1; }
            for (k = 0; k < ns; k++) fuel += avail[src[k]];   // own tanks + every line feeding them
            tgt = (air > 0.0 && fuel > 0.0) ? c->throttle : 0.0f;
            p->anim = jet_spool(p->anim, tgt, dt);
            cmd[i] = (double)p->anim * air;
        }
        demand[lab[eng[i]]] += (double)d->thrust / ((double)d->ispVac * SIM_G0) * cmd[i] * dt;
    }
    if (haveLiquid) sim_feed_allocate(fe, nfe, c->nparts, demand, avail, take, reach);
    for (i = 0; i < n; i++) {
        Part *p = &c->parts[eng[i]];
        const PartDef *d = &g_parts[p->def];
        double mdot = (double)d->thrust / ((double)d->ispVac * SIM_G0), isp, frac;
        isp = (double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac;
        if (srb[i] == 2) {   // ion: gas pool + EC pool, no fuel groups
            frac = ion_feed(c, d, dt, &ionWhy);
            if (frac <= 0.0 && c->throttle > 0.0f) p->state |= PS_FLAMEOUT;
            else p->state &= (uint8_t)~PS_FLAMEOUT;
            fmag[i] = mdot * frac * isp * SIM_G0;
            total += fmag[i];
            continue;
        }
        if (srb[i]) {   // solid: full burn from its own fuel, throttle ignored
            double need = mdot * dt, have = (double)p->fuel;
            frac = have <= 0.0 ? 0.0 : (have >= need ? 1.0 : have / need);
            p->fuel = (float)(have - need * frac);
            if (p->fuel <= 0.0f) { p->fuel = 0.0f; p->state |= PS_FLAMEOUT; }
            fmag[i] = mdot * frac * isp * SIM_G0;
            total += fmag[i];
            cap += fmag[i] * (double)d->gimbal * fabs((double)(p->y - c->com.y));
            continue;
        }
        {
            int L = lab[eng[i]];
            if (reach[L] <= 0.0) frac = 0.0;
            else if (demand[L] <= reach[L]) frac = cmd[i];
            else frac = cmd[i] * reach[L] / demand[L];
        }
        if (frac <= 0.0 && reach[lab[eng[i]]] <= 0.0)
            p->state |= PS_FLAMEOUT;
        else
            p->state &= (uint8_t)~PS_FLAMEOUT;
        fmag[i] = mdot * frac * isp * SIM_G0;
        total += fmag[i];
        cap += fmag[i] * (double)d->gimbal * fabs((double)(p->y - c->com.y));
    }
    c->resWhy |= (int)ionWhy << RES_WHY_ION_SHIFT;
    if (haveLiquid && !(c->cheat & CHEAT_FUEL)) { // drain tanks proportionally (not with debug INFINITE FUEL)
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            int L = lab[i];
            double v;
            if (L < 0 || g_parts[p->def].kind != PK_TANK || avail[L] <= 0.0 || take[L] <= 0.0 || p->fuel <= 0.0f)
                continue;
            v = (double)p->fuel - (double)p->fuel * take[L] / avail[L] + c->resCarry[PC_FUEL];   // what a float cannot show this step stays in the pool carry
            if (v < 0.0) v = 0.0;
            if (v > (double)part_cap(p)) v = (double)part_cap(p);
            p->fuel = (float)v;
            c->resCarry[PC_FUEL] = v - (double)p->fuel;
        }
    }
    if (isnan(u)) u = cap > 1e-6 ? clampd(sasTorque / cap, -1.0, 1.0) : 0.0;
    for (i = 0; i < n; i++) {
        const Part *p = &c->parts[eng[i]];
        const PartDef *d = &g_parts[p->def];
        double dx = (double)(p->x - c->com.x), dy = (double)(p->y - c->com.y);
        double sg = p->inv ? -1.0 : 1.0;   // an inverted engine (docked far half) pushes down
        double del = sg * u * (double)d->gimbal * (dy > 0.0 ? 1.0 : -1.0);
        double ex = -sg * sin(del) * fmag[i], ey = sg * cos(del) * fmag[i];
        fx += ex;
        fy += ey;
        tq += dx * ey - dy * ex;
    }
    *forceLocal = v2d(fx, fy);
    *torque = tq;
    return total;
}
