// transfer_stage.c - delta-v left and burn time of a craft in flight, stage by stage.
// Same walk as craft_stage_stats2 (craft_stats.c) but from the CURRENT stage of a flying
// craft (fired stages are already gone) and keeping thrust / mass flow per stage.
#include <math.h>
#include <string.h>
#include "transfer.h"
#include "simint.h"
#include "crossfeed.h"
#include "res_int.h"

#define TS_MAX TRANSFER_MAX_STAGES

static void ts_fire_couplers(Craft *c, int s) {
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
        }
    }
}

static void ts_keep_main(Craft *c) {
    int lab[CRAFT_MAX_PARTS];
    int i, keep = -1;
    sim_label(c, lab, 0);
    for (i = 0; i < c->nparts; i++)
        if (part_is_cmd(&c->parts[i]) && part_alive(&c->parts[i])) { keep = lab[i]; break; }
    if (keep < 0 && c->nparts > 0) keep = lab[0];
    for (i = 0; i < c->nparts; i++)
        if (lab[i] != keep) c->parts[i].state |= PS_DESTROYED;
    craft_compact(c);
}

// Per stage from the current one: delta-v, exhaust speed, mass flow, start mass.
static int ts_walk(const Craft *c, double *dv, double *ve, double *mdot, double *m0) {
    static Craft cp;   // scratch (keeps the 3DS stack small)
    int s, i, n = 0, s0, smax = craft_max_stage(c);
    cp = *c;
    s0 = c->nextStage > 0 ? c->nextStage - 1 : 0;
    if (smax < s0) smax = s0;   // the last stage's own parts may be gone: what it lit still burns
    for (s = s0; s <= smax && n < TS_MAX; s++) {
        int lab[CRAFT_MAX_PARTS], lit[CRAFT_MAX_PARTS];
        double m = 0.0, burn = 0.0, f = 0.0, md = 0.0;
        int ionLit = 0;
        if (s >= c->nextStage) {
            ts_fire_couplers(&cp, s);
            ts_keep_main(&cp);
        }
        sim_label(&cp, lab, 1);
        memset(lit, 0, sizeof lit);
        for (i = 0; i < cp.nparts; i++)
            if (part_alive(&cp.parts[i])) m += (double)part_mass(&cp.parts[i]);
        for (i = 0; i < cp.nparts; i++) {
            const Part *p = &cp.parts[i];
            const PartDef *d = &g_parts[p->def];
            if ((d->kind != PK_ENGINE && d->kind != PK_SRB) || p->stage < 0 || p->stage > s ||
                !part_alive(p))
                continue;
            if (d->kind == PK_SRB) {
                if (p->fuel <= 0.0f) continue;
            } else if (d->ion) {   // ion engine: burns the craft-wide gas (as craft_stats.c)
                double gas, cap;
                res_pool_get(&cp, PC_GAS, &gas, &cap);
                if (gas <= 0.0) continue;
                ionLit = 1;
            } else {
                float fu, cap;
                if (d->jetMach > 0.0f) continue;   // jets breathe air: no delta-v (as craft_stats.c)
                craft_fuel_group(&cp, i, &fu, &cap);
                if (fu <= 0.0f || lab[i] < 0) continue;
                lit[lab[i]] = 1;
            }
            f += (double)d->thrust;
            md += (double)d->thrust / ((double)d->ispVac * SIM_G0);
        }
        sim_feed_mark(&cp, lab, lit);   // tanks that feed a lit engine through a fuel line burn too
        for (i = 0; i < cp.nparts; i++) {
            Part *p = &cp.parts[i];
            PartKind k = g_parts[p->def].kind;
            if ((k == PK_TANK && lab[i] >= 0 && lit[lab[i]]) ||
                (k == PK_SRB && p->stage >= 0 && p->stage <= s) || (k == PK_GASTANK && ionLit)) {
                burn += (double)p->fuel;
                p->fuel = 0.0f;
            }
        }
        if (f > 0.0 && md > 0.0 && m > burn && burn > 0.0) {
            ve[n] = f / md;
            mdot[n] = md;
            m0[n] = m;
            dv[n] = ve[n] * log(m / (m - burn));
            n++;
        }
    }
    return n;
}

void transfer_stages(const Craft *c, TransferStages *st) {
    st->n = ts_walk(c, st->dv, st->ve, st->mdot, st->m0);
}

double transfer_stages_time(const TransferStages *st, double want) {
    double t = 0.0;
    int i;
    if (want <= 0.0) return 0.0;
    for (i = 0; i < st->n && want > 0.0; i++) {
        double use = want < st->dv[i] ? want : st->dv[i];
        t += st->m0[i] / st->mdot[i] * (1.0 - exp(-use / st->ve[i]));
        want -= use;
    }
    return want > 1e-6 ? (double)INFINITY : t;
}

double transfer_dv_have(const Craft *c) {
    static TransferStages st;
    double sum = 0.0;
    int i;
    transfer_stages(c, &st);
    for (i = 0; i < st.n; i++) sum += st.dv[i];
    return sum;
}

double transfer_burn_time(const Craft *c, double want) {
    static TransferStages st;
    transfer_stages(c, &st);
    return transfer_stages_time(&st, want);
}
