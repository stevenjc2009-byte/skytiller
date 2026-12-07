// collide_craft.c - see collide_craft.h. Contact is found in craft A's frame (part boxes, SAT),
// swept over a few sub-steps so a thin antenna does not tunnel; the crafts are rewound to the
// first overlapping sub-step, take one impulse, and are replayed to the end of the step.
#include <math.h>
#include <string.h>
#include "collide_craft.h"
#include "debris.h"
#include "dock.h"
#include "staging.h"
#include "collide_int.h"
#include "simint.h"

#define REACH_EXTRA 10.0f    // m: what an open wing / mast can reach beyond halfExtent (deployLen <= 6)

// ex0..ey1: the box that holds every box's circle (cx +- r, cy +- r) - pair_hit's quick reject.
typedef struct { CcBox *b; int n; float rad; float ex0, ex1, ey0, ey1; } Boxes;
typedef CcHit Hit;

// Boxes built this step (CRAFT-local, so they stay right while crafts move). Two blocks are shared by
// the crafts that fit, the last two are scratch for one pair when a step needs more than that.
static CcBox s_pool[CC_MAX_BOX * 4];
static Boxes s_bx[WORLD_MAX_CRAFTS];   // b NULL = not built yet
static int s_used;
// pair_hit scratch: the boxes of B that are in reach (centre in A's frame, index)
static float s_jx[CC_MAX_BOX], s_jy[CC_MAX_BOX];
static int s_jn[CC_MAX_BOX];
#define CC_REJECT_MARGIN 1e-3f   // m

static void add_box(Boxes *bx, const Craft *c, float cx, float cy, float w, float h, int part) {
    CcBox *b;
    if (bx->n >= CC_MAX_BOX) return;
    b = &bx->b[bx->n++];
    b->cx = cx - c->com.x;
    b->cy = cy - c->com.y;
    b->hw = w * 0.5f;
    b->hh = h * 0.5f;
    b->r = sqrtf(b->hw * b->hw + b->hh * b->hh);
    b->part = part;
    {
        float e = sqrtf(b->cx * b->cx + b->cy * b->cy) + b->r;
        if (e > bx->rad) bx->rad = e;
    }
    if (b->cx - b->r < bx->ex0) bx->ex0 = b->cx - b->r;
    if (b->cx + b->r > bx->ex1) bx->ex1 = b->cx + b->r;
    if (b->cy - b->r < bx->ey0) bx->ey0 = b->cy - b->r;
    if (b->cy + b->r > bx->ey1) bx->ey1 = b->cy + b->r;
}

static void build(const Craft *c, Boxes *bx, CcBox *mem) {
    int i, k;
    bx->b = mem;
    bx->n = 0;
    bx->rad = 0.0f;
    bx->ex0 = bx->ey0 = 1e30f;
    bx->ex1 = bx->ey1 = -1e30f;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        float cx, cy, w, h;
        if (!part_alive(p)) continue;
        part_rect(p, &cx, &cy, &w, &h);
        add_box(bx, c, cx, cy, w, h, i);
        if (d->kind == PK_SOLAR && d->deployLen > 0.0f && p->anim > 0.0f) {
            float L = d->deployLen * leg_ext(p->anim), dir = (p->flip ? -1.0f : 1.0f) * (p->inv ? -1.0f : 1.0f);
            if (L >= 0.04f) add_box(bx, c, p->x + dir * (d->w * 0.5f + L * 0.5f), p->y, L, d->h * 0.85f, i);
        } else if (d->kind == PK_ANTENNA && p->anim > 0.001f) {
            PieceGeom g[3];
            int n = debris_antenna_geom(p, g);
            for (k = 0; k < n; k++) {
                float cs = fabsf(cosf(g[k].rot)), sn = fabsf(sinf(g[k].rot));
                if (g[k].type == SH_BODY) continue;   // the body is the part rectangle
                add_box(bx, c, g[k].x, g[k].y, g[k].w * cs + g[k].h * sn, g[k].w * sn + g[k].h * cs, i);
            }
        } else if (d->kind == PK_LEGS && p->anim > 0.001f) {
            Vec2f hg = part_leg_hinge(p), ft = part_leg_foot(p);
            add_box(bx, c, (hg.x + ft.x) * 0.5f, (hg.y + ft.y) * 0.5f, fabsf(ft.x - hg.x) + 0.3f,
                    fabsf(ft.y - hg.y) + 0.3f, i);
        } else if (d->kind == PK_DRILL && d->deployLen > 0.0f && p->anim > 0.0f) {   // as cd_draw_drill
            float L = d->deployLen * leg_ext(p->anim), dir = (p->flip ? -1.0f : 1.0f) * (p->inv ? -1.0f : 1.0f);
            float sy = p->inv ? -1.0f : 1.0f;   // a turned part's bit points up
            if (L >= 0.03f) add_box(bx, c, p->x + dir * 0.027f, p->y - sy * (d->h + L) * 0.5f, (d->w - 0.072f) * 0.714f, L, i);
        }
    }
}

int collide_craft_boxes(const Craft *c, CcBox *out, float *radius) {
    Boxes bx;
    build(c, &bx, out);
    if (radius) *radius = bx.rad;
    return bx.n;
}

// Boxes of craft ci, built once per step. A craft that lost a part this step is built again.
static const Boxes *boxes_of(const World *w, int ci, int scratch) {
    static Boxes tmp[2];
    const Craft *c = &w->crafts[ci];
    if (s_bx[ci].b && !c->needSplit) return &s_bx[ci];
    if (c->needSplit || s_used > CC_MAX_BOX) {
        build(c, &tmp[scratch], s_pool + CC_MAX_BOX * (2 + scratch));
        return &tmp[scratch];
    }
    build(c, &s_bx[ci], s_pool + s_used);
    s_used += s_bx[ci].n;
    return &s_bx[ci];
}

const CcBox *collide_craft_shared_boxes(const World *w, int ci, int *n, float *rad) {
    const Boxes *bx = boxes_of(w, ci, 0);
    *n = bx->n;
    *rad = bx->rad;
    return bx->b;
}

double collide_craft_share(int def, int other) {
    double t = (double)g_parts[def].crashTol, o = (double)g_parts[other].crashTol;
    return o < t ? (o / t) * (o / t) : 1.0;
}

// SAT of box b (centre bx, by in A's frame, turned by (cs, sn)) against box a. Normal points A -> B.
static int sat(const CcBox *a, const CcBox *b, float bx, float by, float cs, float sn, Hit *h) {
    float dx = bx - a->cx, dy = by - a->cy, rr = a->r + b->r, ac = fabsf(cs), as = fabsf(sn);
    float d[4], s[4], nx, ny, best = 0.0f, px = 0.0f, py = 0.0f;
    int k, m = 0, cnt = 0, sx, sy;
    if (dx * dx + dy * dy >= rr * rr) return 0;
    s[0] = dx;                   d[0] = a->hw + b->hw * ac + b->hh * as - fabsf(s[0]);
    s[1] = dy;                   d[1] = a->hh + b->hw * as + b->hh * ac - fabsf(s[1]);
    s[2] = dx * cs + dy * sn;    d[2] = a->hw * ac + a->hh * as + b->hw - fabsf(s[2]);
    s[3] = -dx * sn + dy * cs;   d[3] = a->hw * as + a->hh * ac + b->hh - fabsf(s[3]);
    for (k = 0; k < 4; k++) {
        if (d[k] <= 0.0f) return 0;
        if (d[k] < d[m]) m = k;
    }
    nx = m == 0 ? 1.0f : m == 1 ? 0.0f : m == 2 ? cs : -sn;
    ny = m == 0 ? 0.0f : m == 1 ? 1.0f : m == 2 ? sn : cs;
    if (s[m] < 0.0f) { nx = -nx; ny = -ny; }
    for (k = 0; k < 2; k++) {   // two passes: find the extreme projection, then average the corners near it
        float ext = k ? best : 1e30f;
        for (sx = -1; sx <= 1; sx += 2)
            for (sy = -1; sy <= 1; sy += 2) {
                float qx, qy, pj;
                if (m < 2) {   // B's corner furthest into A (along -n)
                    qx = bx + (float)sx * b->hw * cs - (float)sy * b->hh * sn;
                    qy = by + (float)sx * b->hw * sn + (float)sy * b->hh * cs;
                    pj = qx * nx + qy * ny;
                } else {       // A's corner furthest into B (along +n)
                    qx = a->cx + (float)sx * a->hw;
                    qy = a->cy + (float)sy * a->hh;
                    pj = -(qx * nx + qy * ny);
                }
                if (!k) { if (pj < ext) { ext = pj; best = pj; } }
                else if (pj <= ext + 0.05f) { px += qx; py += qy; cnt++; }
            }
        if (!k) best = ext;
    }
    h->depth = d[m];
    h->nx = nx;
    h->ny = ny;
    h->px = cnt ? px / (float)cnt : bx;
    h->py = cnt ? py / (float)cnt : by;
    return 1;
}

// A person steps over landing legs: solid legs would fence them off from the pod on the ground.
static int walks_past(const Craft *A, const Craft *B, int pa, int pb) {
    return (A->kind == CRAFT_ASTRONAUT && g_parts[B->parts[pb].def].kind == PK_LEGS) ||
           (B->kind == CRAFT_ASTRONAUT && g_parts[A->parts[pa].def].kind == PK_LEGS);
}

// Deepest box overlap of the two crafts when the step is f of the way through (0 start .. 1 end).
static int pair_hit(const Craft *A, const Craft *B, const Boxes *ba, const Boxes *bb, double dt, double f, Hit *best) {
    double k = dt * (1.0 - f), ra = A->rot - A->angv * k, rb = B->rot - B->angv * k;
    Vec2d pa = v2d_sub(A->pos, v2d_scale(A->vel, k)), pb = v2d_sub(B->pos, v2d_scale(B->vel, k));
    Vec2d t = v2d_rot(v2d_sub(pb, pa), -ra);
    float cs = (float)cos(rb - ra), sn = (float)sin(rb - ra);
    int i, j, found = 0;
    float tx = (float)t.x, ty = (float)t.y;
    int m, nj = 0;
    Hit h;
    // B's box centres in A's frame, once per sub-step; a box of B that no circle of A can reach is dropped
    // (the circle test in sat() would turn it away anyway: the 1 mm margin is far above float rounding).
    for (j = 0; j < bb->n; j++) {
        const CcBox *b = &bb->b[j];
        float bx = tx + cs * b->cx - sn * b->cy, by = ty + sn * b->cx + cs * b->cy;
        if (bx > ba->ex1 + b->r + CC_REJECT_MARGIN || bx < ba->ex0 - b->r - CC_REJECT_MARGIN ||
            by > ba->ey1 + b->r + CC_REJECT_MARGIN || by < ba->ey0 - b->r - CC_REJECT_MARGIN) continue;
        s_jx[nj] = bx;
        s_jy[nj] = by;
        s_jn[nj++] = j;
    }
    for (i = 0; i < ba->n; i++)
        for (m = 0; m < nj; m++) {
            j = s_jn[m];
            if (!walks_past(A, B, ba->b[i].part, bb->b[j].part) && sat(&ba->b[i], &bb->b[j], s_jx[m], s_jy[m], cs, sn, &h) && (!found || h.depth > best->depth)) {
                *best = h;
                best->ia = ba->b[i].part;
                best->ib = bb->b[j].part;
                found = 1;
            }
        }
    return found;
}

void collide_craft_mark(Craft *c) {
    if (!c->ncGroup) c->ncGroup = c->uid;
    c->ncTime = NC_GRACE;
}

void collide_craft_mark_pair(Craft *a, Craft *b) {
    if (!a->ncGroup) a->ncGroup = a->uid;
    b->ncGroup = a->ncGroup;
    a->ncTime = b->ncTime = NC_GRACE;
}

static int free_port(const Craft *c, int i) {
    Vec2f pt, n;
    return dock_face(c, i, &pt, &n);
}

int collide_craft_smash(World *w, int ci, int pi, Vec2d pc, double vin, double vt, Vec2d away) {
    Craft *c = &w->crafts[ci];
    Part *p = &c->parts[pi];
    float cx, cy, pw, ph;
    double tol = (double)g_parts[p->def].crashTol, k = vin * 0.35;
    if (!part_alive(p) || vin * vin + NC_TANG * NC_TANG * vt * vt <= tol * tol) return 0;
    part_rect(p, &cx, &cy, &pw, &ph);
    p->state |= PS_DESTROYED;
    c->needSplit = 1;
    c->shatterKick = v2d_scale(away, k < 8.0 ? k : 8.0);
    world_push_event(w, EV_EXPLODE, pc, c->vel, pw > ph ? pw : ph, ci, p->def);
    return 1;
}

// Resolve one overlap between crafts ia, ib found at fraction f of the step.
static int resolve(World *w, int ia, int ib, const Hit *h, double dt, double f, int soft) {
    Craft *A = &w->crafts[ia], *B = &w->crafts[ib];
    double k = dt * (1.0 - f), ra = A->rot - A->angv * k, rb = B->rot - B->angv * k;
    Vec2d pa = v2d_sub(A->pos, v2d_scale(A->vel, k)), pb = v2d_sub(B->pos, v2d_scale(B->vel, k));
    Vec2d n = v2d_rot(v2d((double)h->nx, (double)h->ny), ra), tg = v2d_perp(n);
    Vec2d pc = v2d_add(pa, v2d_rot(v2d((double)h->px, (double)h->py), ra));
    Vec2d rA = v2d_sub(pc, pa), rB = v2d_sub(pc, pb), vA, vB, vr;
    double iA = A->parked ? 0.0 : 1.0 / (double)A->mass, iB = B->parked ? 0.0 : 1.0 / (double)B->mass;
    double jA = A->parked ? 0.0 : 1.0 / (double)A->inertia, jB = B->parked ? 0.0 : 1.0 / (double)B->inertia;
    double vn, vt, vin, den, j, e, jt, cA, cB, move, wsum;
    vA = v2d(A->vel.x - A->angv * rA.y, A->vel.y + A->angv * rA.x);
    vB = v2d(B->vel.x - B->angv * rB.y, B->vel.y + B->angv * rB.x);
    vr = v2d_sub(vB, vA);
    vn = v2d_dot(vr, n);
    vt = v2d_dot(vr, tg);
    vin = vn < 0.0 ? -vn : 0.0;
    if ((A->parked || B->parked) && !(A->parked && B->parked)) {   // a free craft meets a parked one
        if (vin < NC_REST_V || soft) { /* stays static: only the free craft is pushed out */ }
        else {
            Craft *P = A->parked ? A : B;
            P->parked = 0;
            P->restFrames = 0;
            if (P == A) { iA = 1.0 / (double)A->mass; jA = 1.0 / (double)A->inertia; }
            else { iB = 1.0 / (double)B->mass; jB = 1.0 / (double)B->inertia; }
        }
    }
    if (!soft && vin > 0.0) {   // damage: the same rule as the ground, the weaker part takes most of it
        int da = A->parts[h->ia].def, db = B->parts[h->ib].def;
        double ka = collide_craft_share(da, db), kb = collide_craft_share(db, da);
        collide_craft_smash(w, ia, h->ia, pc, vin * ka, fabs(vt) * ka, v2d_scale(n, -1.0));
        collide_craft_smash(w, ib, h->ib, pc, vin * kb, fabs(vt) * kb, n);
    }
    cA = v2d_cross(rA, n);
    cB = v2d_cross(rB, n);
    den = iA + iB + cA * cA * jA + cB * cB * jB;
    if (den > 0.0) {
        e = (soft || vin < NC_E_MIN_V) ? 0.0 : NC_E;
        j = 0.0;
        if (soft && !(A->kind == CRAFT_ASTRONAUT || B->kind == CRAFT_ASTRONAUT)) { if (vn < NC_SOFT_V) j = (NC_SOFT_V - vn) / den; }
        else if (vn < 0.0) j = -(1.0 + e) * vn / den;
        if (j > 0.0) {
            Vec2d J = v2d_scale(n, j);
            A->vel = v2d_sub(A->vel, v2d_scale(J, iA));
            B->vel = v2d_add(B->vel, v2d_scale(J, iB));
            A->angv -= v2d_cross(rA, J) * jA;
            B->angv += v2d_cross(rB, J) * jB;
            vA = v2d(A->vel.x - A->angv * rA.y, A->vel.y + A->angv * rA.x);
            vB = v2d(B->vel.x - B->angv * rB.y, B->vel.y + B->angv * rB.x);
            vt = v2d_dot(v2d_sub(vB, vA), tg);
            cA = v2d_cross(rA, tg);
            cB = v2d_cross(rB, tg);
            den = iA + iB + cA * cA * jA + cB * cB * jB;
            jt = -vt / den;
            if (jt > NC_MU * j) jt = NC_MU * j;
            if (jt < -NC_MU * j) jt = -NC_MU * j;
            J = v2d_scale(tg, jt);
            A->vel = v2d_sub(A->vel, v2d_scale(J, iA));
            B->vel = v2d_add(B->vel, v2d_scale(J, iB));
            A->angv -= v2d_cross(rA, J) * jA;
            B->angv += v2d_cross(rB, J) * jB;
        }
    }
    move = (double)h->depth - NC_SLOP;   // push apart along the normal, the lighter craft moves more
    wsum = iA + iB;
    if (move > 0.0 && wsum > 0.0) {
        pa = v2d_sub(pa, v2d_scale(n, move * NC_PUSH * iA / wsum));
        pb = v2d_add(pb, v2d_scale(n, move * NC_PUSH * iB / wsum));
    }
    A->pos = v2d_add(pa, v2d_scale(A->vel, k));   // replay the rest of the step
    B->pos = v2d_add(pb, v2d_scale(B->vel, k));
    A->rot = ra + A->angv * k;
    B->rot = rb + B->angv * k;
    return 1;
}

static void tick_groups(World *w, double dt) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (!c->alive || !c->ncGroup) continue;
        c->ncTime -= (float)dt;
        if (c->ncTime < -NC_SOFT_S) { c->ncGroup = 0; c->ncTime = 0.0f; }
    }
}

static int can_touch(const Craft *c) {   // a remote craft never needs a split here
    return c->alive && !c->onRails && !c->needSplit && c->mass > 0.0f && c->inertia > 0.0f;
}

int collide_craft_keep_physics(const World *w, int i) {
    const Craft *a, *b;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || i == w->active) return 0;
    a = &w->crafts[w->active];
    b = &w->crafts[i];
    if (!a->alive || !b->alive || a->onRails || a->kind != CRAFT_ROCKET || b->kind != CRAFT_ROCKET || b->soi != a->soi) return 0;
    return v2d_len2(v2d_sub(b->pos, a->pos)) <= NC_BUBBLE * NC_BUBBLE;
}

int collide_craft_step(World *w, double dt) {
    const Boxes *ba, *bb;
    int i, j, nres = 0;
    tick_groups(w, dt);
    memset(s_bx, 0, sizeof s_bx);
    s_used = 0;
    debris_hit_step(w, dt);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *A = &w->crafts[i];
        if (!can_touch(A)) continue;
        for (j = i + 1; j < WORLD_MAX_CRAFTS; j++) {
            Craft *B = &w->crafts[j];
            Vec2d rv;
            double reach, dist;
            int steps, s, grp, soft = 0, hit = 0, port = 0;
            double f = 1.0;
            Hit h = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0 };
            if (!can_touch(B) || A->soi != B->soi || (A->parked && B->parked) || (A->remote && B->remote)) continue;
            grp = A->ncGroup && A->ncGroup == B->ncGroup;
            if (grp && (A->ncTime > 0.0f || B->ncTime > 0.0f)) continue;   // grace: still one craft's pieces
            if ((A->kind == CRAFT_ASTRONAUT && A->evaHost == B->uid) ||
                (B->kind == CRAFT_ASTRONAUT && B->evaHost == A->uid)) continue;   // on its ladder
            rv = v2d_sub(B->vel, A->vel);
            reach = (double)(A->halfExtent + B->halfExtent + REACH_EXTRA) + v2d_len(rv) * dt + 0.5;
            dist = v2d_len(v2d_sub(B->pos, A->pos));
            if (dist > reach) continue;
            ba = boxes_of(w, i, 0);
            bb = boxes_of(w, j, 1);
            reach = (double)(ba->rad + bb->rad) + v2d_len(rv) * dt + (double)(A->halfExtent) * fabs(A->angv) * dt + 0.2;
            if (dist > reach) continue;
            steps = (int)ceil((v2d_len(rv) * dt + (double)(ba->rad > bb->rad ? ba->rad : bb->rad) * (fabs(A->angv) + fabs(B->angv)) * dt) / NC_SUBSTEP_M);
            if (steps < 1) steps = 1;
            if (steps > NC_SUBSTEP_MAX) steps = NC_SUBSTEP_MAX;
            for (s = 1; s <= steps && !hit; s++) {
                f = (double)s / (double)steps;
                hit = pair_hit(A, B, ba, bb, dt, f, &h);
            }
            if (!hit) continue;
            soft = grp || A->kind == CRAFT_ASTRONAUT || B->kind == CRAFT_ASTRONAUT;
            if (!soft && free_port(A, h.ia) && free_port(B, h.ib)) {   // port to port at docking speed: dock_check's job
                Vec2d vr = v2d_sub(B->vel, A->vel);
                if (v2d_len(vr) < DOCK_SPEED * 2.0) soft = port = 1;
            }
            if (A->remote || B->remote) nres += collide_remote_contact(w, i, j, &h, dt, f, soft && !port, port);
            else nres += resolve(w, i, j, &h, dt, f, soft);
        }
    }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].needSplit) world_split(w, i, NULL);
    return nres;
}
