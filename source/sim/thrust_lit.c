// thrust_lit.c - full-throttle thrust of the lit engines, fed the same way physics_engine.c feeds
// them. Looks at the tanks, not at PS_FLAMEOUT (that flag is not kept up at zero throttle).
#include <math.h>
#include "thrust_lit.h"
#include "crossfeed.h"
#include "jet.h"
#include "res_int.h"
#include "simint.h"

static int has_gas(const Craft *c) {
    double gas, ec, cap;
    res_pool_get(c, PC_GAS, &gas, &cap);
    res_pool_get(c, PC_EC, &ec, &cap);
    return gas > 0.0 && ec > 0.0;
}

double craft_lit_thrust(const Craft *c, double pfrac, double vAir) {
    int lab[CRAFT_MAX_PARTS], src[CRAFT_MAX_PARTS], i, j, k, ns, nfe;
    FeedEdge fe[FEED_MAX_EDGES];
    double sum = 0.0;
    sim_label(c, lab, 1);
    nfe = sim_feed_edges(c, lab, fe, FEED_MAX_EDGES);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        double f, fuel = 0.0;
        if (!part_alive(p) || !(p->state & PS_ACTIVE) || (d->kind != PK_ENGINE && d->kind != PK_SRB)) continue;
        if (d->kind == PK_SRB) fuel = (double)p->fuel;
        else if (d->ion) fuel = has_gas(c) ? 1.0 : 0.0;
        else {
            ns = nfe ? sim_feed_sources(fe, nfe, lab[i], src, CRAFT_MAX_PARTS) : 0;
            if (!ns) { src[0] = lab[i]; ns = 1; }
            for (k = 0; k < ns; k++)
                for (j = 0; j < c->nparts; j++)
                    if (lab[j] == src[k] && g_parts[c->parts[j].def].kind == PK_TANK)
                        fuel += (double)c->parts[j].fuel;
        }
        if (fuel <= 0.0) continue;
        f = (double)d->thrust * ((double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac) / (double)d->ispVac;
        if (d->jetMach > 0.0f) f *= jet_air_factor(d, pfrac, vAir);
        sum += p->inv ? -f : f;
    }
    return fabs(sum);
}
