// resources.c - electricity (EC), monopropellant and ore bookkeeping: totals for the HUD,
// toggles for the deployables / switched parts, steering rules, builder numbers.
// The per-step model is in res_step.c, RCS and SAS targets in res_rcs.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "res_int.h"
#include "bodies.h"
#include "simint.h"
#include "heat.h"

int res_in_pool(const Part *p, PartContent pc) {
    if (!part_alive(p) || part_content(p->def) != pc) return 0;
    return pc != PC_FUEL || g_parts[p->def].kind == PK_TANK;
}

// Pool amount = what the parts hold + the craft's carry for that content (resCarry: the
// part of earlier changes too small for the floats to take yet).
void res_pool_get(const Craft *c, PartContent pc, double *amt, double *cap) {
    int i;
    *amt = 0.0;
    *cap = 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!res_in_pool(p, pc)) continue;
        *amt += (double)p->fuel;
        *cap += (double)part_cap(p);
    }
    if (*cap > 0.0) {
        *amt += c->resCarry[pc];
        if (*amt < 0.0) *amt = 0.0;
        if (*amt > *cap) *amt = *cap;
    }
}

// Adds to each part in proportion to its room, takes in proportion to what it holds: no
// part's share moves to another (tanks of different stages keep their own fuel), and parts
// that were equally full stay equally full. Whatever the floats round away goes to the carry.
double res_pool_add(Craft *c, PartContent pc, double delta) {
    double amt, cap, nw, held = 0.0, room = 0.0, put, after = 0.0;
    int i;
    if (isnan(delta)) return 0.0;   // a NaN change would poison every part and the carry for good
    res_pool_get(c, pc, &amt, &cap);
    if (cap <= 0.0) { c->resCarry[pc] = 0.0; return 0.0; }
    nw = amt + delta;
    if (nw < 0.0) nw = 0.0;
    if (nw > cap) nw = cap;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!res_in_pool(p, pc)) continue;
        held += (double)p->fuel;
        room += (double)part_cap(p) - (double)p->fuel;
    }
    put = nw - held;   // change the floats must show (includes the old carry)
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        double v, pcap;
        if (!res_in_pool(p, pc)) continue;
        pcap = (double)part_cap(p);
        v = (double)p->fuel;
        if (put > 0.0 && room > 0.0) v += put * (pcap - v) / room;
        else if (put < 0.0 && held > 0.0) v += put * v / held;
        if (v < 0.0) v = 0.0;
        if (v > pcap) v = pcap;
        p->fuel = (float)v;
        after += (double)p->fuel;
    }
    c->resCarry[pc] = nw - after;
    return nw - amt;
}

void res_cmd_rates(const Craft *c, double *ecFull, double *torque) {
    int i;
    *ecFull = 0.0;
    *torque = 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p) || !part_is_cmd(p)) continue;
        *ecFull += fabs((double)g_parts[p->def].ecRate);
        *torque += (double)g_parts[p->def].torque;
    }
}

void res_totals(const Craft *c, ResTotals *t) {
    double a, m;
    int i;
    memset(t, 0, sizeof *t);
    res_pool_get(c, PC_FUEL, &a, &m); t->fuel = (float)a; t->fuelMax = (float)m;
    res_pool_get(c, PC_MONO, &a, &m); t->mono = (float)a; t->monoMax = (float)m;
    res_pool_get(c, PC_ORE, &a, &m); t->ore = (float)a; t->oreMax = (float)m;
    res_pool_get(c, PC_EC, &a, &m); t->ec = (float)a; t->ecMax = (float)m;
    res_pool_get(c, PC_GAS, &a, &m); t->gas = (float)a; t->gasMax = (float)m;
    t->ecIn = c->ecIn;
    t->ecOut = c->ecOut;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p)) continue;
        switch (d->kind) {
        case PK_SOLAR:
            t->nSolar++;
            if (d->deployLen > 0.0f) t->nSolarDeploy++;
            break;
        case PK_DRILL: t->nDrill++; break;
        case PK_CONVERTER: t->nConverter++; break;
        case PK_FUELCELL: t->nFuelCell++; break;
        case PK_LIGHT: t->nLight++; break;
        case PK_RCS: t->nRcs++; break;
        case PK_LADDER: t->nLadder++; break;
        default: break;
        }
    }
}

// Parts res_toggle switches: deployable solar panels, drills, lamps, fuel cells, refinery.
static int toggles(const Part *p, PartKind kind) {
    const PartDef *d = &g_parts[p->def];
    if (!part_alive(p) || d->kind != kind) return 0;
    if (kind == PK_SOLAR) return d->deployLen > 0.0f;
    return kind == PK_DRILL || kind == PK_LIGHT || kind == PK_FUELCELL || kind == PK_CONVERTER ||
           kind == PK_ANTENNA || kind == PK_WHEEL;
}

int res_kind_on(const Craft *c, PartKind kind) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (toggles(&c->parts[i], kind) && (c->parts[i].state & PS_DEPLOYED)) return 1;
    return 0;
}

// Liquid propellant in the fuel groups of the craft's fuel cells.
static double cell_fuel(const Craft *c) {
    int lab[CRAFT_MAX_PARTS], cell[CRAFT_MAX_PARTS];
    double f = 0.0;
    int i;
    sim_label(c, lab, 1);
    memset(cell, 0, sizeof cell);
    for (i = 0; i < c->nparts; i++)
        if (lab[i] >= 0 && g_parts[c->parts[i].def].kind == PK_FUELCELL) cell[lab[i]] = 1;
    for (i = 0; i < c->nparts; i++)
        if (lab[i] >= 0 && cell[lab[i]] && res_in_pool(&c->parts[i], PC_FUEL))
            f += (double)c->parts[i].fuel;
    return f;
}

static int refuse(const char *msg, char *why, int whyLen, int state) {
    if (why && whyLen > 0) snprintf(why, (size_t)whyLen, "%s", msg);
    return state;
}

int res_toggle(Craft *c, PartKind kind, char *why, int whyLen) {
    int i, any = 0, on = res_kind_on(c, kind);
    double a, m, a2, m2;
    if (why && whyLen > 0) why[0] = 0;
    for (i = 0; i < c->nparts; i++)
        if (toggles(&c->parts[i], kind)) any = 1;
    if (!any) return -1;
    if (!on) {   // switching on: refuse what cannot work
        double ec, ecMax;
        int power;
        res_pool_get(c, PC_EC, &ec, &ecMax);
        power = ec > 1e-6 || c->ecIn > 0.0f;
        if (heat_equip_hot(c, kind)) return refuse("TOO HOT", why, whyLen, 0);   // let it cool first (heat.h)
        if (kind == PK_DRILL) {
            if (!(c->grounded || c->parked)) return refuse("DRILL NEEDS TO BE LANDED", why, whyLen, 0);
            if (res_ore_richness(c->soi) <= 0.0f) return refuse("NO ORE HERE", why, whyLen, 0);
            res_pool_get(c, PC_ORE, &a, &m);
            if (m <= 0.0) return refuse("NO ORE BINS", why, whyLen, 0);
            if (!power) return refuse("NO POWER", why, whyLen, 0);
        } else if (kind == PK_CONVERTER) {
            res_pool_get(c, PC_ORE, &a, &m);
            if (m <= 0.0) return refuse("NO ORE BINS", why, whyLen, 0);
            if (a <= 1e-6) return refuse("NO ORE", why, whyLen, 0);
            res_pool_get(c, PC_FUEL, &a, &m);
            res_pool_get(c, PC_MONO, &a2, &m2);
            if (a >= m - 1e-3 && a2 >= m2 - 1e-3) return refuse("TANKS FULL", why, whyLen, 0);
            if (!power) return refuse("NO POWER", why, whyLen, 0);
        } else if (kind == PK_LIGHT) {
            if (!power) return refuse("NO POWER", why, whyLen, 0);
        } else if (kind == PK_FUELCELL) {
            if (cell_fuel(c) <= 1e-6) return refuse("NO FUEL", why, whyLen, 0);
        }
    }
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (!toggles(p, kind)) continue;
        if (on) p->state &= (uint8_t)~PS_DEPLOYED;
        else p->state |= PS_DEPLOYED;
    }
    return !on;
}

int res_powered(const Craft *c) {
    double ec, cap;
    if (c->kind == CRAFT_ASTRONAUT) return 1;
    res_pool_get(c, PC_EC, &ec, &cap);
    return ec > 1e-6;
}

int res_can_steer(const Craft *c) {
    int i, probe = 0, pod = 0;
    if (c->kind == CRAFT_ASTRONAUT) return 1;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p)) continue;
        if (g_parts[p->def].kind == PK_POD) pod = 1;
        if (g_parts[p->def].kind == PK_PROBE) probe = 1;
    }
    if (pod && c->crew > 0) return 1;
    return probe && res_powered(c);
}

const char *res_why(const Craft *c, PartKind kind) {
    static const char *const txt[] = { NULL, "NO POWER", "NOT LANDED", "NO ORE HERE",
                                       "ORE BINS FULL", "NO ORE BINS", "NO ORE", "TANKS FULL",
                                       "NO FUEL", "OPENING", "BATTERIES FULL", "NO GAS",
                                       "BIT ABOVE GROUND", "TOO HOT" };
    int sh, code;
    if (kind == PK_DRILL) sh = RES_WHY_DRILL_SHIFT;
    else if (kind == PK_CONVERTER) sh = RES_WHY_CONV_SHIFT;
    else if (kind == PK_FUELCELL) sh = RES_WHY_CELL_SHIFT;
    else return NULL;
    if (!res_kind_on(c, kind)) return NULL;
    code = (c->resWhy >> sh) & 15;
    return code < (int)(sizeof txt / sizeof txt[0]) ? txt[code] : NULL;
}

float res_ore_richness(int body) {
    // Sun, Mercury, Venus, Earth, Moon, Mars, Phobos, Deimos, Jupiter, Io, Europa, Ganymede, Callisto,
    // Saturn, Titan, Ceres, Vesta, Eros
    static const float rich[] = { 0.0f, 0.6f, 0.4f, 0.2f, 1.0f, 0.8f, 1.5f, 1.2f,
                                  0.0f, 0.9f, 0.5f, 0.7f, 0.8f,
                                  0.0f, 1.1f, 1.3f, 1.4f, 1.6f };
    _Static_assert(sizeof rich / sizeof rich[0] == BODY_COUNT, "ore table: one number per body");
    if (body < 0 || body >= BODY_COUNT || !g_bodies[body].hasSurface) return 0.0f;
    return rich[body];
}

float res_drill_rate(int def) {
    if (def == P_DRILL_S) return 2.0f;
    if (def == P_DRILL_L) return 8.0f;
    return 0.0f;
}

void res_build_stats(const Craft *bp, ResBuildStats *s) {
    double a, m, ecFull, tq;
    int i;
    memset(s, 0, sizeof *s);
    res_pool_get(bp, PC_EC, &a, &m); s->ecMax = (float)m;
    res_pool_get(bp, PC_FUEL, &a, &m); s->fuelMax = (float)m;
    res_pool_get(bp, PC_MONO, &a, &m); s->monoMax = (float)m;
    res_pool_get(bp, PC_ORE, &a, &m); s->oreMax = (float)m;
    res_pool_get(bp, PC_GAS, &a, &m); s->gasMax = (float)m;
    res_cmd_rates(bp, &ecFull, &tq);
    s->ecUse = (float)(ecFull * (RES_CMD_IDLE_FRAC + RES_WHEEL_TYPICAL));
    s->ecUseMax = (float)(ecFull * (RES_CMD_IDLE_FRAC + 1.0));
    for (i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p)) continue;
        if (d->kind == PK_SOLAR) s->ecSun += d->ecRate;   // best facing, open
        else if (d->kind == PK_GENERATOR) { s->ecSun += d->ecRate; s->ecShade += d->ecRate; }
        else if (d->kind == PK_FUELCELL) s->ecCell += d->ecRate;
        else if (d->ecRate < 0.0f && !part_is_cmd(p)) {   // lamps, drills, refinery, ion engines
            s->ecUseMax -= d->ecRate;
            if (d->ion) s->ecIon -= d->ecRate;
        }
    }
}
