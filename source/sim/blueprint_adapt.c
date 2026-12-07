// blueprint_adapt.c - see blueprint_adapt.h.
#include <math.h>
#include "blueprint.h"
#include "blueprint_adapt.h"
#include "blueprint_join.h"
#include "part_class.h"
#include "part_flip.h"

int bpa_joint_width(const Craft *bp, int parent, int attach, float *w) {
    PartJoints j;
    const Part *P;
    float top, bot;
    int hasTop, hasBot, want;
    if (!bp || parent < 0 || parent >= bp->nparts) return 0;
    if (attach != ATT_TOP && attach != ATT_BOTTOM) return 0;
    P = &bp->parts[parent];
    if (P->sizeW > 0.0f || P->sizeH > 0.0f) {   // a resized tank is a plain cylinder: both ends its width
        if (!part_resizable(P->def) || g_parts[P->def].kind != PK_TANK) return 0;
        if (w) *w = part_w(P);
        return 1;
    }
    part_joints(P->def, &j);
    if (j.side) return 0;
    top = j.topW; bot = j.botW; hasTop = j.hasTop; hasBot = j.hasBot;
    if (part_vflip(P)) {   // upside down: the top joint is the bottom one
        float tw = top;
        int th = hasTop;
        top = bot; hasTop = hasBot;
        bot = tw; hasBot = th;
    }
    want = attach == ATT_TOP ? hasTop : hasBot;
    if (!want) return 0;
    if (w) *w = attach == ATT_TOP ? top : bot;
    return 1;
}

int bpa_adapt_tank(Craft *bp, int idx) {
    Part *p, old;
    float jw, w;
    int cls, i;
    if (!bp || idx < 0 || idx >= bp->nparts) return 0;
    p = &bp->parts[idx];
    if (g_parts[p->def].kind != PK_TANK || p->sizeW > 0.0f || p->sizeH > 0.0f) return 0;   // fresh catalogue tanks only
    if (p->parent < 0 || (p->attach != ATT_TOP && p->attach != ATT_BOTTOM)) return 0;
    // the joint it hangs on: the parent's node on the side the tank is on
    if (!bpa_joint_width(bp, p->parent, p->attach, &jw)) return 0;
    cls = part_class_of(jw);
    if (cls < 0) return 0;   // a pod's nose, a cone: not one of the four widths
    w = part_class_width(cls);
    if (fabsf(w - g_parts[p->def].w) < 1e-3f) return 0;   // already the right width
    old = *p;
    part_set_size(p, w, g_parts[p->def].h);
    if (p->sizeW <= 0.0f) { *p = old; return 0; }
    p->fuel = part_fill0(p);
    blueprint_layout(bp);   // its own side parts move out with the wider body
    for (i = 0; i < bp->nparts; i++) {
        int a, anc = 0;
        if (i == idx || i == p->parent) continue;
        for (a = i; a >= 0; a = bp->parts[a].parent)   // its own stack and side parts are laid out against it
            if (a == idx) { anc = 1; break; }
        if (anc) continue;
        if (bpj_overlap(p, &bp->parts[i])) {   // would sink into another part: stay catalogue
            *p = old;
            blueprint_layout(bp);
            return 0;
        }
    }
    return 1;
}

int bpa_adapt_from(Craft *bp, int from) {
    int i, n = 0;
    if (!bp) return 0;
    if (from < 0) from = 0;
    for (i = from; i < bp->nparts; i++) n += bpa_adapt_tank(bp, i);
    return n;
}
