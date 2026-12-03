// dock.c - docking ports: finding a free face, docking two crafts into one, undocking.
#include <math.h>
#include <string.h>
#include "dock.h"
#include "staging.h"
#include "simint.h"

// Which of part i's stack nodes hold a neighbour (parent or child).
static void node_busy(const Craft *c, int i, int *topBusy, int *botBusy) {
    const Part *p = &c->parts[i];
    int j;
    // ATT_TOP = the part sits on its parent's top node, so its own bottom node is in use.
    *topBusy = p->parent >= 0 && p->attach == ATT_BOTTOM;
    *botBusy = p->parent >= 0 && p->attach == ATT_TOP;
    for (j = 0; j < c->nparts; j++) {
        const Part *q = &c->parts[j];
        if (q->parent != i || !part_alive(q)) continue;
        if (q->attach == ATT_TOP) *topBusy = 1;
        if (q->attach == ATT_BOTTOM) *botBusy = 1;
    }
}

int dock_face_down(const Craft *c, int i) {
    int topBusy, botBusy;
    if (i < 0 || i >= c->nparts || g_parts[c->parts[i].def].kind != PK_DOCK) return 0;
    node_busy(c, i, &topBusy, &botBusy);
    return topBusy && !botBusy;
}

int dock_face(const Craft *c, int i, Vec2f *pt, Vec2f *n) {
    const Part *p;
    int topBusy, botBusy;
    float s;
    if (i < 0 || i >= c->nparts) return 0;
    p = &c->parts[i];
    if (!part_alive(p) || g_parts[p->def].kind != PK_DOCK || p->dockWith) return 0;
    node_busy(c, i, &topBusy, &botBusy);
    if (topBusy && botBusy) return 0;
    s = topBusy ? -1.0f : 1.0f;
    if (p->inv) s = -s;
    *n = v2f(0.0f, s);
    *pt = v2f(p->x, p->y + s * g_parts[p->def].h * 0.5f);
    return 1;
}

int dock_is_docked(const Craft *c, int i) {
    return i >= 0 && i < c->nparts && part_alive(&c->parts[i]) &&
           g_parts[c->parts[i].def].kind == PK_DOCK && c->parts[i].dockWith > 0;
}

int dock_pairs(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += dock_is_docked(c, i);
    return n / 2;
}

static Vec2d world_dir(const Craft *c, Vec2f n) {
    return v2d_rot(v2d((double)n.x, (double)n.y), c->rot);
}

// All docking limits for port pa of a against port pb of b.
static int pair_ok(const Craft *a, int pa, const Craft *b, int pb) {
    Vec2f ta, tb, na, nb;
    Vec2d fa, fb, wa, wb, d, rv;
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return 0;
    if (fabsf(g_parts[a->parts[pa].def].w - g_parts[b->parts[pb].def].w) > 0.05f) return 0;
    fa = craft_local_to_world(a, ta);
    fb = craft_local_to_world(b, tb);
    wa = world_dir(a, na);
    wb = world_dir(b, nb);
    if (v2d_dot(wa, wb) > -DOCK_COS) return 0;              // not facing each other
    d = v2d_sub(fb, fa);
    if (fabs(v2d_dot(d, wa)) > DOCK_DIST) return 0;          // gap along the axis
    if (fabs(v2d_cross(wa, d)) > DOCK_LATERAL) return 0;     // sideways offset
    rv = v2d_sub(craft_point_vel(b, tb), craft_point_vel(a, ta));
    return v2d_len(rv) <= DOCK_SPEED;
}

static int can_dock(const Craft *c) {
    return c->alive && c->kind != CRAFT_ASTRONAUT && !c->grounded && !c->parked && !c->needSplit &&
           c->dockLock <= 0.0f && c->nparts > 0;
}

static int has_free_port(const Craft *c) {
    Vec2f t, n;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (dock_face(c, i, &t, &n)) return 1;
    return 0;
}

int dock_keep_physics(const World *w, int i) {
    const Craft *a, *b;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || i == w->active) return 0;
    a = &w->crafts[w->active];
    b = &w->crafts[i];
    if (!a->alive || !b->alive || a->kind != CRAFT_ROCKET || b->kind != CRAFT_ROCKET || b->soi != a->soi) return 0;
    if (v2d_len2(v2d_sub(b->pos, a->pos)) > DOCK_BUBBLE * DOCK_BUBBLE) return 0;   // cheap test first
    return has_free_port(a) && has_free_port(b);
}

int dock_check(World *w) {
    Craft *a;
    int ia = w->active, ib, pa, pb, nfree = 0;
    Vec2f t, n;
    if (ia < 0 || ia >= WORLD_MAX_CRAFTS) return -1;
    a = &w->crafts[ia];
    if (!can_dock(a) || a->kind != CRAFT_ROCKET) return -1;
    for (pa = 0; pa < a->nparts; pa++) nfree += dock_face(a, pa, &t, &n);
    if (nfree == 0) return -1;
    for (ib = 0; ib < WORLD_MAX_CRAFTS; ib++) {
        const Craft *b = &w->crafts[ib];
        double reach;
        if (ib == ia || !can_dock(b)) continue;
        reach = (double)(a->halfExtent + b->halfExtent) + 2.0;
        if (v2d_len2(v2d_sub(b->pos, a->pos)) > reach * reach) continue;
        for (pa = 0; pa < a->nparts; pa++)
            for (pb = 0; pb < b->nparts; pb++)
                if (pair_ok(a, pa, b, pb)) {
                    if (b->remote) {   // another player's: net_sync asks its owner, one of us merges
                        w->net.dockA = a->uid; w->net.dockPa = pa;
                        w->net.dockB = b->uid; w->net.dockPb = pb;
                    } else if (dock_merge(w, ia, pa, ib, pb)) return ib;
                }
    }
    return -1;
}

// Stage of a part of the docking craft once it joins: its unfired stages follow after every
// stage of the active craft, stages it already fired are done (-1).
static int8_t join_stage(int st, int bNext, int base) {
    int s;
    if (st < 0 || st < bNext) return -1;
    s = base + (st - bNext);
    return (int8_t)(s > 120 ? 120 : s);
}

int dock_merge(World *w, int ia, int pa, int ib, int pb) {
    Craft *a = &w->crafts[ia], *b = &w->crafts[ib];
    Vec2f ta, tb, na, nb, bc;
    Vec2d va = a->vel, vb = b->vel, oldA = a->pos, bWorld, faceW, V, ra, rb;
    double ma = (double)a->mass, mb = (double)b->mass, L, M;
    int k, n0 = a->nparts, flip180, base;
    if (n0 + b->nparts > CRAFT_MAX_PARTS || ma <= 0.0 || mb <= 0.0 || a->remote || b->remote) return 0;
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return 0;
    crew_sync(a);
    crew_sync(b);
    // Both normals are +-y in their own frames: the joined pose turns b by 0 or 180 deg so that
    // b's normal ends up opposite a's, with the two face centres on one point.
    flip180 = (na.y > 0.0f) == (nb.y > 0.0f);
#define B_TO_A(px, py) v2f(ta.x + (flip180 ? -((px) - tb.x) : ((px) - tb.x)), \
                           ta.y + (flip180 ? -((py) - tb.y) : ((py) - tb.y)))
    bc = B_TO_A(b->com.x, b->com.y);
    bWorld = craft_local_to_world(a, bc);
    base = a->nextStage > craft_max_stage(a) + 1 ? a->nextStage : craft_max_stage(a) + 1;
    L = (double)a->inertia * a->angv + (double)b->inertia * b->angv;
    for (k = 0; k < b->nparts; k++) {
        Part q = b->parts[k];
        Vec2f pq = B_TO_A(q.x, q.y);
        q.x = pq.x;
        q.y = pq.y;
        if (flip180) q.inv ^= 1;
        if (q.parent >= 0) q.parent = (int8_t)(q.parent + n0);
        if (q.dockWith) q.dockWith = (uint8_t)(q.dockWith + n0);
        q.stage = join_stage(q.stage, b->nextStage, base);
        a->parts[n0 + k] = q;
    }
#undef B_TO_A
    a->parts[pa].dockWith = (uint8_t)(n0 + pb + 1);
    a->parts[n0 + pb].dockWith = (uint8_t)(pa + 1);
    a->nparts = n0 + b->nparts;
    memcpy(a->dockName, b->name, sizeof a->dockName);   // undock hands it back to b's half
    a->dockName[sizeof a->dockName - 1] = 0;
    a->crew += b->crew;
    faceW = craft_local_to_world(a, ta);
    b->alive = 0;
    craft_recompute(a);
    // Momentum: P = sum m v; L about the new centre of mass = sum (I w + m r x (v - V)).
    M = ma + mb;
    V = v2d_scale(v2d_add(v2d_scale(va, ma), v2d_scale(vb, mb)), 1.0 / M);
    ra = v2d_sub(oldA, a->pos);
    rb = v2d_sub(bWorld, a->pos);
    L += ma * v2d_cross(ra, v2d_sub(va, V)) + mb * v2d_cross(rb, v2d_sub(vb, V));
    a->vel = V;
    a->angv = L / (double)a->inertia;
    a->onRails = 0;
    a->parked = 0;
    a->dockLock = 0.0f;
    world_push_event(w, EV_DOCKED, faceW, a->vel, g_parts[a->parts[pa].def].w, ia, (int)a->parts[pa].def);
    return 1;
}

// A craft whose every part is turned 180 deg is turned back as a whole (same world pose).
static void uninvert(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (!c->parts[i].inv) return;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].x = -c->parts[i].x;
        c->parts[i].y = -c->parts[i].y;
        c->parts[i].inv = 0;
    }
    c->com = v2f(-c->com.x, -c->com.y);
    c->rot = wrap_angle(c->rot + SKY_PI);
}

// After an undock the waiting stages follow on with no gap. A half with nothing in its current
// stage (nextStage - 1: the craft that was docked on) starts its staging again: waiting stages renumbered from 0, stages already fired done (-1).
// The HUD's DELTA-V / TWR read the current stage, so they would show nothing otherwise.
static void restage(Craft *c) {
    int i, lo = 127, cur = c->nextStage == 0;
    for (i = 0; i < c->nparts; i++) {
        int st = c->parts[i].stage;
        if (st >= 0 && st == c->nextStage - 1) cur = 1;
        if (st >= c->nextStage && st < lo) lo = st;
    }
    if (lo == 127) lo = c->nextStage;   // nothing waiting
    if (cur) {   // keep the current stage, close any gap before the next one
        for (i = 0; i < c->nparts; i++)
            if (c->parts[i].stage >= c->nextStage) c->parts[i].stage = (int8_t)(c->parts[i].stage - (lo - c->nextStage));
        return;
    }
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (p->stage >= c->nextStage) p->stage = (int8_t)(p->stage - lo);
        else if (p->stage >= 0) p->stage = -1;
    }
    c->nextStage = 0;
}

int world_undock(World *w, int ci, int port) {
    static int pc[CRAFT_MAX_PARTS];
    Craft *c;
    Vec2f t, n;
    Vec2d axis;
    int q, i1, i2, k;
    double m1, m2, J;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return -1;
    c = &w->crafts[ci];
    if (port < 0)
        for (k = 0; k < c->nparts && port < 0; k++)
            if (dock_is_docked(c, k)) port = k;
    if (!dock_is_docked(c, port)) return -1;
    q = c->parts[port].dockWith - 1;
    c->parts[port].dockWith = 0;
    if (q >= 0 && q < c->nparts) c->parts[q].dockWith = 0;
    axis = dock_face(c, port, &t, &n) ? world_dir(c, n) : v2d_rot(v2d(0.0, 1.0), c->rot);
    crew_sync(c);
    world_split(w, ci, pc);
    i1 = pc[port];
    i2 = (q >= 0 && q < CRAFT_MAX_PARTS) ? pc[q] : -1;
    if (i1 < 0 || i2 < 0 || i1 == i2) return -1;   // still held together (a second pair)
    {   // the half without the merged craft's first part is the one that docked on: its name back
        int root = pc[0], o = root == i1 ? i2 : i1;
        if (root >= 0 && w->crafts[root].dockName[0]) {
            memcpy(w->crafts[o].name, w->crafts[root].dockName, sizeof w->crafts[o].name);
            w->crafts[root].dockName[0] = 0;
        }
        w->crafts[o].dockName[0] = 0;
    }
    m1 = (double)w->crafts[i1].mass;
    m2 = (double)w->crafts[i2].mass;
    if (m1 > 0.0 && m2 > 0.0) {   // equal and opposite push along the port axis
        J = DOCK_PUSH * m1 * m2 / (m1 + m2);
        w->crafts[i1].vel = v2d_sub(w->crafts[i1].vel, v2d_scale(axis, J / m1));
        w->crafts[i2].vel = v2d_add(w->crafts[i2].vel, v2d_scale(axis, J / m2));
    }
    for (k = 0; k < 2; k++) {
        Craft *o = &w->crafts[k ? i2 : i1];
        o->dockLock = DOCK_LOCK_S;
        o->onRails = 0;
        o->parked = 0;
        uninvert(o);
        restage(o);
        if ((k ? i2 : i1) != w->active) o->throttle = 0.0f;
    }
    return i1 == ci ? i2 : i1;
}
