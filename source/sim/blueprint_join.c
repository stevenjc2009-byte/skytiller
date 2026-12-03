// blueprint_join.c - see blueprint_join.h.
#include <math.h>
#include <string.h>
#include "blueprint.h"
#include "blueprint_join.h"
#include "simint.h"

static int is_side(int att) { return att == ATT_SIDE_L || att == ATT_SIDE_R; }

static int root_of(const Craft *bp, int i) {
    for (int g = 0; g < bp->nparts && bp->parts[i].parent >= 0; g++) i = bp->parts[i].parent;
    return i;
}

int bpj_pieces(const Craft *bp, int *root) {
    int n = 0;
    for (int i = 0; i < bp->nparts; i++) {
        n += bp->parts[i].parent < 0;
        if (root) root[i] = root_of(bp, i);
    }
    return n;
}

int bpj_main(const Craft *bp) {
    for (int i = 0; i < bp->nparts; i++)
        if (part_is_cmd(&bp->parts[i])) return root_of(bp, i);
    return bp->nparts > 0 ? root_of(bp, 0) : -1;
}

int bpj_reroot(Craft *bp, int r) {
    int path[CRAFT_MAX_PARTS], n = 0;
    for (int i = r; i >= 0 && n < CRAFT_MAX_PARTS; i = bp->parts[i].parent) {
        path[n++] = i;
        if (bp->parts[i].parent >= 0 && is_side(bp->parts[i].attach)) return 0;
    }
    for (int k = n - 1; k > 0; k--) {   // from the old root down to r
        Part *was = &bp->parts[path[k]], *now = &bp->parts[path[k - 1]];
        was->parent = (int8_t)path[k - 1];
        was->attach = now->attach == ATT_TOP ? ATT_BOTTOM : ATT_TOP;
        was->attOff = 0.0f;
    }
    bp->parts[r].parent = -1;
    bp->parts[r].attach = ATT_ROOT;
    bp->parts[r].attOff = 0.0f;
    return 1;
}

void bpj_sort(Craft *bp, int *map) {
    static Part out[CRAFT_MAX_PARTS];
    int to[CRAFT_MAX_PARTS], n = 0;
    for (int i = 0; i < CRAFT_MAX_PARTS; i++) to[i] = -1;
    for (int any = 1; any;) {
        any = 0;
        for (int i = 0; i < bp->nparts; i++) {
            int p = bp->parts[i].parent;
            if (to[i] >= 0 || (p >= 0 && to[p] < 0)) continue;
            out[n] = bp->parts[i];
            if (p >= 0) out[n].parent = (int8_t)to[p];
            to[i] = n++;
            any = 1;
        }
    }
    memcpy(bp->parts, out, sizeof(Part) * (size_t)n);
    bp->nparts = n;
    if (map) memcpy(map, to, sizeof to);
}

static int node_free(const Craft *bp, int i, int which) {
    const Part *p = &bp->parts[i];
    if (!(g_parts[p->def].nodes & (which == ATT_TOP ? NODE_TOP : NODE_BOTTOM))) return 0;
    if (p->parent >= 0 && p->attach == (which == ATT_TOP ? ATT_BOTTOM : ATT_TOP)) return 0;
    for (int j = 0; j < bp->nparts; j++)
        if (bp->parts[j].parent == i && bp->parts[j].attach == which) return 0;
    return 1;
}

static int side_free(const Craft *bp, int i) {
    if (!(g_parts[bp->parts[i].def].nodes & NODE_SIDEOUT)) return 0;
    for (int j = 0; j < bp->nparts; j++)
        if (bp->parts[j].parent == i && is_side(bp->parts[j].attach) &&
            !(g_parts[bp->parts[j].def].nodes & NODE_RADIAL))
            return 0;
    return 1;
}

static void hang(Craft *bp, int child, int parent, int attach, float off) {
    Part *c = &bp->parts[child];
    c->parent = (int8_t)parent;
    c->attach = (uint8_t)attach;
    c->attOff = off;
}

// Join part b (of another piece) under part a, or a under b, if they touch. 1 = joined.
static int touch_join(Craft *bp, int a, int b, int mainRoot) {
    Part *A = &bp->parts[a], *B = &bp->parts[b];
    if (node_free(bp, a, ATT_BOTTOM) && node_free(bp, b, ATT_TOP) && fabsf(A->x - B->x) < 0.02f &&
        fabsf((A->y - part_h(A) * 0.5f) - (B->y + part_h(B) * 0.5f)) <= BPJ_TOL) {
        // the main piece stays where it is when it can
        int up = root_of(bp, b) == mainRoot;
        for (int k = 0; k < 2; k++, up = !up) {
            if (!bpj_reroot(bp, up ? a : b)) continue;
            if (up) hang(bp, a, b, ATT_TOP, 0.0f);
            else hang(bp, b, a, ATT_BOTTOM, 0.0f);
            return 1;
        }
        return 0;
    }
    if (side_free(bp, a) && !(g_parts[B->def].nodes & NODE_RADIAL)) {   // a = clamp, b = booster
        float dir = A->flip ? -1.0f : 1.0f, off = B->y - A->y;
        float x = A->x + dir * (blueprint_side_hw_for(A, B->def, off) + part_w(B) * 0.5f);
        if (fabsf(off) > part_h(B) * 0.5f || fabsf(x - B->x) > BPJ_TOL) return 0;
        if (!bpj_reroot(bp, b)) return 0;
        hang(bp, b, a, A->flip ? ATT_SIDE_L : ATT_SIDE_R, off);
        return 1;
    }
    return 0;
}

int bpj_join(Craft *bp, int *map) {
    int total = 0, root[CRAFT_MAX_PARTS];
    for (int i = 0; map && i < CRAFT_MAX_PARTS; i++) map[i] = i < bp->nparts ? i : -1;
    for (int any = 1; any && bpj_pieces(bp, root) > 1;) {
        int m = bpj_main(bp);
        any = 0;
        for (int a = 0; a < bp->nparts && !any; a++)
            for (int b = 0; b < bp->nparts && !any; b++)
                if (root[a] != root[b] && touch_join(bp, a, b, m)) any = 1;
        total += any;
    }
    if (total) bpj_sort(bp, map);
    return total;
}

int bpj_overlap(const Part *a, const Part *b) {
    if (g_parts[a->def].kind == PK_SHELL || g_parts[b->def].kind == PK_SHELL) return 0;
    return (part_w(a) + part_w(b)) * 0.5f - fabsf(a->x - b->x) > 0.03f &&
           (part_h(a) + part_h(b)) * 0.5f - fabsf(a->y - b->y) > 0.03f;
}

// Middle height of the piece with root r.
static float piece_mid(const Craft *bp, const int *root, int r) {
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < bp->nparts; i++) {
        if (root[i] != r) continue;
        float y = bp->parts[i].y, h = part_h(&bp->parts[i]) * 0.5f;
        if (y - h < lo) lo = y - h;
        if (y + h > hi) hi = y + h;
    }
    return (lo + hi) * 0.5f;
}

int bpj_push(Craft *bp) {
    int root[CRAFT_MAX_PARTS], moved = 0;
    if (bpj_pieces(bp, root) < 2) return 0;
    int m = bpj_main(bp);
    for (int pass = 0; pass < 8; pass++) {
        int any = 0;
        for (int i = 0; i < bp->nparts; i++)
            for (int j = 0; j < bp->nparts; j++) {
                const Part *a = &bp->parts[i], *b = &bp->parts[j];
                if (root[i] == root[j] || root[j] == m || !bpj_overlap(a, b)) continue;
                if (root[i] != m && i > j) continue;   // two loose pieces: one of them moves
                float d = (part_h(a) + part_h(b)) * 0.5f;
                d = piece_mid(bp, root, root[j]) <= piece_mid(bp, root, root[i]) ? (a->y - d) - b->y : (a->y + d) - b->y;
                for (int k = 0; k < bp->nparts; k++)
                    if (root[k] == root[j]) bp->parts[k].y += d;
                any = moved = 1;
            }
        if (!any) break;
    }
    return moved;
}
