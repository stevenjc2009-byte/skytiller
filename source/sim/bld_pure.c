// bld_pure.c - see bld_pure.h.
#include "bld_pure.h"

unsigned bld_design_sig(const Craft *bp) {
    unsigned h = 2166136261u ^ (unsigned)bp->nparts;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        unsigned v[5] = { p->def, (unsigned)(p->parent + 1), p->attach, (unsigned)(p->stage + 1),
                          (unsigned)(int)(p->attOff * 1000.0f) };
        for (int k = 0; k < 5; k++) h = (h ^ v[k]) * 16777619u;
        if (p->paint) h = (h ^ p->paint) * 16777619u;
        if (p->flip) h = (h ^ 0x9E37u) * 16777619u;
        if (p->sizeW != 0.0f || p->sizeH != 0.0f)
            h = (h ^ (unsigned)(int)(p->sizeW * 1000.0f) ^ ((unsigned)(int)(p->sizeH * 1000.0f) << 11)) * 16777619u;
        if (p->emptyFrac != 0.0f) h = (h ^ (unsigned)(int)(p->emptyFrac * 1000.0f) ^ 0x51ED0000u) * 16777619u;
    }
    return h;
}

void bld_flip_pair(Craft *bp, int i, int m) {
    bp->parts[i].flip ^= 1;
    if (m >= 0) bp->parts[m].flip = bp->parts[i].flip;
}
