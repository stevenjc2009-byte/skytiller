// blueprint_edit.c - see blueprint_edit.h: detach one part with gap close, graft it back
// at a node, and stage list edits. Pure C (host + 3DS).
#include <math.h>
#include <string.h>
#include "blueprint.h"
#include "blueprint_edit.h"

static int is_side(int att) { return att == ATT_SIDE_L || att == ATT_SIDE_R; }
static int is_stack(int att) { return att == ATT_TOP || att == ATT_BOTTOM; }

int bpe_twin(const Craft *bp, int i) {
    if (i < 0 || i >= bp->nparts) return -1;
    const Part *p = &bp->parts[i];
    if (fabsf(p->x) < 0.01f) return -1;
    for (int j = 0; j < bp->nparts; j++) {
        const Part *q = &bp->parts[j];
        if (j != i && q->def == p->def && fabsf(q->x + p->x) < 0.02f && fabsf(q->y - p->y) < 0.02f)
            return j;
    }
    return -1;
}

static int first_stack_child(const Craft *bp, int i) {
    for (int c = 0; c < bp->nparts; c++)
        if (bp->parts[c].parent == i && is_stack(bp->parts[c].attach)) return c;
    return -1;
}

int bpe_can_detach(const Craft *bp, int i) {
    if (i < 0 || i >= bp->nparts) return 0;
    return bp->parts[i].parent >= 0 || first_stack_child(bp, i) >= 0;
}

// Is node `which` (ATT_TOP / ATT_BOTTOM) of part r taken, not counting part `skip`?
static int node_taken(const Craft *bp, int r, int which, int skip) {
    const Part *R = &bp->parts[r];
    if (R->parent >= 0 && is_stack(R->attach)) {
        if (which == ATT_TOP && R->attach == ATT_BOTTOM) return 1;
        if (which == ATT_BOTTOM && R->attach == ATT_TOP) return 1;
    }
    for (int j = 0; j < bp->nparts; j++)
        if (j != skip && bp->parts[j].parent == r && bp->parts[j].attach == which) return 1;
    return 0;
}

// Could a part `def` hang from r at `attach` / side offset `off` (blueprint.c placement
// rules), ignoring part `skip` (the part being taken out)?
static int fits_on(const Craft *bp, int def, int r, int attach, float off, int skip) {
    const PartDef *nd = &g_parts[def], *rd = &g_parts[bp->parts[r].def];
    if (is_stack(attach)) {
        int top = attach == ATT_TOP;
        if (nd->nodes & NODE_RADIAL) return 0;
        if (!(rd->nodes & (top ? NODE_TOP : NODE_BOTTOM))) return 0;
        if (!(nd->nodes & (top ? NODE_BOTTOM : NODE_TOP))) return 0;
        return !node_taken(bp, r, attach, skip);
    }
    if (!is_side(attach)) return 0;
    if (nd->nodes & NODE_RADIAL)
        return (rd->nodes & NODE_SURFACE) && fabsf(off) <= part_h(&bp->parts[r]) * 0.5f + 1e-4f;
    int outer = bp->parts[r].flip ? ATT_SIDE_L : ATT_SIDE_R;
    if (!(rd->nodes & NODE_SIDEOUT) || attach != outer || fabsf(off) > nd->h * 0.5f + 1e-4f) return 0;
    for (int j = 0; j < bp->nparts; j++) {
        const Part *c = &bp->parts[j];
        if (j != skip && c->parent == r && is_side(c->attach) && !(g_parts[c->def].nodes & NODE_RADIAL))
            return 0;
    }
    return 1;
}

// Keep the parts in `keep` (1 = stays), root first, parents before children, otherwise in
// index order. map[old] = new index or -1. Parent links are remapped.
static void rebuild(Craft *bp, const int *keep, int *map) {
    static Part out[CRAFT_MAX_PARTS];
    int placed[CRAFT_MAX_PARTS], n = 0, any = 1;
    for (int i = 0; i < CRAFT_MAX_PARTS; i++) { map[i] = -1; placed[i] = 0; }
    for (int i = 0; i < bp->nparts; i++)
        if (keep[i] && bp->parts[i].parent < 0) { map[i] = n; out[n++] = bp->parts[i]; placed[i] = 1; break; }
    while (any) {
        any = 0;
        for (int i = 0; i < bp->nparts; i++) {
            int p = bp->parts[i].parent;
            if (!keep[i] || placed[i] || p < 0 || !placed[p]) continue;
            map[i] = n;
            out[n++] = bp->parts[i];
            placed[i] = 1;
            any = 1;
        }
    }
    for (int i = 0; i < n; i++) {
        int p = out[i].parent;
        out[i].parent = (int8_t)(p >= 0 ? map[p] : -1);
        if (out[i].parent < 0) { out[i].attach = ATT_ROOT; out[i].attOff = 0.0f; }
    }
    memcpy(bp->parts, out, sizeof(Part) * (size_t)n);
    bp->nparts = n;
}

static int detach_one(Craft *bp, int i, Craft *held, int *map) {
    int carry[CRAFT_MAX_PARTS], keep[CRAFT_MAX_PARTS];
    Part *P = &bp->parts[i];
    int Q = P->parent, A = P->attach, R = -1, out = 0;
    float o = P->attOff;
    if (!bpe_can_detach(bp, i)) return 0;
    // the replacement R takes P's place at Q's node
    for (int c = 0; c < bp->nparts && R < 0; c++) {
        const Part *C = &bp->parts[c];
        if (C->parent != i || !is_stack(C->attach)) continue;
        if (Q < 0) R = c;                                  // root: first stack child
        else if (is_stack(A)) { if (C->attach == A) R = c; }   // the stack continues through it
        else if (fits_on(bp, C->def, Q, A, o, i)) R = c;   // side node (side clamp)
    }
    if (R >= 0) {
        Part *r = &bp->parts[R];
        r->parent = (int8_t)Q;
        r->attach = (uint8_t)(Q < 0 ? ATT_ROOT : A);
        r->attOff = is_side(A) ? o : 0.0f;
    }
    // P's other children re-home onto R when they fit there, else they come with P
    memset(carry, 0, sizeof carry);
    carry[i] = 1;
    for (int c = 0; c < bp->nparts; c++) {
        Part *C = &bp->parts[c];
        if (C->parent != i || c == R) continue;
        if (R >= 0 && fits_on(bp, C->def, R, C->attach, is_side(C->attach) ? C->attOff : 0.0f, i))
            C->parent = (int8_t)R;
    }
    // everything still hanging from P (directly or below) comes with it
    for (int changed = 1; changed;) {
        changed = 0;
        for (int c = 0; c < bp->nparts; c++) {
            int p = bp->parts[c].parent;
            if (!carry[c] && p >= 0 && carry[p]) { carry[c] = 1; changed = 1; }
        }
    }
    if (held) {   // P first, then its carried subtree (parents before children)
        int hm[CRAFT_MAX_PARTS], tmp[CRAFT_MAX_PARTS];
        static Craft h;
        h = *bp;
        h.parts[i].parent = -1;
        for (int c = 0; c < h.nparts; c++) tmp[c] = carry[c];
        rebuild(&h, tmp, hm);
        *held = h;
    }
    for (int c = 0; c < bp->nparts; c++) {
        keep[c] = !carry[c];
        out += carry[c];
    }
    rebuild(bp, keep, map);
    blueprint_layout(bp);
    return out;
}

int bpe_detach(Craft *bp, int i, int symmetry, Craft *held, int *map) {
    int m1[CRAFT_MAX_PARTS], m2[CRAFT_MAX_PARTS], twin = -1, n0 = bp->nparts, n;
    if (i < 0 || i >= bp->nparts || !bpe_can_detach(bp, i)) return 0;
    if (symmetry) {
        twin = bpe_twin(bp, i);
        if (twin >= 0 && bp->parts[twin].parent < 0) twin = -1;
    }
    n = detach_one(bp, i, held, m1);
    if (n == 0) return 0;
    for (int k = 0; k < CRAFT_MAX_PARTS; k++) m2[k] = k < bp->nparts ? k : -1;
    if (twin >= 0 && m1[twin] >= 0) {
        static Craft drop;
        n += detach_one(bp, m1[twin], &drop, m2);
    }
    if (map)
        for (int k = 0; k < CRAFT_MAX_PARTS; k++) map[k] = k < n0 && m1[k] >= 0 ? m2[m1[k]] : -1;
    return n;
}

static int mirror_att(int a) {
    return a == ATT_SIDE_L ? ATT_SIDE_R : a == ATT_SIDE_R ? ATT_SIDE_L : a;
}

// Append held->parts[1..] under bp part `root` (held part 0); mirrored side attaches when `mir`.
static void graft_rest(Craft *bp, const Craft *held, int root, int mir) {
    int hm[CRAFT_MAX_PARTS];
    hm[0] = root;
    for (int k = 1; k < held->nparts; k++) {
        const Part *h = &held->parts[k];
        hm[k] = -1;
        if (bp->nparts >= CRAFT_MAX_PARTS || h->parent < 0 || hm[h->parent] < 0) continue;
        Part *p = &bp->parts[bp->nparts];
        *p = *h;
        p->parent = (int8_t)hm[h->parent];
        if (mir) p->attach = (uint8_t)mirror_att(h->attach);
        hm[k] = bp->nparts++;
    }
}

int bpe_graft(Craft *bp, const Craft *held, int parent, int attach, float off, int symmetry) {
    int n0 = bp->nparts;
    if (!held || held->nparts <= 0) return -1;
    const Part *h0 = &held->parts[0];
    if (bp->nparts + 2 * held->nparts > CRAFT_MAX_PARTS) symmetry = 0;   // no room for a whole twin: none
    int idx = blueprint_attach(bp, h0->def, parent, attach, off, symmetry);
    if (idx < 0) return -1;
    int twin = bp->nparts - n0 == 2 ? idx + 1 : -1;
    int radial = (g_parts[h0->def].nodes & NODE_RADIAL) != 0;
    bp->parts[idx].stage = h0->stage;
    if (!radial) bp->parts[idx].flip = h0->flip;
    if (twin >= 0) {
        bp->parts[twin].stage = h0->stage;
        if (!radial) bp->parts[twin].flip = h0->flip;
    }
    for (int k = 0; k < 2 && g_parts[h0->def].kind != PK_SHELL; k++) {   // keeps its size and fill
        Part *q = k ? (twin >= 0 ? &bp->parts[twin] : NULL) : &bp->parts[idx];
        if (!q) break;
        q->sizeW = h0->sizeW;
        q->sizeH = h0->sizeH;
        q->emptyFrac = h0->emptyFrac;
        q->fuel = h0->fuel;
    }
    graft_rest(bp, held, idx, 0);
    if (twin >= 0) graft_rest(bp, held, twin, 1);
    blueprint_layout(bp);
    return idx;
}

int bpe_stage_rows(const Craft *bp, int n) {
    int m = craft_max_stage(bp) + 1;
    return m > n ? m : n;
}

int bpe_stage_insert(Craft *bp, int n, int at) {
    if (at < 0) at = 0;
    if (at > n) at = n;
    for (int i = 0; i < bp->nparts; i++)
        if (bp->parts[i].stage >= at) bp->parts[i].stage++;
    return n + 1;
}

int bpe_stage_delete(Craft *bp, int n, int s) {
    if (s < 0 || s >= n) return n;
    for (int i = 0; i < bp->nparts; i++) {
        Part *p = &bp->parts[i];
        if (p->stage == s) p->stage = -1;
        else if (p->stage > s) p->stage--;
    }
    return n - 1;
}

void bpe_stage_move(Craft *bp, int from, int to) {
    if (from == to || from < 0 || to < 0) return;
    for (int i = 0; i < bp->nparts; i++) {
        Part *p = &bp->parts[i];
        int s = p->stage;
        if (s < 0) continue;
        if (s == from) s = to;
        else if (from < to && s > from && s <= to) s--;
        else if (from > to && s >= to && s < from) s++;
        p->stage = (int8_t)s;
    }
}

int bpe_stage_toggle(Craft *bp, int i, int s) {
    if (i < 0 || i >= bp->nparts || !g_parts[bp->parts[i].def].stageable) return -2;
    Part *p = &bp->parts[i];
    p->stage = (int8_t)(p->stage == s ? -1 : s);
    return p->stage;
}

int bpe_unstaged(const Craft *bp) {
    int n = 0;
    for (int i = 0; i < bp->nparts; i++)
        n += bp->parts[i].stage < 0 && g_parts[bp->parts[i].def].stageable;
    return n;
}

void bpe_stage_new_from(Craft *bp, int from) {
    int any = 0, first = -1, at;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (i >= from && p->stage < 0 && g_parts[p->def].stageable) any = 1;
        else if (p->stage >= 0 && g_parts[p->def].kind == PK_CHUTE && (first < 0 || p->stage < first))
            first = p->stage;
    }
    if (!any) return;
    at = first >= 0 ? first : craft_max_stage(bp) + 1;
    for (int i = 0; i < bp->nparts; i++)
        if (first >= 0 && bp->parts[i].stage >= first) bp->parts[i].stage++;
    for (int i = from; i < bp->nparts; i++)
        if (bp->parts[i].stage < 0 && g_parts[bp->parts[i].def].stageable) bp->parts[i].stage = (int8_t)at;
}
