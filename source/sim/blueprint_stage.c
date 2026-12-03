// blueprint_stage.c - automatic and manual staging for the builder.
#include <string.h>
#include "blueprint.h"
#include "simint.h"

// Number of stack decouplers on the tree path from `ref` to every part (a decoupler
// counts itself). Undirected walk over parent links.
static void stage_levels(const Craft *bp, int ref, int *lvl) {
    int queue[CRAFT_MAX_PARTS];
    int head = 0, tail = 0, i, hi = 0;
    for (i = 0; i < bp->nparts; i++) lvl[i] = -1;
    while (ref >= 0) {
        lvl[ref] = hi + (g_parts[bp->parts[ref].def].kind == PK_DECOUPLER);
        queue[tail++] = ref;
        while (head < tail) {
            int a = queue[head++];
            if (lvl[a] > hi) hi = lvl[a];
            for (i = 0; i < bp->nparts; i++) {
                int nb = (bp->parts[a].parent == i) || (bp->parts[i].parent == a);
                if (!nb || lvl[i] >= 0) continue;
                lvl[i] = lvl[a] + (g_parts[bp->parts[i].def].kind == PK_DECOUPLER);
                queue[tail++] = i;
            }
        }
        // a piece that is not joined on (the design has a gap) counts as below what is there
        for (ref = -1, i = 0; i < bp->nparts && ref < 0; i++)
            if (lvl[i] < 0) ref = i;
    }
}

static int assign(Craft *bp, const int *lvl, int L, int s, int what) {
    int i, any = 0;
    for (i = 0; i < bp->nparts; i++) {
        PartKind k = g_parts[bp->parts[i].def].kind;
        int hit = 0;
        switch (what) {
        case 0: hit = ((k == PK_ENGINE || k == PK_SRB) && lvl[i] == L) ||
                      (k == PK_DECOUPLER && lvl[i] == L + 1); break;
        case 1: hit = k == PK_SIDESEP && lvl[i] == L; break;
        case 2: hit = k == PK_SHELL && lvl[i] == L; break;
        case 3: hit = k == PK_LEGS && lvl[i] == L; break;
        default: hit = k == PK_CHUTE; break;
        }
        if (hit) {
            bp->parts[i].stage = (int8_t)s;
            any = 1;
        }
    }
    return any;
}

void blueprint_autostage(Craft *bp) {
    int lvl[CRAFT_MAX_PARTS];
    int i, ref = 0, K = 0, L, s = 0, w;
    if (bp->nparts == 0) return;
    for (i = 0; i < bp->nparts; i++)
        if (part_is_cmd(&bp->parts[i])) { ref = i; break; }
    stage_levels(bp, ref, lvl);
    for (i = 0; i < bp->nparts; i++) {
        PartKind k = g_parts[bp->parts[i].def].kind;
        bp->parts[i].stage = -1;
        if ((k == PK_ENGINE || k == PK_SRB || k == PK_DECOUPLER || k == PK_SIDESEP ||
             k == PK_SHELL || k == PK_LEGS) && lvl[i] > K)
            K = lvl[i];
    }
    for (L = K; L >= 0; L--)
        for (w = 0; w < 4; w++)
            if (assign(bp, lvl, L, s, w)) s++;
    assign(bp, lvl, 0, s, 4);
}

void blueprint_set_stage(Craft *bp, int i, int stage) {
    int used[CRAFT_MAX_PARTS + 2], map[CRAFT_MAX_PARTS + 2];
    int j, n = 0, mx = craft_max_stage(bp);
    if (i < 0 || i >= bp->nparts || !g_parts[bp->parts[i].def].stageable) return;
    if (stage < 0) stage = 0;
    if (stage > mx + 1) stage = mx + 1;
    if (stage > CRAFT_MAX_PARTS) stage = CRAFT_MAX_PARTS;
    bp->parts[i].stage = (int8_t)stage;
    memset(used, 0, sizeof used);
    for (j = 0; j < bp->nparts; j++)
        if (bp->parts[j].stage >= 0) used[bp->parts[j].stage] = 1;
    for (j = 0; j < CRAFT_MAX_PARTS + 2; j++) map[j] = used[j] ? n++ : -1;
    for (j = 0; j < bp->nparts; j++)
        if (bp->parts[j].stage >= 0) bp->parts[j].stage = (int8_t)map[bp->parts[j].stage];
}
