// blueprint_edit.c - see blueprint_edit.h: detach one part (the rest stays where it is), graft
// it back at a node, and stage list edits. Pure C (host + 3DS).
#include <math.h>
#include <string.h>
#include "blueprint.h"
#include "blueprint_edit.h"
#include "blueprint_join.h"

static int is_side(int att) { return att == ATT_SIDE_L || att == ATT_SIDE_R; }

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

static Craft s_was;   // for putting a refused edit back

// Is node `which` (ATT_TOP / ATT_BOTTOM) of part r taken?
static int node_taken(const Craft *bp, int r, int which) {
    const Part *R = &bp->parts[r];
    if (R->parent >= 0 && R->attach == (which == ATT_TOP ? ATT_BOTTOM : ATT_TOP)) return 1;
    for (int j = 0; j < bp->nparts; j++)
        if (bp->parts[j].parent == r && bp->parts[j].attach == which) return 1;
    return 0;
}

// Does child C come along when its parent is taken out? Surface parts (fins, legs, clamps...)
// and fairing halves do; stack parts and a booster on a clamp stay behind where they are.
static int comes_along(const Part *C) {
    return is_side(C->attach) &&
           ((g_parts[C->def].nodes & NODE_RADIAL) || g_parts[C->def].kind == PK_SHELL);
}

// carry[] = 1 for part i and all that hangs on it: only its own surface parts and what they
// hold, or (whole) its whole subtree. Returns the number of parts carried.
static int carried(const Craft *bp, int i, int whole, int *carry) {
    int n = 1;
    memset(carry, 0, sizeof(int) * CRAFT_MAX_PARTS);
    carry[i] = 1;
    for (int changed = 1; changed;) {
        changed = 0;
        for (int c = 0; c < bp->nparts; c++) {
            const Part *C = &bp->parts[c];
            if (carry[c] || C->parent < 0 || !carry[C->parent]) continue;
            if (!whole && C->parent == i && !comes_along(C)) continue;
            carry[c] = 1;
            n++;
            changed = 1;
        }
    }
    return n;
}

int bpe_can_detach(const Craft *bp, int i) {
    int carry[CRAFT_MAX_PARTS];
    if (i < 0 || i >= bp->nparts) return 0;
    return carried(bp, i, 0, carry) < bp->nparts;
}

// Keep the parts in `keep` (1 = stays), parents before children, otherwise in index order.
// map[old] = new index or -1. Parent links are remapped; a part whose parent is gone becomes
// the root of its own piece, right where it is.
static void rebuild(Craft *bp, const int *keep, int *map) {
    static Part out[CRAFT_MAX_PARTS];
    int n = 0;
    for (int i = 0; i < CRAFT_MAX_PARTS; i++) map[i] = -1;
    for (int any = 1; any;) {
        any = 0;
        for (int i = 0; i < bp->nparts; i++) {
            int p = bp->parts[i].parent;
            if (!keep[i] || map[i] >= 0 || (p >= 0 && keep[p] && map[p] < 0)) continue;
            out[n] = bp->parts[i];
            out[n].parent = (int8_t)(p >= 0 && keep[p] ? map[p] : -1);
            if (out[n].parent < 0) { out[n].attach = ATT_ROOT; out[n].attOff = 0.0f; }
            map[i] = n++;
            any = 1;
        }
    }
    memcpy(bp->parts, out, sizeof(Part) * (size_t)n);
    bp->nparts = n;
}

static int detach_one(Craft *bp, int i, int whole, Craft *held, int *map) {
    int carry[CRAFT_MAX_PARTS], keep[CRAFT_MAX_PARTS], out = carried(bp, i, whole, carry);
    if (out >= bp->nparts) return 0;
    if (held) {   // P first, then what comes with it (parents before children)
        int hm[CRAFT_MAX_PARTS];
        static Craft h;
        h = *bp;
        h.parts[i].parent = -1;
        if (i != 0) {   // P goes first so it becomes held->parts[0]
            Part t = h.parts[0];
            h.parts[0] = h.parts[i];
            h.parts[i] = t;
            int c0 = carry[0];
            carry[0] = carry[i];
            carry[i] = c0;
            for (int c = 0; c < h.nparts; c++) {
                int q = h.parts[c].parent;
                if (q == 0 || q == i) h.parts[c].parent = (int8_t)(q == 0 ? i : 0);
            }
        }
        rebuild(&h, carry, hm);
        *held = h;
        if (i != 0) {
            int c0 = carry[0];
            carry[0] = carry[i];
            carry[i] = c0;
        }
    }
    for (int c = 0; c < bp->nparts; c++) keep[c] = !carry[c];
    rebuild(bp, keep, map);
    craft_update_shielding(bp);
    return out;
}

// Is part i in the main piece?
static int in_main(const Craft *bp, int i) {
    int m = bpj_main(bp);
    while (i >= 0 && bp->parts[i].parent >= 0) i = bp->parts[i].parent;
    return i == m;
}

static int detach_sym(Craft *bp, int i, int symmetry, int whole, Craft *held, int *map) {
    int m1[CRAFT_MAX_PARTS], m2[CRAFT_MAX_PARTS], twin = -1, n0 = bp->nparts, n;
    if (i < 0 || i >= bp->nparts) return 0;
    if (symmetry) {
        twin = bpe_twin(bp, i);
        if (twin >= 0 && whole && bp->parts[twin].parent >= 0) twin = -1;   // not a loose piece
        if (twin >= 0 && in_main(bp, twin) && !in_main(bp, i)) twin = -1;   // never take the main piece with a loose one
    }
    n = detach_one(bp, i, whole, held, m1);
    if (n == 0) return 0;
    for (int k = 0; k < CRAFT_MAX_PARTS; k++) m2[k] = k < bp->nparts ? k : -1;
    if (twin >= 0 && m1[twin] >= 0) n += detach_one(bp, m1[twin], whole, NULL, m2);
    if (map)
        for (int k = 0; k < CRAFT_MAX_PARTS; k++) map[k] = k < n0 && m1[k] >= 0 ? m2[m1[k]] : -1;
    return n;
}

int bpe_detach(Craft *bp, int i, int symmetry, Craft *held, int *map) {
    return detach_sym(bp, i, symmetry, 0, held, map);
}

// The end of root r's piece that faces the main piece: its highest part with a free top when
// the piece is below, its lowest with a free bottom when above; r itself if none.
static int facing_end(const Craft *bp, int r, int m) {
    int root[CRAFT_MAX_PARTS], best = r, found = 0;
    int below = bp->parts[r].y < bp->parts[m].y;
    bpj_pieces(bp, root);
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        int node = below ? NODE_TOP : NODE_BOTTOM, att = below ? ATT_TOP : ATT_BOTTOM;
        if (root[i] != r || fabsf(p->x - bp->parts[r].x) > 0.02f) continue;
        if (!(g_parts[p->def].nodes & node) || node_taken(bp, i, att)) continue;
        if (!found || (below ? p->y > bp->parts[best].y : p->y < bp->parts[best].y)) best = i;
        found = 1;
    }
    return best;
}

int bpe_detach_piece(Craft *bp, int i, int symmetry, Craft *held, int *map) {
    int root[CRAFT_MAX_PARTS], m = bpj_main(bp), e, n;
    if (i < 0 || i >= bp->nparts || bpj_pieces(bp, root) < 2 || root[i] == m) return 0;
    Craft *was = &s_was;
    *was = *bp;
    e = facing_end(bp, root[i], m);
    if (symmetry) {
        int t = bpe_twin(bp, e);   // the mirrored piece is taken by the same end
        if (t >= 0 && root[t] != root[e] && root[t] != m) bpj_reroot(bp, t);
    }
    if (!bpj_reroot(bp, e)) e = root[i];
    n = detach_sym(bp, e, symmetry, 1, held, map);
    if (n == 0) *bp = *was;
    return n;
}

#define MOVE_LIMIT 150.0f

int bpe_move_piece(Craft *bp, int i, float dx, float dy, int symmetry) {
    int root[CRAFT_MAX_PARTS], m = bpj_main(bp), n = 1, t = -1;
    if (i < 0 || i >= bp->nparts || bpj_pieces(bp, root) < 2 || root[i] == m) return 0;
    if (symmetry && (t = bpe_twin(bp, i)) >= 0) t = root[t];
    if (t == root[i] || t == m) t = -1;
    n += t >= 0;
    Craft *was = &s_was;
    *was = *bp;
    for (int k = 0; k < bp->nparts; k++) {
        if (root[k] != root[i] && root[k] != t) continue;
        bp->parts[k].x += root[k] == t ? -dx : dx;
        bp->parts[k].y += dy;
        if (fabsf(bp->parts[k].x) > MOVE_LIMIT || fabsf(bp->parts[k].y) > MOVE_LIMIT) {   // save limit is 200
            *bp = *was;
            return 0;
        }
    }
    for (int k = 0; k < bp->nparts; k++)
        for (int j = 0; j < bp->nparts; j++)
            if (root[j] != root[k] && bpj_overlap(&bp->parts[k], &bp->parts[j])) {
                *bp = *was;
                return 0;
            }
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

// Which grafted copy part i belongs to: the index of the copy's first part.
static int copy_of(const Craft *bp, int i, int n0) {
    while (bp->parts[i].parent >= n0) i = bp->parts[i].parent;
    return i;
}

// Does any part from index n0 on sink into an older part (or into the other copy)? A side part
// may sit into the part it hangs on.
static int graft_overlaps(const Craft *bp, int n0) {
    for (int i = n0; i < bp->nparts; i++)
        for (int j = i + 1; j < bp->nparts; j++)
            if (copy_of(bp, i, n0) != copy_of(bp, j, n0) && bpj_overlap(&bp->parts[i], &bp->parts[j]))
                return 1;
    for (int i = n0; i < bp->nparts; i++)
        for (int j = 0; j < n0; j++) {
            if (bp->parts[i].parent == j && is_side(bp->parts[i].attach)) continue;
            if (bpj_overlap(&bp->parts[i], &bp->parts[j])) return 1;
        }
    return 0;
}

int bpe_graft(Craft *bp, const Craft *held, int parent, int attach, float off, int symmetry) {
    int n0 = bp->nparts;
    if (!held || held->nparts <= 0) return -1;
    if (bp->nparts + held->nparts > CRAFT_MAX_PARTS) return -1;   // no room for all of it: place none, never drop some
    const Part *h0 = &held->parts[0];
    if (bp->nparts + 2 * held->nparts > CRAFT_MAX_PARTS) symmetry = 0;   // no room for a whole twin: none
    s_was = *bp;
    blueprint_place_like(h0);
    int idx = blueprint_attach(bp, h0->def, parent, attach, off, symmetry);
    blueprint_place_like(NULL);
    if (idx < 0) return -1;
    int twin = bp->nparts - n0 == 2 ? idx + 1 : -1;
    int radial = (g_parts[h0->def].nodes & NODE_RADIAL) != 0;
    bp->parts[idx].stage = h0->stage;
    bp->parts[idx].paint = h0->paint;
    if (!radial) bp->parts[idx].flip = h0->flip;
    if (twin >= 0) {
        bp->parts[twin].stage = h0->stage;
        bp->parts[twin].paint = h0->paint;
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
    if (graft_overlaps(bp, n0)) {
        *bp = s_was;
        return -1;
    }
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

// ---- parked loose parts (2026-12-07) ----
int bpe_fresh(Craft *held, int def) {
    blueprint_clear(held);
    return part_buildable(def) && blueprint_place_root(held, def) == 0;
}

// Distance from (x,y) to the box of part p (0 inside it).
static float dist_to_box(const Part *p, float x, float y) {
    float dx = fabsf(x - p->x) - part_w(p) * 0.5f, dy = fabsf(y - p->y) - part_h(p) * 0.5f;
    if (dx < 0.0f) dx = 0.0f;
    if (dy < 0.0f) dy = 0.0f;
    return sqrtf(dx * dx + dy * dy);
}

int bpe_can_park(const Craft *bp, const Craft *held, float x, float y) {
    if (!held || held->nparts <= 0 || bp->nparts <= 0) return 0;
    if (bp->nparts + held->nparts > CRAFT_MAX_PARTS) return 0;
    const Part *h0 = &held->parts[0];
    if (g_parts[h0->def].kind == PK_SHELL) return 0;
    int main = bpj_main(bp), near = 0;
    int root[CRAFT_MAX_PARTS];
    bpj_pieces(bp, root);
    for (int i = 0; i < bp->nparts; i++)
        if (root[i] == main && dist_to_box(&bp->parts[i], x, y) <= BPE_PARK_REACH) { near = 1; break; }
    if (!near) return 0;
    for (int k = 0; k < held->nparts; k++) {
        Part q = held->parts[k];
        q.x = x + (q.x - h0->x);
        q.y = y + (q.y - h0->y);
        for (int j = 0; j < bp->nparts; j++)
            if (bpj_overlap(&q, &bp->parts[j])) return 0;
    }
    return 1;
}

int bpe_park(Craft *bp, const Craft *held, float x, float y) {
    if (!bpe_can_park(bp, held, x, y)) return -1;
    const Part *h0 = &held->parts[0];
    int n0 = bp->nparts;
    for (int k = 0; k < held->nparts; k++) {
        Part *p = &bp->parts[n0 + k];
        *p = held->parts[k];
        p->x = x + (held->parts[k].x - h0->x);
        p->y = y + (held->parts[k].y - h0->y);
        if (k == 0 || held->parts[k].parent < 0) {   // part 0 is the new loose piece's root
            p->parent = -1;
            p->attach = ATT_ROOT;
            p->attOff = 0.0f;
        } else {
            p->parent = (int8_t)(n0 + held->parts[k].parent);
        }
    }
    bp->nparts = n0 + held->nparts;
    blueprint_layout(bp);
    return n0;
}

int bpe_main_copy(const Craft *bp, Craft *out) {
    int root[CRAFT_MAX_PARTS], map[CRAFT_MAX_PARTS], n = 0;
    *out = *bp;
    if (bp->nparts <= 0 || bpj_pieces(bp, root) < 2) return 0;
    int m = bpj_main(bp);
    for (int i = 0; i < bp->nparts; i++) map[i] = root[i] == m ? n++ : -1;
    for (int i = 0; i < bp->nparts; i++) {
        if (map[i] < 0) continue;
        out->parts[map[i]] = bp->parts[i];
        out->parts[map[i]].parent = (int8_t)(bp->parts[i].parent >= 0 ? map[bp->parts[i].parent] : -1);
    }
    out->nparts = n;
    bpj_sort(out, NULL);
    return bp->nparts - n;
}
