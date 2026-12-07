// res_step.c - the per-step resource model: deployable animation, open panels snapping
// in fast thick air, sunlight (Sun direction, shadow of the SOI body and its planet,
// 1/r^2 distance), power in / out with batteries capping, drills, refinery, fuel cells.
#include <math.h>
#include <string.h>
#include "res_int.h"
#include "bodies.h"
#include "dock_fuel.h"
#include "heat.h"
#include "orbit.h"
#include "physics.h"
#include "simint.h"
#include "terrain.h"

double res_sunlight(int soi, Vec2d pos, double t) {
    Vec2d d = v2d_sub(body_pos(BODY_SUN, t), pos), s;
    double dist = v2d_len(d), f;
    int k, b = soi;
    if (dist <= 1.0) return RES_SUN_MAX;
    s = v2d_scale(d, 1.0 / dist);
    for (k = 0; k < 2 && b > BODY_SUN && b < BODY_COUNT; k++, b = g_bodies[b].parent) {
        Vec2d bc = v2d_sub(body_pos(b, t), pos);   // occluder centre relative to the craft
        double along = v2d_dot(bc, s);
        if (along > 0.0 && v2d_len(v2d_sub(bc, v2d_scale(s, along))) < g_bodies[b].radius)
            return 0.0;
    }
    f = (RES_EARTH_DIST / dist) * (RES_EARTH_DIST / dist);
    return f > RES_SUN_MAX ? RES_SUN_MAX : f;
}

float res_panel_factor(const Part *p, Vec2d sunLocal) {
    const PartDef *d = &g_parts[p->def];
    double out = (p->flip ? -1.0 : 1.0) * (p->inv ? -1.0 : 1.0), facing;
    if (!part_alive(p) || d->kind != PK_SOLAR) return 0.0f;
    if (d->nodes & NODE_TOP) return 1.0f;            // stack band: always has a lit side
    facing = sunLocal.x * out;                       // side panel: lit face points outward
    if (facing < 0.0) facing = 0.0;
    if (d->deployLen <= 0.0f) return (float)facing;  // flat tile on the hull
    if (p->anim < 1.0f || !(p->state & PS_DEPLOYED)) return 0.0f;
    return (float)(0.1 + 0.9 * facing);              // open wing: the far side still gets a little
}

// Sun direction in the craft frame and sunlight strength at the craft.
static double sun_local(const Craft *c, double t, Vec2d *sl) {
    Vec2d d = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), c->pos));
    *sl = v2d_rot(d, -c->rot);
    return res_sunlight(c->soi, c->pos, t);
}

float res_solar_ec(const Craft *c, double t) {
    Vec2d sl;
    double sun = sun_local(c, t, &sl), e = 0.0;
    int i;
    if (sun <= 0.0) return 0.0f;
    for (i = 0; i < c->nparts; i++)
        e += (double)g_parts[c->parts[i].def].ecRate * (double)res_panel_factor(&c->parts[i], sl);
    return (float)(e * sun);
}

static int switched(PartKind k) {
    return k == PK_SOLAR || k == PK_DRILL || k == PK_LIGHT || k == PK_FUELCELL || k == PK_CONVERTER ||
           k == PK_ANTENNA || k == PK_WHEEL;
}

// Opening / closing animation; open solar wings and arrays snap off above their q limit.
static void deploy(World *w, int ci, double dt, double q, int snap) {
    Craft *c = &w->crafts[ci];
    int i;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float target, step;
        if (!part_alive(p) || !switched(d->kind)) continue;
        target = (p->state & PS_DEPLOYED) ? 1.0f : 0.0f;
        step = snap ? 1.0f : (float)dt / RES_DEPLOY_TIME;
        if (p->anim < target) p->anim = p->anim + step > target ? target : p->anim + step;
        else if (p->anim > target) p->anim = p->anim - step < target ? target : p->anim - step;
        if (d->kind == PK_SOLAR && d->deployLen > 0.0f && p->anim > 0.0f &&
            !(p->state & PS_SHIELDED) &&
            q > (d->deployLen > 4.0f ? RES_ARRAY_Q_MAX : RES_WING_Q_MAX)) {
            p->state |= PS_DESTROYED;
            c->needSplit = 1;
            world_push_event(w, EV_EXPLODE, craft_local_to_world(c, v2f(p->x, p->y)), c->vel,
                             1.0f, ci, p->def);
        }
    }
}

// Drain `kg` of liquid propellant from the tanks in the fuel groups of the craft's
// switched-on fuel cells (proportionally). avail receives what those groups hold.
static double cell_burn(Craft *c, double kg, double *avail) {
    int lab[CRAFT_MAX_PARTS], on[CRAFT_MAX_PARTS], i;
    double f = 0.0, take;
    sim_label(c, lab, 1);
    memset(on, 0, sizeof on);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (lab[i] >= 0 && g_parts[p->def].kind == PK_FUELCELL && (p->state & PS_DEPLOYED))
            on[lab[i]] = 1;
    }
    for (i = 0; i < c->nparts; i++)
        if (lab[i] >= 0 && on[lab[i]] && res_in_pool(&c->parts[i], PC_FUEL))
            f += (double)c->parts[i].fuel;
    *avail = f;
    take = kg < f ? kg : f;
    if (take <= 0.0) { c->cellDebt = 0.0; return 0.0; }
    if (c->cheat & CHEAT_FUEL) return take;   // debug INFINITE FUEL: the tanks stay full
    {   // the floats may not show a tiny take: what they miss is owed (cellDebt) next time
        double want = take + c->cellDebt, after = 0.0;
        if (want > f) want = f;
        for (i = 0; i < c->nparts; i++) {
            Part *p = &c->parts[i];
            if (!(lab[i] >= 0 && on[lab[i]] && res_in_pool(p, PC_FUEL))) continue;
            p->fuel = (float)((double)p->fuel - (double)p->fuel * want / f);
            if (p->fuel < 0.0f) p->fuel = 0.0f;
            after += (double)p->fuel;
        }
        c->cellDebt = want - (f - after);
    }
    return take;
}

#define DRILL_REACH 0.3   // m: an open bit's tip this close above the ground still digs

// 1 when the open drill p's bit tip is in (or within DRILL_REACH of) the ground at time t.
static int bit_down(const Craft *c, const Part *p, double t) {
    const PartDef *d = &g_parts[p->def];
    Vec2d rel, tip;
    double ang;
    if (!g_bodies[c->soi].hasSurface) return 0;
    rel = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, t));
    tip = v2d_rot(v2d((double)p->x - (double)c->com.x,   // a turned part (docked far half) digs up its own -y
                      (double)p->y - (p->inv ? -1.0 : 1.0) * ((double)d->h * 0.5 + (double)d->deployLen) - (double)c->com.y), c->rot);
    rel = v2d_add(rel, tip);
    ang = atan2(rel.y, rel.x);
    return v2d_len(rel) - (g_bodies[c->soi].radius + terrain_surface(c->soi, ang)) <= DRILL_REACH;
}

static void set_why(Craft *c, int shift, int code) {
    c->resWhy = (c->resWhy & ~(15 << shift)) | (code << shift);
}

// sunAt (may be NULL) = where to look for the Sun from, when it is not where the craft is now.
static void run(World *w, int ci, double t, double dt, double q, int landed, int idle,
                const Vec2d *sunAt) {
    Craft *c = &w->crafts[ci];
    double ec, ecMax, ore, oreMax, fuel, fuelMax, mono, monoMax, ecFull, tq;
    double prod, cmdUse = 0.0, devUse = 0.0, drillKgs = 0.0, frac = 1.0, fcMax = 0.0, fc = 0.0;
    double avail, rich = res_ore_richness(c->soi);
    int i, nDrill = 0, nDrillOpen = 0, nDrillDown = 0, convOn = 0, cellOn = 0, drillWhy, convWhy = RES_WHY_OK;
    int cellWhy = RES_WHY_OK;
    int hotDrill, hotConv, hotCell;   // thermostat (heat.h): too hot, so shut off
    if (dt <= 0.0 || c->nparts <= 0) return;
    hotDrill = heat_equip_hot(c, PK_DRILL);
    hotConv = heat_equip_hot(c, PK_CONVERTER);
    hotCell = heat_equip_hot(c, PK_FUELCELL);
    deploy(w, ci, dt, q, idle);
    {
        Vec2d here = c->pos;
        if (sunAt) c->pos = *sunAt;
        prod = res_solar_ec(c, t);
        c->pos = here;
    }
    res_cmd_rates(c, &ecFull, &tq);
    cmdUse = ecFull * RES_CMD_IDLE_FRAC;
    res_pool_get(c, PC_EC, &ec, &ecMax);
    res_pool_get(c, PC_ORE, &ore, &oreMax);
    res_pool_get(c, PC_FUEL, &fuel, &fuelMax);
    res_pool_get(c, PC_MONO, &mono, &monoMax);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        int on = (p->state & PS_DEPLOYED) != 0;
        if (!part_alive(p)) continue;
        if (d->kind == PK_GENERATOR) prod += (double)d->ecRate;
        else if (d->kind == PK_LIGHT && on) devUse -= (double)d->ecRate;
        else if (d->kind == PK_FUELCELL && on) { fcMax += (double)d->ecRate; cellOn = 1; }
        else if (d->kind == PK_CONVERTER && on) convOn = 1;
        else if (d->kind == PK_DRILL && on) {
            nDrill++;
            if (p->anim >= 1.0f) {
                nDrillOpen++;
                if (landed && bit_down(c, p, t)) { nDrillDown++; drillKgs += (double)res_drill_rate(p->def) * rich; }
            }
        }
    }
    // drills: only landed, open, bit in the ground, on a body with ore, with room in the bins
    drillWhy = !landed ? RES_WHY_NOT_LANDED : rich <= 0.0 ? RES_WHY_NO_ORE_HERE
             : oreMax <= 0.0 ? RES_WHY_NO_BINS : ore >= oreMax - 1e-6 ? RES_WHY_BINS_FULL
             : nDrillOpen == 0 ? RES_WHY_OPENING : nDrillDown == 0 ? RES_WHY_BIT_UP : RES_WHY_OK;
    if (nDrill && hotDrill) drillWhy = RES_WHY_TOO_HOT;
    if (nDrill && drillWhy == RES_WHY_OK) {
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            if (part_alive(p) && g_parts[p->def].kind == PK_DRILL && (p->state & PS_DEPLOYED) &&
                p->anim >= 1.0f && bit_down(c, p, t))
                devUse -= (double)g_parts[p->def].ecRate;
        }
    } else drillKgs = 0.0;
    // refinery: needs ore and room in the fuel or mono tanks
    if (convOn) {
        convWhy = oreMax <= 0.0 ? RES_WHY_NO_BINS : ore <= 1e-6 ? RES_WHY_NO_ORE
                : (fuel >= fuelMax - 1e-6 && mono >= monoMax - 1e-6) ? RES_WHY_TANKS_FULL
                : RES_WHY_OK;
        if (convWhy == RES_WHY_OK && drillKgs <= 0.0 && ore <= 1e-6) convWhy = RES_WHY_NO_ORE;
        if (hotConv) convWhy = RES_WHY_TOO_HOT;
        if (convWhy == RES_WHY_OK)
            for (i = 0; i < c->nparts; i++)
                if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_CONVERTER &&
                    (c->parts[i].state & PS_DEPLOYED))
                    devUse -= (double)g_parts[c->parts[i].def].ecRate;
    }
    // fuel cells follow the load: they fill what the batteries and the users need
    if (cellOn && hotCell) cellWhy = RES_WHY_TOO_HOT;
    else if (cellOn) {
        double want = cmdUse + devUse + (ecMax - ec) / dt - prod;
        fc = want < 0.0 ? 0.0 : (want > fcMax ? fcMax : want);
        if (fc > 0.0) {
            double burnt = cell_burn(c, fc * dt * RES_FUELCELL_KG_PER_EC, &avail);
            fc = burnt / (dt * RES_FUELCELL_KG_PER_EC);
            if (avail <= 1e-9) cellWhy = RES_WHY_NO_FUEL;
        } else cellWhy = RES_WHY_BATT_FULL;
    }
    {
        double demand = (cmdUse + devUse) * dt, have = ec + (prod + fc) * dt;
        if (demand > have) frac = demand > 0.0 ? have / demand : 1.0;
        res_pool_add(c, PC_EC, (prod + fc) * dt - demand * frac);
        c->ecIn = (float)(prod + fc);
        c->ecOut = (float)((cmdUse + devUse) * frac);
    }
    if (frac < 0.999) {
        if (drillWhy == RES_WHY_OK && nDrill) drillWhy = RES_WHY_NO_POWER;
        if (convWhy == RES_WHY_OK && convOn) convWhy = RES_WHY_NO_POWER;
    }
    if (drillKgs > 0.0) res_pool_add(c, PC_ORE, drillKgs * frac * dt);
    if (convOn && convWhy != RES_WHY_NO_BINS && convWhy != RES_WHY_TANKS_FULL && convWhy != RES_WHY_TOO_HOT) {
        double x, fOut, mOut, left, fr, mr;
        res_pool_get(c, PC_ORE, &ore, &oreMax);
        res_pool_get(c, PC_FUEL, &fuel, &fuelMax);
        res_pool_get(c, PC_MONO, &mono, &monoMax);
        fr = fuelMax - fuel; if (fr < 0.0) fr = 0.0;
        mr = monoMax - mono; if (mr < 0.0) mr = 0.0;
        x = RES_CONV_ORE_KGS * frac * dt;
        if (x > ore) x = ore;
        fOut = x * RES_CONV_FUEL_FRAC; if (fOut > fr) fOut = fr;
        mOut = x * (1.0 - RES_CONV_FUEL_FRAC); if (mOut > mr) mOut = mr;
        left = x - fOut - mOut;                    // one side full: the rest goes to the other
        if (left > 0.0) { double k = fr - fOut < left ? fr - fOut : left; fOut += k; left -= k; }
        if (left > 0.0) { double k = mr - mOut < left ? mr - mOut : left; mOut += k; }
        fOut = res_pool_add(c, PC_FUEL, fOut);
        mOut = res_pool_add(c, PC_MONO, mOut);
        res_pool_add(c, PC_ORE, -(fOut + mOut));   // mass conserved: ore out = fuel + mono in
    }
    set_why(c, RES_WHY_DRILL_SHIFT, nDrill ? drillWhy : RES_WHY_OK);
    set_why(c, RES_WHY_CONV_SHIFT, convOn ? convWhy : RES_WHY_OK);
    set_why(c, RES_WHY_CELL_SHIFT, cellOn ? cellWhy : RES_WHY_OK);
    if (dock_fuel_step(c, dt, w->net.player) > 0.0) fc += 1.0;   // fuel went over a docked join (GAME-4)
    // ore / fuel mass moved; a craft waiting to be split keeps its broken parts until world_split
    if ((drillKgs > 0.0 || convOn || fc > 0.0) && !c->needSplit) craft_recompute(c);
}

void res_step(World *w, int ci, double t, double dt, double q, int landed) {
    if (w->crafts[ci].kind == CRAFT_ASTRONAUT) return;
    run(w, ci, t, dt, q, landed, 0, NULL);
}

// A long idle step (time warp) is cut where the craft goes into or out of a shadow, so charging
// and draining happen for as long, and in the order, that its path really is lit and dark.
#define IDLE_LOOK_S 10.0    // how far apart the path is looked at for a shadow edge
#define IDLE_LOOK_MAX 32

// Where an idle craft is at time t: parked where it stands, else on its orbit.
static Vec2d idle_pos(const Craft *c, double t) {
    Vec2d r = c->parkRel, v;
    if (!c->parked) orbit_state_at(&c->orbit, t, &r, &v);
    return v2d_add(body_pos(c->soi, t), r);
}

static int idle_lit(const Craft *c, double t) {
    return res_sunlight(c->soi, idle_pos(c, t), t) > 0.0;
}

// One evenly lit stretch a..b, with the Sun as seen from its middle.
static void idle_stretch(World *w, int ci, double a, double b) {
    double mid = 0.5 * (a + b);
    Vec2d at = idle_pos(&w->crafts[ci], mid);
    run(w, ci, mid, b - a, 0.0, w->crafts[ci].parked, 1, &at);
}

void res_idle_span(World *w, int ci, double t0, double t1) {
    Craft *c = &w->crafts[ci];
    double dt = t1 - t0, h, a = t0;
    int n, k, i, was;
    if (!c->alive || c->kind == CRAFT_ASTRONAUT) return;
    if (!c->parked && !(c->orbit.gm > 0.0 && c->orbit.p > 0.0)) {   // no orbit to read a position from: the Sun from where it is
        if (dt > 0.0) run(w, ci, t1, dt, 0.0, 0, 1, NULL);
        return;
    }
    if (dt <= IDLE_LOOK_S) {   // short: the Sun from where the craft is
        run(w, ci, t1, dt, 0.0, c->parked, 1, NULL);
        return;
    }
    n = dt > IDLE_LOOK_S * IDLE_LOOK_MAX ? IDLE_LOOK_MAX : (int)ceil(dt / IDLE_LOOK_S);
    h = dt / n;
    was = idle_lit(c, t0);
    for (k = 1; k <= n && c->alive; k++) {
        double lo = t0 + (k - 1) * h, hi = t0 + k * h;
        if (idle_lit(c, hi) == was) continue;
        for (i = 0; i < 10; i++) {   // find the edge
            double mid = 0.5 * (lo + hi);
            if (idle_lit(c, mid) == was) lo = mid;
            else hi = mid;
        }
        idle_stretch(w, ci, a, hi);
        a = hi;
        was = !was;
    }
    idle_stretch(w, ci, a, t1);
}

void res_idle_step(World *w, int ci, double dt) {
    res_idle_span(w, ci, w->time - dt, w->time);
}

void res_wheel_drain(Craft *c, double wheelWork, double dt) {
    double ecFull, tq, e;
    if (wheelWork <= 0.0 || dt <= 0.0 || c->kind == CRAFT_ASTRONAUT) return;
    res_cmd_rates(c, &ecFull, &tq);
    if (tq <= 0.0) return;
    if (tq < physics_wheel_torque(c)) tq = physics_wheel_torque(c);   // full use = ecFull, also on heavy craft
    e = -res_pool_add(c, PC_EC, -wheelWork / tq * ecFull);
    c->ecOut += (float)(e / dt);
}
