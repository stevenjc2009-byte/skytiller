// blueprint_pick.c - builder picking (moved out of blueprint.c 2026-12-02). Fairing shell halves
// wrap the payload, so a part inside a shell wins over the shell: pass 0 tries every other part,
// pass 1 the shells.
#include <math.h>
#include "blueprint.h"
#include "simint.h"

static int is_shell(const Part *p) { return g_parts[p->def].kind == PK_SHELL; }

int blueprint_pick(const Craft *bp, float px, float py) {
    int i, pass;
    for (pass = 0; pass < 2; pass++)
        for (i = bp->nparts - 1; i >= 0; i--) {
            const Part *p = &bp->parts[i];
            if (is_shell(p) != pass) continue;
            if (fabsf(px - p->x) <= part_w(p) * 0.5f && fabsf(py - p->y) <= part_h(p) * 0.5f) return i;
        }
    return -1;
}

// Touch pick: the exact hit when there is one, else the part whose rectangle is closest
// to (px,py) within `slop` metres (thin side clamps, legs and fins are only a few px wide).
int blueprint_pick_slop(const Craft *bp, float px, float py, float slop) {
    int i, best = blueprint_pick(bp, px, py);
    float bd = slop * slop;
    if (best >= 0) return best;
    for (i = bp->nparts - 1; i >= 0; i--) {
        const Part *p = &bp->parts[i];
        float dx = fabsf(px - p->x) - part_w(p) * 0.5f, dy = fabsf(py - p->y) - part_h(p) * 0.5f;
        float dd;
        if (dx < 0.0f) dx = 0.0f;
        if (dy < 0.0f) dy = 0.0f;
        dd = dx * dx + dy * dy;
        if (dd <= bd) { bd = dd; best = i; }
    }
    return best;
}

// Forgiving touch pick: every part counts as at least 2*minHalf wide and tall (metres: the builder
// passes ~5 px at the current zoom), so lamps, RCS, ladders and antennas can be grabbed at any
// zoom. Of the parts under the point the smallest box wins, so a small part sitting on a big one
// beats it; equal boxes: the later part. Fairing shell halves only when nothing else is there.
int blueprint_pick_min(const Craft *bp, float px, float py, float minHalf) {
    int i, pass;
    for (pass = 0; pass < 2; pass++) {
        int best = -1;
        float ba = 0.0f;
        for (i = bp->nparts - 1; i >= 0; i--) {
            const Part *p = &bp->parts[i];
            float hw = part_w(p) * 0.5f, hh = part_h(p) * 0.5f, a;
            if (is_shell(p) != pass) continue;
            if (hw < minHalf) hw = minHalf;
            if (hh < minHalf) hh = minHalf;
            if (fabsf(px - p->x) > hw || fabsf(py - p->y) > hh) continue;
            a = hw * hh;
            if (best < 0 || a < ba) { best = i; ba = a; }
        }
        if (best >= 0) return best;
    }
    return -1;
}
