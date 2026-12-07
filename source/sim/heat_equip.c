// heat_equip.c - heat of working equipment (drills, refinery, fuel cells), the radiators that carry it
// away and the thermostat that shuts the equipment off before it can explode. See heat.h.
#include <math.h>
#include "heat_int.h"
#include "simint.h"

float g_equipHeatSecs = 600.0f;

static int equip_slot(PartKind k) { return k == PK_DRILL ? 0 : k == PK_CONVERTER ? 1 : k == PK_FUELCELL ? 2 : -1; }
static const PartKind k_equip[3] = { PK_DRILL, PK_CONVERTER, PK_FUELCELL };
static const int k_shift[3] = { RES_WHY_DRILL_SHIFT, RES_WHY_CONV_SHIFT, RES_WHY_CELL_SHIFT };

int heat_is_equipment(PartKind k) { return equip_slot(k) >= 0; }

double heat_radiator_power(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    return d->kind == PK_RADIATOR ? (double)d->coolW : 0.0;
}

double heat_part_area(const Part *p) {
    double pw = (double)part_w(p), ph = (double)part_h(p);   // own size (resized tanks)
    return pw * pw + pw * ph;
}

double heat_part_cap(const Part *p) {
    double cap = (double)part_dry(p) * HEAT_C * (g_parts[p->def].kind == PK_HEATSHIELD ? SHIELD_CAP_MULT : 1.0);
    return cap < 1000.0 ? 1000.0 : cap;
}

// Watts one working equipment part makes before radiators: it would go from cold to maxTemp in
// g_equipHeatSecs if nothing carried the heat away.
double heat_equip_raw(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    double cap = (double)part_dry(p) * HEAT_C;
    if (cap < 1000.0) cap = 1000.0;
    return ((double)d->maxTemp - (double)HEAT_REF_K) / (double)g_equipHeatSecs * cap;
}

double heat_trip_temp(const Part *p) {
    return (double)HEAT_REF_K + (double)HEAT_TRIP * ((double)g_parts[p->def].maxTemp - (double)HEAT_REF_K);
}

static int equip_on(const Equip *e, const Part *p) {
    int s = equip_slot(g_parts[p->def].kind);
    return s >= 0 && e->ok[s] && (p->state & PS_DEPLOYED) && part_alive(p);
}

void heat_equip_begin(const Craft *c, Equip *e) {
    double pe = 0.0, pr = 0.0;
    int i;
    e->rawAll = 0.0;
    for (i = 0; i < 3; i++) e->ok[i] = res_kind_on(c, k_equip[i]) && res_why(c, k_equip[i]) == NULL;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p)) continue;
        pr += heat_radiator_power(p);
        if (heat_is_equipment(g_parts[p->def].kind)) e->rawAll += heat_equip_raw(p);
        if (equip_on(e, p)) pe += heat_equip_raw(p);
    }
    e->scale = pe > 0.0 ? 1.0 - pr / pe : 1.0;
    if (e->scale < 0.0) e->scale = 0.0;
    if (e->scale > 1.0) e->scale = 1.0;
    e->spareG = pr > pe ? (pr - pe) / RAD_RATED_DT : 0.0;
}

double heat_equip_w(const Equip *e, const Part *p) {
    return equip_on(e, p) ? heat_equip_raw(p) * e->scale : 0.0;
}

double heat_equip_g(const Equip *e, const Part *p) {
    if (e->spareG <= 0.0 || e->rawAll <= 0.0 || !heat_is_equipment(g_parts[p->def].kind)) return 0.0;
    return e->spareG * heat_equip_raw(p) / e->rawAll;
}

double heat_equip_power(const Craft *c, const Part *p) {
    Equip e;
    heat_equip_begin(c, &e);
    return heat_equip_w(&e, p);
}

int heat_has_equipment(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && heat_is_equipment(g_parts[c->parts[i].def].kind)) return 1;
    return 0;
}

float heat_part_frac(const Part *p) {
    float lim = g_parts[p->def].maxTemp, f;
    if (lim <= HEAT_REF_K) return 0.0f;
    f = (p->temp - HEAT_REF_K) / (lim - HEAT_REF_K);
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

float heat_bar_frac(const Part *p) {
    float f = heat_part_frac(p);
    return f < HEAT_BAR_MIN ? 0.0f : f;
}

float heat_equip_frac(const Craft *c) {
    float m = 0.0f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float f;
        if (!part_alive(p) || !heat_is_equipment(g_parts[p->def].kind)) continue;
        f = heat_part_frac(p);
        if (f > m) m = f;
    }
    return m;
}

// ---- thermostat ----

void heat_equip_trip(Craft *c, PartKind kind) {
    int s = equip_slot(kind);
    if (s < 0) return;
    c->resWhy = (c->resWhy & ~(15 << k_shift[s])) | (RES_WHY_TOO_HOT << k_shift[s]);
}

// Hottest part of this kind (fraction of its limit), -1 when the craft has none.
static float kind_max_frac(const Craft *c, PartKind kind) {
    float m = -1.0f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (part_alive(p) && g_parts[p->def].kind == kind && heat_part_frac(p) > m) m = heat_part_frac(p);
    }
    return m;
}

int heat_equip_hot(const Craft *c, PartKind kind) {
    int s = equip_slot(kind);
    float f;
    if (s < 0) return 0;
    f = kind_max_frac(c, kind);
    if (f < 0.0f) return 0;
    if (((c->resWhy >> k_shift[s]) & 15) == RES_WHY_TOO_HOT) return f > HEAT_RESUME;   // tripped: wait for it to cool
    return f >= HEAT_TRIP - 1e-4f;
}

int heat_equip_stage(const Craft *c) {
    float f = heat_equip_frac(c);
    int i;
    for (i = 0; i < 3; i++)
        if (((c->resWhy >> k_shift[i]) & 15) == RES_WHY_TOO_HOT && kind_max_frac(c, k_equip[i]) > HEAT_RESUME) return 3;
    return f >= HEAT_CRIT ? 2 : f >= HEAT_WARN ? 1 : 0;
}
