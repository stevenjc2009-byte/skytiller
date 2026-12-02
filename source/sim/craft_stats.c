// craft_stats.c - per-stage delta-v / TWR estimate for the builder, and the same maths on the
// live craft (current fuel) for the flight HUD.
// Walks the stages on a scratch copy: fires the couplers of each stage, keeps the
// piece holding the command part, burns every tank that feeds a lit engine.
#include <math.h>
#include <string.h>
#include "craft.h"
#include "res_int.h"
#include "simint.h"
#include "crossfeed.h"

static void stats_fire_couplers(Craft *c, int s) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (p->stage != s) continue;
        if (k == PK_DECOUPLER) {
            int t = sim_top_neighbour(c, i);
            if (t >= 0) {
                if (c->parts[t].parent == i) c->parts[t].parent = -1;
                else p->parent = -1;
            }
        } else if (k == PK_SIDESEP) {
            p->parent = -1;
        } else if (k == PK_FAIRING) {
            p->state |= PS_ACTIVE;
        } else if (k == PK_SHELL) {   // a fairing half falls away
            p->parent = -1;
        }
    }
}

static void stats_keep_main(Craft *c) {
    int lab[CRAFT_MAX_PARTS];
    int i, keep = -1;
    sim_label(c, lab, 0);
    for (i = 0; i < c->nparts; i++)
        if (part_is_cmd(&c->parts[i])) { keep = lab[i]; break; }
    if (keep < 0 && c->nparts > 0) keep = lab[0];
    for (i = 0; i < c->nparts; i++)
        if (lab[i] != keep) c->parts[i].state |= PS_DESTROYED;
    craft_compact(c);
}

// Sums for stage s on the scratch craft cp (couplers already fired): total mass m0, the
// propellant the lit engines' tanks / SRBs burn, thrust and Isp sums. Burns that propellant
// off cp (so the next stage starts from what is left).
// Fuel lines (crossfeed.h): when donor tanks that a later side clamp drops feed lit engines, the burn
// has two phases: ph2 = 1, burn1 = the donors' fuel (all lit engines, mass m0), then the donors are
// gone and the rest (burn2) burns from mass m02 with the engines left (fsum2 / fisp2 / fispSl2).
typedef struct {
    double m0, burn, fsum, fisp, fispSl, fsl;
    int ph2;
    double burn1, m02, burn2, fsum2, fisp2, fispSl2;
} StageSums;

static void stats_stage_sums(Craft *cp, int s, StageSums *o);

// Donor phase of stage s (see StageSums). Reads cp BEFORE its fuel is burnt; lab = fuel groups of cp,
// lit = groups burning (1) or only feeding a burning one (2).
static void stats_donor_phase(const Craft *cp, int s, const int *lab, const int *lit, StageSums *o) {
    static Craft sc;   // scratch: cp after the donors are empty and their clamps have fired
    FeedEdge fe[FEED_MAX_EDGES];
    int donor[CRAFT_MAX_PARTS], i, j, ne, fired = 0;
    double b1 = 0.0, before = 0.0, after = 0.0;
    StageSums q2;
    ne = sim_feed_edges(cp, lab, fe, FEED_MAX_EDGES);
    if (!ne) return;
    memset(donor, 0, sizeof donor);
    for (i = 0; i < ne; i++)
        if (lit[fe[i].to] && fe[i].from != fe[i].to) donor[fe[i].from] = 1;
    sc = *cp;
    for (i = 0; i < sc.nparts; i++)
        if (g_parts[sc.parts[i].def].kind == PK_TANK && lab[i] >= 0 && donor[lab[i]]) {
            b1 += (double)sc.parts[i].fuel;
            sc.parts[i].fuel = 0.0f;
        }
    if (b1 <= 0.0) return;
    for (i = 0; i < sc.nparts; i++) {   // the clamps that carry a donor booster away later
        Part *p = &sc.parts[i];
        if (g_parts[p->def].kind != PK_SIDESEP || p->stage <= s || p->parent < 0) continue;
        for (j = 0; j < sc.nparts; j++)
            if (sc.parts[j].parent == i && lab[j] >= 0 && donor[lab[j]]) { p->parent = -1; fired++; break; }
    }
    if (!fired) return;
    for (i = 0; i < sc.nparts; i++) before += (double)part_mass(&sc.parts[i]);
    stats_keep_main(&sc);
    for (i = 0; i < sc.nparts; i++) after += (double)part_mass(&sc.parts[i]);
    if (before - after <= 0.0) return;
    stats_stage_sums(&sc, s, &q2);
    o->ph2 = 1;
    o->burn1 = b1;
    o->m02 = q2.m0;
    o->burn2 = q2.burn;
    o->fsum2 = q2.fsum;
    o->fisp2 = q2.fisp;
    o->fispSl2 = q2.fispSl;
}

static double sums_dv(const StageSums *q, int sl) {
    double ve = q->fsum / (sl ? q->fispSl : q->fisp), b1 = q->ph2 ? q->burn1 : q->burn;
    double dv = ve * SIM_G0 * log(q->m0 / (q->m0 - b1));
    if (q->ph2 && q->fsum2 > 0.0 && q->m02 > q->burn2)
        dv += q->fsum2 / (sl ? q->fispSl2 : q->fisp2) * SIM_G0 * log(q->m02 / (q->m02 - q->burn2));
    return dv;
}

static void stats_stage_sums(Craft *cp, int s, StageSums *o) {
    int lab[CRAFT_MAX_PARTS], lit[CRAFT_MAX_PARTS], i, ionLit = 0;
    memset(o, 0, sizeof *o);
    sim_label(cp, lab, 1);
    memset(lit, 0, sizeof lit);
    for (i = 0; i < cp->nparts; i++) o->m0 += (double)part_mass(&cp->parts[i]);
    for (i = 0; i < cp->nparts; i++) {
        const Part *p = &cp->parts[i];
        const PartDef *d = &g_parts[p->def];
        if ((d->kind != PK_ENGINE && d->kind != PK_SRB) || p->stage < 0 || p->stage > s)
            continue;
        if (d->kind == PK_SRB) {   // solid booster: burns only its own fuel
            if (p->fuel <= 0.0f) continue;
        } else if (d->ion) {       // ion engine: burns the craft-wide gas (no fuel group)
            double gas, cap;
            res_pool_get(cp, PC_GAS, &gas, &cap);
            if (gas <= 0.0) continue;
            ionLit = 1;
        } else {
            float f, cap;
            craft_fuel_group(cp, i, &f, &cap);
            if (f <= 0.0f) continue;
            lit[lab[i]] = 1;
        }
        o->fsum += (double)d->thrust;
        o->fisp += (double)(d->thrust / d->ispVac);
        o->fispSl += (double)(d->thrust / (d->ispSl > 0.0f ? d->ispSl : d->ispVac));
        o->fsl += (double)(d->thrust * d->ispSl / d->ispVac);
    }
    sim_feed_mark(cp, lab, lit);
    stats_donor_phase(cp, s, lab, lit, o);
    for (i = 0; i < cp->nparts; i++) {
        Part *p = &cp->parts[i];
        PartKind k = g_parts[p->def].kind;
        if ((k == PK_TANK && lab[i] >= 0 && lit[lab[i]]) ||
            (k == PK_SRB && p->stage >= 0 && p->stage <= s)) {
            o->burn += (double)p->fuel;
            p->fuel = 0.0f;
        } else if (k == PK_GASTANK && ionLit) {   // gas flasks of a lit ion engine
            o->burn += (double)p->fuel;
            p->fuel = 0.0f;
        }
    }
}

int craft_stage_stats(const Craft *c, float g, float *dv, float *twr, int maxStages) {
    return craft_stage_stats2(c, g, dv, NULL, twr, maxStages);
}

int craft_stage_stats2(const Craft *c, float g, float *dv, float *dvSl, float *twr,
                       int maxStages) {
    static Craft cp; // scratch (keeps the 3DS stack small)
    int nst = craft_max_stage(c) + 1, s;
    if (nst > maxStages) nst = maxStages;
    cp = *c;
    for (s = 0; s < nst; s++) {
        StageSums q;
        stats_fire_couplers(&cp, s);
        stats_keep_main(&cp);
        stats_stage_sums(&cp, s, &q);
        if (q.fsum > 0.0 && q.m0 > (q.ph2 ? q.burn1 : q.burn) && q.m0 > 0.0) {
            dv[s] = (float)sums_dv(&q, 0);
            if (dvSl) dvSl[s] = (float)sums_dv(&q, 1);
            twr[s] = (float)((s == 0 ? q.fsl : q.fsum) / (q.m0 * (double)(g > 0.0f ? g : 9.81f)));
        } else {
            dv[s] = 0.0f;
            if (dvSl) dvSl[s] = 0.0f;
            twr[s] = 0.0f;
        }
    }
    return nst;
}

// The stage the craft is flying on: the last one fired (stage 0 on the pad).
int craft_live_stage(const Craft *c) {
    return c->nextStage > 0 ? c->nextStage - 1 : 0;
}

int craft_live_stats(const Craft *c, float g, float air, LiveStats *out) {
    static Craft cp;   // scratch
    StageSums q;
    memset(out, 0, sizeof *out);
    if (c->kind != CRAFT_ROCKET) return 0;
    cp = *c;
    stats_stage_sums(&cp, craft_live_stage(c), &q);
    if (q.fsum <= 0.0 || q.m0 <= 0.0) return 0;
    air = air < 0.0f ? 0.0f : (air > 1.0f ? 1.0f : air);
    out->thrust = (float)(q.fsum + (q.fsl - q.fsum) * (double)air);   // vac -> sea level
    out->twr = (float)((double)out->thrust / (q.m0 * (double)(g > 0.0f ? g : 9.81f)));
    if (q.m0 > (q.ph2 ? q.burn1 : q.burn)) out->dv = (float)sums_dv(&q, 0);
    if (q.ph2 && q.fisp2 > 0.0)   // propellant / mass flow (vac Isp), phase by phase
        out->burnTime = (float)(q.burn1 * SIM_G0 / q.fisp + q.burn2 * SIM_G0 / q.fisp2);
    else
        out->burnTime = (float)(q.burn * SIM_G0 / q.fisp);
    return 1;
}
