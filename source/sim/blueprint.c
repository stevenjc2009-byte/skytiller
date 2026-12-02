// blueprint.c - builder logic: attach by nodes, radial + symmetry, overlap rejection,
// subtree removal and tree layout (picking: blueprint_pick.c, fairing halves: fairing.c).
#include <math.h>
#include <string.h>
#include "blueprint.h"
#include "simint.h"
#include "part_profile.h"
#include "fairing.h"

#define BP_OVERLAP_EPS 0.03f

void blueprint_clear(Craft *bp) {
    memset(bp, 0, sizeof *bp);
    bp->sas = 1;
    strcpy(bp->name, "ROCKET");
}

static void bp_init_part(Part *p, int def) {
    memset(p, 0, sizeof *p);
    p->def = (uint8_t)def;
    p->parent = -1;
    p->stage = -1;
    p->fuel = part_start_fill(def);   // a new part is catalogue size and full
    p->temp = SIM_T_SPAWN;
    p->exposed = 1.0f;
}

int blueprint_place_root(Craft *bp, int def) {
    if (!part_buildable(def) || bp->nparts != 0) return -1;
    bp_init_part(&bp->parts[0], def);
    bp->parts[0].attach = ATT_ROOT;
    bp->nparts = 1;
    blueprint_layout(bp);
    return 0;
}

static int is_side(int att) { return att == ATT_SIDE_L || att == ATT_SIDE_R; }

// Is part i's TOP (which == ATT_TOP) or BOTTOM node taken?
static int node_used(const Craft *bp, int i, int which) {
    const Part *p = &bp->parts[i];
    int j;
    if (p->parent >= 0 && !is_side(p->attach)) {
        if (which == ATT_TOP && p->attach == ATT_BOTTOM) return 1;
        if (which == ATT_BOTTOM && p->attach == ATT_TOP) return 1;
    }
    for (j = 0; j < bp->nparts; j++)
        if (bp->parts[j].parent == i && bp->parts[j].attach == which) return 1;
    return 0;
}

static int sideout_used(const Craft *bp, int i) {
    int j;
    for (j = 0; j < bp->nparts; j++) {
        const Part *c = &bp->parts[j];
        if (c->parent == i && is_side(c->attach) && !(g_parts[c->def].nodes & NODE_RADIAL))
            return 1;
    }
    return 0;
}

// The part's drawn silhouette (generated from its sprite by tools/gen_art.py), cached per part.
static const PartProfile *bp_profile(int pdef) {
    static const PartProfile *cache[P_COUNT];
    static uint8_t looked[P_COUNT];
    if (pdef < 0 || pdef >= P_COUNT) return NULL;
    if (!looked[pdef]) {
        cache[pdef] = g_parts[pdef].sprite ? part_profile_find(g_parts[pdef].sprite) : NULL;
        looked[pdef] = 1;
    }
    return cache[pdef];
}

static float taper_hw(const PartDef *d, float off) {
    float top = d->topW > 0.0f ? d->topW : d->w, bot = d->botW > 0.0f ? d->botW : d->w;
    float t = d->h > 0.0f ? (off + d->h * 0.5f) / d->h : 0.5f;
    return 0.5f * (bot + (top - bot) * clampf(t, 0.0f, 1.0f));
}

// Sprite row (from the image top) at part-local height `off`, clamped into the image.
static int prof_row(const PartProfile *pr, const PartDef *d, float off) {
    int r = (int)floorf((d->h * 0.5f - off) * (float)PART_PROFILE_PPM);
    return r < 0 ? 0 : r >= (int)pr->rows ? (int)pr->rows - 1 : r;
}

float blueprint_surface_hw(int pdef, float off) {
    const PartDef *d = &g_parts[pdef];
    const PartProfile *pr = bp_profile(pdef);
    if (!pr) return taper_hw(d, off);
    return (float)pr->hw2[prof_row(pr, d, off)] / (2.0f * (float)PART_PROFILE_PPM);
}

// Widest drawn row a side part of height h centred at `off` lies against: it touches there, clears the rest.
float blueprint_side_hw(int pdef, float off, float h) {
    const PartDef *d = &g_parts[pdef];
    const PartProfile *pr = bp_profile(pdef);
    int r, r0, r1, best = 0;
    if (!pr) {
        float a = taper_hw(d, off - h * 0.5f), b = taper_hw(d, off + h * 0.5f);
        return a > b ? a : b;
    }
    r0 = prof_row(pr, d, off + h * 0.5f - 1e-3f);
    r1 = prof_row(pr, d, off - h * 0.5f + 1e-3f);
    for (r = r0; r <= r1; r++)
        if (pr->hw2[r] > best) best = pr->hw2[r];
    return (float)best / (2.0f * (float)PART_PROFILE_PPM);
}

// Side half-width of the parent part P: a resized tank is a plain cylinder of its own width.
float blueprint_part_side_hw(const Part *P, float off, float h) {
    if (P->sizeW > 0.0f || P->sizeH > 0.0f) return part_w(P) * 0.5f;
    return blueprint_side_hw(P->def, off, h);
}

// A landing leg is one big piece hung from its hinge: slide it up or down until the whole hub is on the
// parent's side, so the leg never hangs off a bar or in mid-air. Other parts: `off` unchanged.
float blueprint_leg_off(int def, const Part *P, float off) {
    const PartDef *d = &g_parts[def];
    float hinge, lim;
    if (d->kind != PK_LEGS) return off;
    hinge = d->h * (0.5f - LEG_HINGE);                      // hinge below the leg's centre
    lim = part_h(P) * 0.5f - LEG_HUB * d->w;
    if (lim < 0.0f) lim = 0.0f;
    return clampf(off - hinge, -lim, lim) + hinge;
}

// Half-width of the parent where a side part touches it (legs: at the hinge hub).
float blueprint_side_hw_for(const Part *P, int def, float off) {
    const PartDef *d = &g_parts[def];
    if (d->kind == PK_LEGS) return blueprint_part_side_hw(P, off - d->h * (0.5f - LEG_HINGE), 2.0f * LEG_HUB * d->w);
    return blueprint_part_side_hw(P, off, d->h);
}

// Structural placement: node compatibility + free node. Fills centre and flip.
static int bp_place(const Craft *bp, int def, int parent, int attach, float off, float *x,
                    float *y, int *flip) {
    const PartDef *nd = &g_parts[def];
    const PartDef *pd;
    const Part *P;
    float dir;
    if (parent < 0 || parent >= bp->nparts || !part_buildable(def)) return 0;
    P = &bp->parts[parent];
    pd = &g_parts[P->def];
    *flip = 0;
    if (nd->kind == PK_SHELL) return fairing_shell_slot(bp, parent, attach, x, y, flip);
    if (attach == ATT_TOP || attach == ATT_BOTTOM) {
        int top = attach == ATT_TOP;
        if (nd->nodes & NODE_RADIAL) return 0;
        if (!(pd->nodes & (top ? NODE_TOP : NODE_BOTTOM))) return 0;
        if (!(nd->nodes & (top ? NODE_BOTTOM : NODE_TOP))) return 0;
        if (node_used(bp, parent, attach)) return 0;
        *x = P->x;
        *y = P->y + (top ? 1.0f : -1.0f) * (part_h(P) + nd->h) * 0.5f;
        return 1;
    }
    if (!is_side(attach)) return 0;
    dir = attach == ATT_SIDE_R ? 1.0f : -1.0f;
    if (nd->nodes & NODE_RADIAL) {
        if (!(pd->nodes & NODE_SURFACE) || fabsf(off) > part_h(P) * 0.5f + 1e-4f) return 0;
        *flip = attach == ATT_SIDE_L;
    } else {
        int outer = P->flip ? ATT_SIDE_L : ATT_SIDE_R;
        if (!(pd->nodes & NODE_SIDEOUT) || attach != outer) return 0;
        if (fabsf(off) > nd->h * 0.5f + 1e-4f || sideout_used(bp, parent)) return 0;
    }
    off = blueprint_leg_off(def, P, off);
    *x = P->x + dir * (blueprint_side_hw_for(P, def, off) + nd->w * 0.5f);
    *y = P->y + off;
    return 1;
}

// `skip`: the parent of a side part (its box is wider than a tapered body, the part sits on the surface).
// Fairing shell halves wrap the payload: they never block a part and are never blocked.
static int bp_overlaps(const Craft *bp, int def, float x, float y, int skip) {
    const PartDef *nd = &g_parts[def];
    int i;
    if (nd->kind == PK_SHELL) return 0;
    for (i = 0; i < bp->nparts; i++) {
        if (i == skip) continue;
        const Part *p = &bp->parts[i];
        if (g_parts[p->def].kind == PK_SHELL) continue;
        float ox = (nd->w + part_w(p)) * 0.5f - fabsf(x - p->x);
        float oy = (nd->h + part_h(p)) * 0.5f - fabsf(y - p->y);
        if (ox > BP_OVERLAP_EPS && oy > BP_OVERLAP_EPS) return 1;
    }
    return 0;
}

int blueprint_find_attach(const Craft *bp, int def, float px, float py, float radius,
                          int *parent, int *attach, float *offset) {
    static const int atts[4] = { ATT_TOP, ATT_BOTTOM, ATT_SIDE_R, ATT_SIDE_L };
    float best = radius * radius;
    int i, k, found = 0;
    if (!part_buildable(def)) return 0;
    for (i = 0; i < bp->nparts; i++) {
        const Part *P = &bp->parts[i];
        for (k = 0; k < 4; k++) {
            float off = 0.0f, x, y, d2;
            int flip;
            if (is_side(atts[k])) {
                float lim = (g_parts[def].nodes & NODE_RADIAL) ? part_h(P) * 0.5f
                                                                : g_parts[def].h * 0.5f;
                off = clampf(py - P->y, -lim, lim);
            }
            if (!bp_place(bp, def, i, atts[k], off, &x, &y, &flip)) continue;
            d2 = (x - px) * (x - px) + (y - py) * (y - py);
            if (d2 > best || bp_overlaps(bp, def, x, y, is_side(atts[k]) ? i : -1)) continue;
            best = d2;
            *parent = i;
            *attach = atts[k];
            *offset = off;
            found = 1;
        }
    }
    return found;
}

// Mirror of part i across x = 0: i itself when on the centre line, -1 if none.
static int bp_mirror(const Craft *bp, int i) {
    int j;
    const Part *p = &bp->parts[i];
    if (fabsf(p->x) < 0.01f) return i;
    for (j = 0; j < bp->nparts; j++) {
        const Part *q = &bp->parts[j];
        if (j != i && q->def == p->def && fabsf(q->x + p->x) < 0.02f &&
            fabsf(q->y - p->y) < 0.02f)
            return j;
    }
    return -1;
}

static int bp_add(Craft *bp, int def, int parent, int attach, float off) {
    float x, y;
    int flip;
    Part *p;
    if (bp->nparts >= CRAFT_MAX_PARTS) return -1;
    if (!bp_place(bp, def, parent, attach, off, &x, &y, &flip)) return -1;
    if (bp_overlaps(bp, def, x, y, is_side(attach) ? parent : -1)) return -1;
    p = &bp->parts[bp->nparts];
    bp_init_part(p, def);
    p->parent = (int8_t)parent;
    p->attach = (uint8_t)attach;
    p->flip = (uint8_t)flip;
    p->x = x;
    p->y = y;
    p->attOff = is_side(attach) && g_parts[def].kind != PK_SHELL ? off : 0.0f;
    bp->nparts++;
    if (g_parts[def].kind == PK_SHELL) fairing_shell_new(bp, bp->nparts - 1);
    return bp->nparts - 1;
}

int blueprint_attach(Craft *bp, int def, int parent, int attach, float offset, int symmetry) {
    int idx = bp_add(bp, def, parent, attach, offset);
    if (idx < 0) return -1;
    if (symmetry) {
        int mp = bp_mirror(bp, parent);
        if (mp >= 0 && (mp != parent || is_side(attach))) {
            int ta = attach == ATT_SIDE_R ? ATT_SIDE_L
                   : attach == ATT_SIDE_L ? ATT_SIDE_R : attach;
            if (!(mp == parent && ta == attach)) bp_add(bp, def, mp, ta, offset);
        }
    }
    blueprint_layout(bp);
    return idx;
}

void blueprint_remove(Craft *bp, int i, int symmetry) {
    int mark[CRAFT_MAX_PARTS];
    int j, m;
    if (i < 0 || i >= bp->nparts) return;
    if (bp->parts[i].parent < 0) {
        bp->nparts = 0;
        return;
    }
    memset(mark, 0, sizeof mark);
    mark[i] = 1;
    if (symmetry && (m = bp_mirror(bp, i)) >= 0 && bp->parts[m].parent >= 0) mark[m] = 1;
    for (j = 0; j < bp->nparts; j++) // parents always precede children
        if (bp->parts[j].parent >= 0 && mark[bp->parts[j].parent]) mark[j] = 1;
    for (j = 0; j < bp->nparts; j++)
        if (mark[j]) bp->parts[j].state |= PS_DESTROYED;
    craft_compact(bp);
    blueprint_layout(bp);
}

// Place every part on its parent's node. resetRoot: part 0 (a design's root) goes to (0,0);
// otherwise every root keeps where it is (a flying craft split into pieces).
static void layout_tree(Craft *bp, int resetRoot) {
    int i, pass;
    for (pass = 0; pass < 2; pass++) { // 2nd pass only matters if a parent follows a child
        for (i = 0; i < bp->nparts; i++) {
            Part *p = &bp->parts[i];
            const PartDef *d = &g_parts[p->def];
            const Part *P;
            float off;
            if (p->parent < 0) {
                if (i == 0 && resetRoot) p->x = p->y = 0.0f;
                continue;
            }
            P = &bp->parts[p->parent];
            if (d->kind == PK_SHELL) {   // on its base's top, against the centre line
                fairing_shell_pos(bp, p);
                continue;
            }
            switch (p->attach) {
            case ATT_TOP:
                p->x = P->x;
                p->y = P->y + (part_h(P) + part_h(p)) * 0.5f;
                break;
            case ATT_BOTTOM:
                p->x = P->x;
                p->y = P->y - (part_h(P) + part_h(p)) * 0.5f;
                break;
            case ATT_SIDE_R:
            case ATT_SIDE_L:
                off = blueprint_leg_off(p->def, P, p->attOff);
                p->x = P->x + (p->attach == ATT_SIDE_R ? 1.0f : -1.0f) * (blueprint_side_hw_for(P, p->def, off) + part_w(p) * 0.5f);
                p->y = P->y + off;
                if (d->nodes & NODE_RADIAL) p->flip = p->attach == ATT_SIDE_L;
                break;
            default:
                break;
            }
        }
    }
}

static float parts_bottom(const Craft *c) {
    float lo = 1e30f, cx, cy, w, h;
    int i;
    for (i = 0; i < c->nparts; i++) {
        if (c->parts[i].state & PS_HALF) continue;
        part_rect(&c->parts[i], &cx, &cy, &w, &h);
        if (cy - h * 0.5f < lo) lo = cy - h * 0.5f;
        if (g_parts[c->parts[i].def].kind == PK_LEGS && part_leg_foot(&c->parts[i]).y < lo)
            lo = part_leg_foot(&c->parts[i]).y;   // a landed craft stands on its feet
    }
    return lo;
}

int craft_relayout(Craft *c) {
    Part old[CRAFT_MAX_PARTS];
    float b0, dy;
    int i, moved = 0;
    Vec2d p0;
    if (!c->alive || c->nparts <= 0) return 0;
    memcpy(old, c->parts, sizeof(Part) * (size_t)c->nparts);
    b0 = parts_bottom(c);
    layout_tree(c, 0);
    dy = b0 - parts_bottom(c);   // keep the lowest point where it was: a landed craft stays on the ground
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].y += dy;
        if (fabsf(c->parts[i].x - old[i].x) > 1e-4f || fabsf(c->parts[i].y - old[i].y) > 1e-4f) moved = 1;
    }
    if (!moved) {
        memcpy(c->parts, old, sizeof(Part) * (size_t)c->nparts);
        return 0;
    }
    p0 = c->pos;
    craft_recompute(c);
    if (c->parked) c->parkRel = v2d_add(c->parkRel, v2d_sub(c->pos, p0));
    return 1;
}

void blueprint_layout(Craft *bp) {
    layout_tree(bp, 1);
    craft_update_shielding(bp);
}

int blueprint_validate(const Craft *bp, char *msg, int msgLen) {
    const char *r = 0;
    if (bp->nparts <= 0) r = "NO PARTS";
    else if (!craft_has_command(bp)) r = "NEEDS A COMMAND POD";
    if (r) {
        if (msg && msgLen > 0) {
            strncpy(msg, r, (size_t)msgLen - 1);
            msg[msgLen - 1] = 0;
        }
        return 0;
    }
    if (msg && msgLen > 0) msg[0] = 0;
    return 1;
}

void blueprint_stage_new(Craft *bp) {
    int i, any = 0, first = -1, at;
    for (i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (p->stage < 0 && g_parts[p->def].stageable) any = 1;
        else if (p->stage >= 0 && g_parts[p->def].kind == PK_CHUTE && (first < 0 || p->stage < first))
            first = p->stage;
    }
    if (!any) return;
    at = first >= 0 ? first : craft_max_stage(bp) + 1;
    for (i = 0; i < bp->nparts; i++)
        if (first >= 0 && bp->parts[i].stage >= first) bp->parts[i].stage++;
    for (i = 0; i < bp->nparts; i++)
        if (bp->parts[i].stage < 0 && g_parts[bp->parts[i].def].stageable)
            bp->parts[i].stage = (int8_t)at;
}
