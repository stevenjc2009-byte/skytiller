// design_info.c - see design_info.h.
#include <stdio.h>
#include "design_info.h"
#include "simint.h"

static int is_engine(const Part *p) {
    PartKind k = g_parts[p->def].kind;
    return k == PK_ENGINE || k == PK_SRB;
}

void design_stage_text(const Craft *bp, int s, float dv, char *out, size_t len) {
    int jet = 0, rocket = 0;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (p->stage != s || !is_engine(p)) continue;
        if (g_parts[p->def].jetMach > 0.0f) jet = 1;
        else rocket = 1;
    }
    if (dv >= 0.5f) snprintf(out, len, "%.0f m/s", (double)dv);
    else snprintf(out, len, "%s", rocket ? "NO FUEL" : jet ? "AIR-BREATHING" : "");
}

int design_only_jets(const Craft *bp) {
    int jet = 0;
    for (int i = 0; i < bp->nparts; i++) {
        if (!is_engine(&bp->parts[i])) continue;
        if (!(g_parts[bp->parts[i].def].jetMach > 0.0f)) return 0;
        jet = 1;
    }
    return jet;
}

int design_com(const Craft *bp, float *x, float *y) {
    double m = 0.0, sx = 0.0, sy = 0.0;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        double pm = (double)part_mass(p);
        m += pm;
        sx += pm * (double)p->x;
        sy += pm * (double)p->y;
    }
    if (m <= 0.0) return 0;
    *x = (float)(sx / m);
    *y = (float)(sy / m);
    return 1;
}

int design_thrust(const Craft *bp, float *x, float *y, float *dir) {
    int first = -1;
    double sum = 0.0, sx = 0.0, net = 0.0;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (is_engine(p) && p->stage >= 0 && (first < 0 || p->stage < first)) first = p->stage;
    }
    if (first < 0) return 0;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (!is_engine(p) || p->stage != first) continue;
        double t = (double)g_parts[p->def].thrust, sg = p->inv ? -1.0 : 1.0;
        float bot = p->y - (float)sg * part_h(p) * 0.5f;
        if (sum <= 0.0 || bot < *y) *y = bot;
        sum += t;
        sx += t * (double)p->x;
        net += t * sg;
    }
    if (sum <= 0.0) return 0;
    *x = (float)(sx / sum);
    *dir = net < 0.0 ? -1.0f : 1.0f;
    return 1;
}

float design_leg_gap(const Craft *bp) {
    int lab[CRAFT_MAX_PARTS];
    float worst = 0.0f;
    sim_label(bp, lab, 1);
    for (int i = 0; i < bp->nparts; i++) {
        if (g_parts[bp->parts[i].def].kind != PK_LEGS) continue;
        float foot = 1e9f;   // lowest foot on this piece, legs out
        for (int j = 0; j < bp->nparts; j++) {
            if (lab[j] != lab[i] || g_parts[bp->parts[j].def].kind != PK_LEGS) continue;
            Part out = bp->parts[j];
            out.anim = 1.0f;
            Vec2f f = part_leg_foot(&out);
            if (f.y < foot) foot = f.y;
        }
        for (int j = 0; j < bp->nparts; j++) {
            const Part *p = &bp->parts[j];
            if (lab[j] != lab[i] || !is_engine(p)) continue;
            float d = foot - (p->y - part_h(p) * 0.5f);
            if (d > worst) worst = d;
        }
    }
    return worst;
}
