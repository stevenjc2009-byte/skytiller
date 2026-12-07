// heat_design.c - builder check of heat load against radiator cooling. See heat_design.h.
#include <math.h>
#include <stdio.h>
#include "heat_design.h"
#include "heat_int.h"
#include "simint.h"

// Hottest equipment part (fraction of its limit) at steady state with pr watts of radiators.
static float worst_with(const Craft *bp, double pr) {
    double pe = 0.0, raw;
    float worst = 0.0f;
    int i;
    for (i = 0; i < bp->nparts; i++)
        if (part_alive(&bp->parts[i]) && heat_is_equipment(g_parts[bp->parts[i].def].kind)) pe += heat_equip_raw(&bp->parts[i]);
    if (pe <= 0.0) return 0.0f;
    raw = pe;
    for (i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        const PartDef *d = &g_parts[p->def];
        double q, g, t, lim;
        if (!part_alive(p) || !heat_is_equipment(d->kind)) continue;
        q = heat_equip_raw(p) * (pr >= pe ? 0.0 : 1.0 - pr / pe);
        g = heat_part_area(p) * COOL;
        if (pr > pe) g += (pr - pe) / RAD_RATED_DT * heat_equip_raw(p) / raw;   // spare radiator cools the part too
        lim = (double)d->maxTemp - (double)HEAT_REF_K;
        t = lim > 0.0 && g > 0.0 ? q / g / lim : 1.0;
        if (t > 1.0) t = 1.0;
        if ((float)t > worst) worst = (float)t;
    }
    return worst;
}

void heat_design_check(const Craft *bp, HeatDesign *d) {
    double perRad = (double)g_parts[P_RADIATOR].coolW, pe = 0.0;
    int i, n;
    d->nEquip = 0; d->nRad = 0; d->needRad = 0; d->loadW = 0.0; d->coolW = 0.0; d->worst = 0.0f;
    for (i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (!part_alive(p)) continue;
        if (heat_is_equipment(g_parts[p->def].kind)) { d->nEquip++; pe += heat_equip_raw(p); }
        if (heat_radiator_power(p) > 0.0) { d->nRad++; d->coolW += heat_radiator_power(p); }
    }
    d->loadW = pe;
    if (!d->nEquip) return;
    d->worst = worst_with(bp, d->coolW);
    n = (int)ceil(pe / perRad);
    for (d->needRad = 0; d->needRad < n; d->needRad++)
        if (worst_with(bp, d->needRad * perRad) < HEAT_WARN) break;
}

int heat_design_short(const HeatDesign *d) { return d->nEquip > 0 && d->nRad < d->needRad; }

static void watts(char *out, size_t len, double w) {
    if (w >= 1e6) snprintf(out, len, "%.2f MW", w / 1e6);
    else snprintf(out, len, "%.0f kW", w / 1e3);
}

void heat_design_text(const HeatDesign *d, int which, char *out, size_t len) {
    out[0] = 0;
    if (!d->nEquip) return;
    if (which == 0) watts(out, len, d->loadW);
    else if (which == 1) watts(out, len, d->coolW);
    else if (heat_design_short(d)) snprintf(out, len, "ADD %d RADIATOR%s", d->needRad - d->nRad, d->needRad - d->nRad > 1 ? "S" : "");
    else snprintf(out, len, "COOLED");
}
