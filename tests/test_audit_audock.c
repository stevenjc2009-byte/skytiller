// test_audit_audock.c - audit of docking, undocking and crew / fuel transfer (source/sim dock*.c):
// property tests over round trips (dock then undock keeps every part, kilogram, litre and crew member),
// chains of several ships, the part limit, momentum, references to a craft that was absorbed, and a save.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "../source/game/worldsave_fmt.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/staging.h"
#include "sim/simint.h"
#include "sim/debris_class.h"
#include "sim/remote.h"

#define ALT 300000.0

static World s_w;

// ---- ships --------------------------------------------------------------------------------
// A ship with a port at each end: pod (port on its nose), tank under the pod, port under the tank.
// Ports are parts 1 and 3. `side` > 0 hangs a second tank off the tank's right (part 4): the centre of mass
// leaves the axis.
static void ship_blueprint(Craft *bp, int pod, int tank, int side) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, pod);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_DOCK_1, t, ATT_BOTTOM, 0.0f, 0);
    if (side) blueprint_attach(bp, P_TANK_1x2, t, ATT_SIDE_R, 0.4f, 0);   // a tank beside the tank
    blueprint_autostage(bp);
}

static double circ(void) { return sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + ALT)); }

// Add a built ship to s_w (the first one makes the world) in one orbit. Returns its slot.
static int add_bp(int first, const Craft *bp, int crew, double fuelFrac, const char *name) {
    static Craft c;
    int i, k;
    if (first) i = tf_spawn(&s_w, bp);
    else {
        blueprint_spawn(bp, &c, 0.0, 70 + (int)strlen(name), 0);
        i = world_add_craft(&s_w, &c);
    }
    tf_place(&s_w, i, BODY_EARTH, 0.4, ALT, 0, 0.0, circ());
    for (k = 0; k < s_w.crafts[i].nparts; k++)
        if (g_parts[s_w.crafts[i].parts[k].def].kind == PK_TANK) s_w.crafts[i].parts[k].fuel *= (float)fuelFrac;
    s_w.crafts[i].crew = crew;
    strncpy(s_w.crafts[i].name, name, sizeof s_w.crafts[i].name - 1);
    craft_recompute(&s_w.crafts[i]);
    return i;
}

static int add_ship(int first, int pod, int tank, int side, int crew, double fuelFrac, const char *name) {
    static Craft bp;
    ship_blueprint(&bp, pod, tank, side);
    return add_bp(first, &bp, crew, fuelFrac, name);
}

// A tall ship of exactly n parts: pod, port on its nose, n - 3 small tanks under it, port at the tail.
static void tall_blueprint(Craft *bp, int n) {
    int r, t, k;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD3);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    for (t = r, k = 0; k < n - 3; k++) t = blueprint_attach(bp, P_TANK_1x1, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_DOCK_1, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Move craft ib so its port pb meets port pa of craft ia face to face (gap along a's axis, lat sideways),
// closing at `closing` m/s along the axis.
static int meet(World *w, int ia, int pa, int ib, int pb, double gap, double lat, double closing) {
    Craft *a = &w->crafts[ia], *b = &w->crafts[ib];
    Vec2f ta, tb, na, nb;
    Vec2d fa, axis, side, fb;
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return 0;
    fa = craft_local_to_world(a, ta);
    axis = v2d_rot(v2d((double)na.x, (double)na.y), a->rot);
    side = v2d_perp(axis);
    fb = v2d_add(fa, v2d_add(v2d_scale(axis, gap), v2d_scale(side, lat)));
    b->rot = a->rot + ((na.y > 0.0f) == (nb.y > 0.0f) ? SKY_PI : 0.0);
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, closing));
    b->angv = a->angv;
    return 1;
}

// ---- sums -----------------------------------------------------------------------------------
typedef struct {
    int parts, crew, alive;
    double mass, fuel;
    Vec2d p, com;       // momentum (relative to the reference velocity) and mass centre
    double L;           // angular momentum about the reference point
} Tot;

static void tot_add(Tot *t, const Craft *c, Vec2d refP, Vec2d refV) {
    int i;
    double m = (double)c->mass;
    t->alive++;
    t->parts += c->nparts;
    t->crew += c->crew;
    t->mass += m;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_TANK || g_parts[c->parts[i].def].kind == PK_SRB) t->fuel += (double)c->parts[i].fuel;
    t->p = v2d_add(t->p, v2d_scale(v2d_sub(c->vel, refV), m));
    t->com = v2d_add(t->com, v2d_scale(v2d_sub(c->pos, refP), m));
    t->L += (double)c->inertia * c->angv + m * v2d_cross(v2d_sub(c->pos, refP), v2d_sub(c->vel, refV));
}

static Tot world_tot(const World *w, Vec2d refP, Vec2d refV) {
    Tot t;
    int i;
    memset(&t, 0, sizeof t);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive) tot_add(&t, &w->crafts[i], refP, refV);
    return t;
}

static int alive_count(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive;
    return n;
}

// ---- joining and checking --------------------------------------------------------------------
// Put b's port pb exactly on a's port pa (gap 0, no offset), give b its own drift and spin, join them.
static int join(int ia, int pa, int ib, int pb, double dvx, double dvy, double dw) {
    Craft *b = &s_w.crafts[ib];
    if (!meet(&s_w, ia, pa, ib, pb, 0.0, 0.0, 0.0)) return 0;
    b->vel = v2d_add(b->vel, v2d(dvx, dvy));
    b->angv += dw;
    return dock_merge(&s_w, ia, pa, ib, pb);
}

// Every docked port points at a docked port that points back; parents lead to a root.
static int links_ok(const Craft *c) {
    int i, k, hops;
    for (i = 0; i < c->nparts; i++) {
        int q = c->parts[i].dockWith - 1;
        if (q >= 0 && (q >= c->nparts || q == i || c->parts[q].dockWith != i + 1 || g_parts[c->parts[i].def].kind != PK_DOCK)) return 0;
        for (k = i, hops = 0; k >= 0 && hops <= c->nparts; hops++) k = c->parts[k].parent;
        if (k >= 0) return 0;
    }
    return 1;
}

static int all_finite(const Craft *c) {
    return isfinite(c->pos.x) && isfinite(c->pos.y) && isfinite(c->vel.x) && isfinite(c->vel.y) && isfinite(c->rot) &&
           isfinite(c->angv) && isfinite((double)c->mass) && isfinite((double)c->inertia) && isfinite((double)c->com.x) &&
           isfinite((double)c->com.y) && isfinite((double)c->halfExtent);
}

// totals agree: parts, crew, mass, fuel, momentum, angular momentum (the last two relative to rP / rV)
static void same_tot(const Tot *a, const Tot *b, const char *what) {
    CHECK_MSG(a->parts == b->parts, "%s: parts %d vs %d", what, a->parts, b->parts);
    CHECK_MSG(a->crew == b->crew, "%s: crew %d vs %d", what, a->crew, b->crew);
    CHECK_MSG(fabs(a->mass - b->mass) < 0.05, "%s: mass %g vs %g", what, a->mass, b->mass);
    CHECK_MSG(fabs(a->fuel - b->fuel) < 0.05, "%s: fuel %g vs %g", what, a->fuel, b->fuel);
    CHECK_MSG(v2d_len(v2d_sub(a->p, b->p)) < 0.05, "%s: momentum off by %g", what, v2d_len(v2d_sub(a->p, b->p)));
    CHECK_MSG(fabs(a->L - b->L) < 1.0 + fabs(a->L) * 1e-4, "%s: angular momentum %g vs %g", what, a->L, b->L);
}

// ---- tests ------------------------------------------------------------------------------------
TEST(audock_merge_conserves_everything) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 0.6, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x4, 1, 2, 0.3, "BB");
    Vec2d rP = s_w.crafts[ia].pos, rV = s_w.crafts[ia].vel;
    Tot t0, t1;
    s_w.crafts[ia].angv = 0.05;
    s_w.crafts[ib].angv = -0.03;
    CHECK(meet(&s_w, ia, 1, ib, 1, 0.0, 0.0, 0.0));   // faces on one point: nothing moves at the join
    s_w.crafts[ib].vel = v2d_add(s_w.crafts[ib].vel, v2d(0.4, -0.7));
    t0 = world_tot(&s_w, rP, rV);
    CHECK(dock_merge(&s_w, ia, 1, ib, 1));
    t1 = world_tot(&s_w, rP, rV);
    same_tot(&t0, &t1, "merge");
    CHECK(v2d_len(v2d_sub(t0.com, t1.com)) < 0.01 * t0.mass * 1e-3 + 1e-6 * t0.mass);
    CHECK(alive_count(&s_w) == 1 && !s_w.crafts[ib].alive && all_finite(&s_w.crafts[ia]) && links_ok(&s_w.crafts[ia]));
    CHECK(fabs(t0.L) > 500.0);
}

TEST(audock_undock_conserves_momentum_and_angular_momentum) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 0.6, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x4, 1, 2, 0.3, "BB");
    Vec2d rP = s_w.crafts[ia].pos, rV = s_w.crafts[ia].vel;
    Tot t1, t2;
    int other;
    s_w.crafts[ia].angv = 0.05;
    CHECK(join(ia, 1, ib, 1, 0.1, 0.2, -0.04));
    t1 = world_tot(&s_w, rP, rV);
    other = world_undock(&s_w, ia, -1);
    CHECK(other >= 0 && alive_count(&s_w) == 2);
    t2 = world_tot(&s_w, rP, rV);
    same_tot(&t1, &t2, "undock");
    CHECK(all_finite(&s_w.crafts[ia]) && all_finite(&s_w.crafts[other]));
}

// Dock then undock gives back the two ships: same parts in the same order and shape, same fuel, crew and names.
static void same_ship(const Craft *got, const Craft *was, const char *what) {
    int i;
    CHECK_MSG(got->nparts == was->nparts, "%s: %d parts, was %d", what, got->nparts, was->nparts);
    if (got->nparts != was->nparts) return;
    CHECK_MSG(strcmp(got->name, was->name) == 0, "%s: named %s, was %s", what, got->name, was->name);
    CHECK_MSG(got->crew == was->crew, "%s: crew %d, was %d", what, got->crew, was->crew);
    CHECK_MSG(fabs((double)got->mass - (double)was->mass) < 0.05, "%s: mass %g, was %g", what, (double)got->mass, (double)was->mass);
    CHECK_MSG(fabs((double)got->inertia - (double)was->inertia) < 1.0 + (double)was->inertia * 1e-4, "%s: inertia %g, was %g", what,
              (double)got->inertia, (double)was->inertia);
    for (i = 0; i < got->nparts; i++) {
        const Part *g = &got->parts[i], *o = &was->parts[i];
        CHECK_MSG(g->def == o->def && g->parent == o->parent && g->attach == o->attach && g->flip == o->flip && g->inv == 0 &&
                  g->dockWith == 0 && g->ship == 0, "%s part %d: shape changed", what, i);
        CHECK_MSG(g->fuel == o->fuel && g->state == o->state && g->owner == o->owner, "%s part %d: contents changed", what, i);
        CHECK_MSG(fabs((double)(g->x - got->com.x) - (double)(o->x - was->com.x)) < 1e-3 &&
                  fabs((double)(g->y - got->com.y) - (double)(o->y - was->com.y)) < 1e-3, "%s part %d: moved (%g,%g) vs (%g,%g)", what, i,
                  (double)(g->x - got->com.x), (double)(g->y - got->com.y), (double)(o->x - was->com.x), (double)(o->y - was->com.y));
        CHECK_MSG(g->stage == o->stage, "%s part %d: stage %d, was %d", what, i, g->stage, o->stage);
    }
    CHECK_MSG(got->nextStage == was->nextStage, "%s: nextStage %d, was %d", what, got->nextStage, was->nextStage);
    CHECK_MSG(fabs(wrap_angle(got->rot - was->rot)) < 1e-6 || fabs(fabs(wrap_angle(got->rot - was->rot)) - SKY_PI) < 1e-6, "%s: rot", what);
}

TEST(audock_roundtrip_gives_back_both_ships) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 0.6, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x4, 0, 2, 0.3, "BB");
    static Craft a0, b0;
    int other, pa, pb, k;
    a0 = s_w.crafts[ia];
    b0 = s_w.crafts[ib];
    // each pairing of ports: nose-nose, tail-tail, nose-tail
    for (k = 0; k < 3; k++) {
        pa = k == 1 ? 3 : 1;
        pb = k == 0 ? 1 : k == 1 ? 3 : 3;
        s_w.crafts[ia] = a0;
        s_w.crafts[ib] = b0;
        s_w.crafts[ia].alive = s_w.crafts[ib].alive = 1;
        CHECK(join(ia, pa, ib, pb, 0.0, 0.0, 0.0));
        CHECK(dock_pairs(&s_w.crafts[ia]) == 1);
        other = world_undock(&s_w, ia, -1);
        CHECK(other >= 0);
        if (other < 0) continue;
        same_ship(&s_w.crafts[ia], &a0, k == 0 ? "A nose-nose" : k == 1 ? "A tail-tail" : "A nose-tail");
        same_ship(&s_w.crafts[other], &b0, k == 0 ? "B nose-nose" : k == 1 ? "B tail-tail" : "B nose-tail");
        s_w.crafts[other].alive = 0;
    }
}

// The joined craft never has more than CRAFT_MAX_PARTS parts: one over is refused and nothing is touched.
TEST(audock_part_limit_refuses_and_exact_fit_works) {
    static Craft bpa, bpb, was_a, was_b;
    int ia, ib, other, k;
    for (k = 0; k < 3; k++) {   // 119 + 2 (over), 60 + 60 (exactly full), 60 + 61 (over)
        int na = k == 0 ? 119 : 60, nb = k == 0 ? 2 : k == 1 ? 60 : 61;
        tall_blueprint(&bpa, na);
        ia = add_bp(1, &bpa, 1, 1.0, "BIGA");
        if (nb >= 3) tall_blueprint(&bpb, nb);
        else ship_blueprint(&bpb, P_POD1, P_TANK_1x1, 0);   // 4 parts
        ib = add_bp(0, &bpb, 1, 1.0, "BIGB");
        was_a = s_w.crafts[ia];
        was_b = s_w.crafts[ib];
        CHECK_MSG(s_w.crafts[ia].nparts == na && s_w.crafts[ib].nparts == (nb >= 3 ? nb : 4), "built %d + %d", s_w.crafts[ia].nparts, s_w.crafts[ib].nparts);
        CHECK(meet(&s_w, ia, 1, ib, 1, 0.0, 0.0, 0.0));
        was_b = s_w.crafts[ib];
        if (s_w.crafts[ia].nparts + s_w.crafts[ib].nparts > CRAFT_MAX_PARTS) {
            CHECK(!dock_merge(&s_w, ia, 1, ib, 1));
            CHECK(dock_check(&s_w) == -1);
            CHECK(s_w.crafts[ib].alive && memcmp(&s_w.crafts[ia], &was_a, sizeof was_a) == 0 && memcmp(&s_w.crafts[ib], &was_b, sizeof was_b) == 0);
        } else {
            CHECK(dock_merge(&s_w, ia, 1, ib, 1));
            CHECK(s_w.crafts[ia].nparts == CRAFT_MAX_PARTS && links_ok(&s_w.crafts[ia]) && dock_pairs(&s_w.crafts[ia]) == 1);
            other = world_undock(&s_w, ia, -1);
            CHECK(other >= 0 && s_w.crafts[ia].nparts == na && s_w.crafts[other].nparts == nb);
            CHECK(links_ok(&s_w.crafts[ia]) && links_ok(&s_w.crafts[other]));
        }
    }
}

// Four ships in a chain: C - A - B - D (A's nose on B's nose, C on A's tail, D on B's tail).
// A has 5 parts (side tank), B 4, C 5, D 4; B's tail port is part 5 + 3 once B is in. Returns A's slot.
static int chain4(Tot *t0, Vec2d *rP, Vec2d *rV) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 0.6, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 2, 0.3, "BB");
    int ic = add_ship(0, P_POD1, P_TANK_1x4, 1, 1, 0.9, "CCCC");
    int id = add_ship(0, P_POD3, P_TANK_1x4, 0, 3, 0.5, "DDDDD");
    *rP = s_w.crafts[ia].pos;
    *rV = s_w.crafts[ia].vel;
    s_w.crafts[ia].angv = 0.04;
    CHECK(join(ia, 1, ib, 1, 0.2, -0.1, -0.03));
    CHECK(join(ia, 3, ic, 1, -0.3, 0.2, 0.05));
    CHECK(join(ia, 5 + 3, id, 1, 0.1, 0.1, 0.02));
    *t0 = world_tot(&s_w, *rP, *rV);
    return ia;
}

// the n-th docked port (lowest index first of each pair) of all crafts: craft slot and port
static int nth_pair(const World *w, int n, int *ci, int *port) {
    int i, k, q;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        for (k = 0; k < c->nparts; k++) {
            q = c->parts[k].dockWith - 1;
            if (q > k && n-- == 0) { *ci = i; *port = k; return 1; }
        }
    }
    return 0;
}

static int total_pairs(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive ? dock_pairs(&w->crafts[i]) : 0;
    return n;
}

// Undock the three joints of a four-ship chain in every one of the 6 orders: after every step nothing is lost,
// every craft is tidy, and at the end the four ships are back with their own names.
TEST(audock_chain_every_undock_order) {
    int order, step;
    for (order = 0; order < 6; order++) {
        static const int pick[6][3] = { {0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {1, 1, 0}, {2, 0, 0}, {2, 1, 0} };
        Tot t0, tn;
        Vec2d rP, rV;
        int ia = chain4(&t0, &rP, &rV), seen = 0, i;
        char what[40];
        CHECK(t0.alive == 1 && t0.parts == 18 && total_pairs(&s_w) == 3 && links_ok(&s_w.crafts[ia]));
        for (step = 0; step < 3; step++) {
            int ci = 0, port = 0;
            snprintf(what, sizeof what, "order %d step %d", order, step);
            CHECK(nth_pair(&s_w, pick[order][step], &ci, &port));
            CHECK_MSG(world_undock(&s_w, ci, port) >= 0, "%s refused", what);
            tn = world_tot(&s_w, rP, rV);
            CHECK_MSG(alive_count(&s_w) == step + 2 && total_pairs(&s_w) == 2 - step, "%s: %d crafts, %d joints", what, alive_count(&s_w), total_pairs(&s_w));
            same_tot(&t0, &tn, what);
            for (i = 0; i < WORLD_MAX_CRAFTS; i++)
                if (s_w.crafts[i].alive) CHECK_MSG(links_ok(&s_w.crafts[i]) && all_finite(&s_w.crafts[i]), "%s: craft %d untidy", what, i);
        }
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &s_w.crafts[i];
            if (!c->alive) continue;
            seen |= strcmp(c->name, "AAA") == 0 ? 1 : strcmp(c->name, "BB") == 0 ? 2 : strcmp(c->name, "CCCC") == 0 ? 4 : strcmp(c->name, "DDDDD") == 0 ? 8 : 0;
            CHECK_MSG(c->nparts == 5 || c->nparts == 4, "order %d: a piece of %d parts", order, c->nparts);
        }
        CHECK_MSG(seen == 15, "order %d: names back 0x%x", order, seen);
    }
}

// A port is matched to the port it really meets, not to another one of the same craft; a bigger port never
// docks with a smaller one.
TEST(audock_pairs_the_ports_that_meet) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 1.0, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 0, 1.0, "BB");
    int n0 = s_w.crafts[ia].nparts;
    const Craft *a = &s_w.crafts[ia];
    CHECK(meet(&s_w, ia, 3, ib, 1, 0.2, 0.05, 0.3));   // A's tail meets B's nose
    CHECK(dock_check(&s_w) == ib);
    CHECK(a->parts[3].dockWith == n0 + 1 + 1 && a->parts[n0 + 1].dockWith == 3 + 1);
    CHECK(a->parts[1].dockWith == 0 && a->parts[n0 + 3].dockWith == 0);   // the other two ports stay free
    CHECK(dock_pairs(a) == 1 && links_ok(a));
    {   // a size 2 port and a size 1 port never join, however well they line up
        static Craft bp;
        int ic, id;
        blueprint_clear(&bp);
        id = blueprint_place_root(&bp, P_POD3);
        blueprint_attach(&bp, P_DOCK_2, id, ATT_BOTTOM, 0.0f, 0);
        blueprint_autostage(&bp);
        ic = add_bp(1, &bp, 1, 1.0, "BIGPORT");
        ib = add_ship(0, P_POD1, P_TANK_1x1, 0, 1, 1.0, "SMALL");
        CHECK(meet(&s_w, ic, 1, ib, 1, 0.0, 0.0, 0.1));
        CHECK(dock_check(&s_w) == -1 && s_w.crafts[ib].alive && s_w.crafts[ic].nparts == 2);
    }
}

// Nothing refers to a craft that was joined into another: its uid is gone for good, and the uids that
// come with an undock were never used before.
TEST(audock_absorbed_uid_is_gone_and_never_reused) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 1, 1, 1.0, "AAA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 1.0, "BB");
    int ic = add_ship(0, P_POD1, P_TANK_1x2, 0, 1, 1.0, "CC");
    int seen[16], ns = 0, i, k, other, uid;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive) seen[ns++] = s_w.crafts[i].uid;
    uid = s_w.crafts[ib].uid;
    CHECK(join(ia, 1, ib, 1, 0.0, 0.0, 0.0));
    CHECK(world_find_uid(&s_w, uid) < 0 && world_find_uid(&s_w, s_w.crafts[ia].uid) == ia);
    CHECK(join(ia, 3, ic, 1, 0.0, 0.0, 0.0));
    for (k = 0; k < 2; k++) {   // undock both joints: every new craft gets a uid nobody had
        other = world_undock(&s_w, ia, -1);
        CHECK(other >= 0);
        if (other < 0) break;
        uid = s_w.crafts[other].uid;
        for (i = 0; i < ns; i++) CHECK_MSG(seen[i] != uid, "uid %d came back", uid);
        if (ns < 16) seen[ns++] = uid;
        CHECK(s_w.crafts[other].uid < s_w.nextUid && s_w.crafts[ia].uid < s_w.nextUid);
        CHECK(world_find_uid(&s_w, uid) == other);
        s_w.crafts[other].alive = 0;   // drop it, a later piece must still not reuse its uid
    }
}

// A craft marked KEEP (a station, a fuel depot) stays marked through a dock and an undock, whichever of the two it was.
TEST(audock_keep_mark_survives_dock_and_undock) {
    int who, other;
    for (who = 0; who < 3; who++) {   // 0 = A is KEEP, 1 = B is KEEP, 2 = neither
        int ia = add_ship(1, P_POD1, P_TANK_1x4, 0, 1, 1.0, "AAA");
        int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 1.0, "BB");
        if (who == 0) craft_set_kept(&s_w.crafts[ia], 1);
        if (who == 1) craft_set_kept(&s_w.crafts[ib], 1);
        CHECK(join(ia, 1, ib, 1, 0.0, 0.0, 0.0));
        CHECK_MSG(craft_kept(&s_w.crafts[ia]) == (who < 2), "who %d: joined craft kept %d", who, craft_kept(&s_w.crafts[ia]));
        other = world_undock(&s_w, ia, -1);
        CHECK(other >= 0);
        if (other < 0) continue;
        CHECK_MSG(craft_kept(&s_w.crafts[ia]) == (who < 2), "who %d: first half kept %d", who, craft_kept(&s_w.crafts[ia]));
        CHECK_MSG(craft_kept(&s_w.crafts[other]) == (who < 2), "who %d: second half kept %d", who, craft_kept(&s_w.crafts[other]));
    }
}

static int seated_sum(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += c->parts[i].seated;
    return n;
}

// Crew moved from pod to pod in a chain: nobody is made, lost or put in a full pod; a split sends each
// crew member away with the pod he sits in.
TEST(audock_crew_transfers_and_splits_keep_every_person) {
    Tot t0;
    Vec2d rP, rV;
    int ia = chain4(&t0, &rP, &rV), k, i, step, seats;
    Craft *c = &s_w.crafts[ia];
    CHECK(c->crew == 7);
    seats = craft_seats(c);
    for (k = 0; k < 40; k++) {
        int from = (k % 5 == 4) ? -1 : (k * 7) % c->nparts, to;
        to = world_crew_transfer(&s_w, ia, from);
        crew_sync(c);
        CHECK_MSG(c->crew == 7 && seated_sum(c) == 7, "move %d: crew %d seated %d", k, c->crew, seated_sum(c));
        for (i = 0; i < c->nparts; i++)
            CHECK_MSG(c->parts[i].seated <= g_parts[c->parts[i].def].crew, "move %d: pod %d holds %d of %d seats", k, i, c->parts[i].seated,
                      g_parts[c->parts[i].def].crew);
        CHECK_MSG(to == -1 || (to >= 0 && to < c->nparts && to != from), "move %d: went to %d", k, to);
    }
    CHECK(seats == 8);
    // the one empty seat: transfers still work (a pod with a free seat exists), and a full craft refuses
    c->crew = seats;
    crew_sync(c);
    CHECK(world_crew_transfer(&s_w, ia, -1) == -1);
    c->crew = 7;
    crew_sync(c);
    for (step = 0; step < 3; step++) {
        int ci, port, before = 0, after = 0;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive) before += s_w.crafts[i].crew;
        CHECK(nth_pair(&s_w, step % 2, &ci, &port) && world_undock(&s_w, ci, port) >= 0);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *o = &s_w.crafts[i];
            if (!o->alive) continue;
            after += o->crew;
            CHECK_MSG(o->crew == seated_sum(o) && o->crew <= craft_seats(o), "step %d craft %d: crew %d seated %d seats %d", step, i, o->crew,
                      seated_sum(o), craft_seats(o));
        }
        CHECK_MSG(before == after && tf_events(&s_w, EV_CREW_LOST, 0) == 0, "step %d: crew %d -> %d", step, before, after);
    }
}

// Fuel moved over the joints of a chain: the total never changes, no tank goes below empty or above full,
// and the sides end where the rules say.
TEST(audock_fuel_transfer_conserves_in_a_chain) {
    Tot t0;
    Vec2d rP, rV;
    int ia = chain4(&t0, &rP, &rV), k, i, dir;
    Craft *c = &s_w.crafts[ia];
    double fuel[3], room[3], total0, total, moved;
    CHECK(dock_fuel_sides(c, NULL));
    dock_fuel_side(c, 1, &fuel[1], &room[1]);
    dock_fuel_side(c, 2, &fuel[2], &room[2]);
    total0 = fuel[1] + fuel[2] + c->fuelOwed;
    for (dir = FMOVE_OUT; dir <= FMOVE_IN; dir += 2) {
        c->fuelMove = dir;
        for (k = 0; k < 4000 && c->fuelMove != FMOVE_OFF; k++) {
            double dt = (k % 7 == 3) ? 0.9 : 1.0 / 60.0;   // some big steps too
            moved = dock_fuel_step(c, dt, 0);
            CHECK(isfinite(moved) && moved >= 0.0 && moved <= FMOVE_KGS * dt + 1e-6);
            dock_fuel_side(c, 1, &fuel[1], &room[1]);
            dock_fuel_side(c, 2, &fuel[2], &room[2]);
            total = fuel[1] + fuel[2] + c->fuelOwed;
            if (fabs(total - total0) > 0.01) { CHECK_MSG(0, "dir %d step %d: total %g, was %g", dir, k, total, total0); break; }
            for (i = 0; i < c->nparts; i++)
                if (g_parts[c->parts[i].def].kind == PK_TANK)
                    if (!(c->parts[i].fuel >= 0.0f && c->parts[i].fuel <= part_cap(&c->parts[i]) * 1.0001f)) { CHECK_MSG(0, "tank %d holds %g of %g", i, (double)c->parts[i].fuel, (double)part_cap(&c->parts[i])); break; }
        }
        CHECK_MSG(c->fuelMove == FMOVE_OFF, "dir %d did not finish", dir);
        dock_fuel_side(c, 1, &fuel[1], &room[1]);
        dock_fuel_side(c, 2, &fuel[2], &room[2]);
        // finished = the giver is empty or the taker full
        CHECK_MSG(dir == FMOVE_OUT ? (fuel[1] < 0.5 || room[2] < 0.5) : (fuel[2] < 0.5 || room[1] < 0.5), "dir %d stopped early: %g / %g, room %g / %g", dir,
                  fuel[1], fuel[2], room[1], room[2]);
    }
    // undock everything: the fuel on each side goes with its ships
    {
        int ci, port;
        double f0 = 0.0, f1 = 0.0;
        for (i = 0; i < c->nparts; i++) f0 += g_parts[c->parts[i].def].kind == PK_TANK ? (double)c->parts[i].fuel : 0.0;
        while (nth_pair(&s_w, 0, &ci, &port)) CHECK(world_undock(&s_w, ci, port) >= 0);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            for (k = 0; s_w.crafts[i].alive && k < s_w.crafts[i].nparts; k++)
                f1 += g_parts[s_w.crafts[i].parts[k].def].kind == PK_TANK ? (double)s_w.crafts[i].parts[k].fuel : 0.0;
        CHECK_MSG(fabs(f0 - f1) < 0.01, "fuel %g before the split, %g after", f0, f1);
    }
}

static World s_w2;

static int same_craft_shape(const Craft *a, const Craft *b) {
    int i;
    if (a->nparts != b->nparts || a->crew != b->crew || a->uid != b->uid || strcmp(a->name, b->name) != 0) return 0;
    for (i = 0; i < a->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
        if (p->def != q->def || p->dockWith != q->dockWith || p->parent != q->parent || p->inv != q->inv || p->seated != q->seated ||
            p->fuel != q->fuel || p->x != q->x || p->y != q->y)
            return 0;
    }
    return 1;
}

// A saved and loaded chain of docked ships is the same chain: same links, crew, fuel, uids, and an undock of
// the same joint gives the same result in both worlds.
TEST(audock_saved_chain_loads_and_undocks_the_same) {
    static Craft bp, bpo;
    static unsigned char buf[400000];
    char nm[WSFMT_NAME_LEN];
    Tot t0, ta, tb;
    Vec2d rP, rV;
    int ia = chain4(&t0, &rP, &rV), i, step;
    size_t n;
    ship_blueprint(&bp, P_POD1, P_TANK_1x4, 1);
    n = wsfmt_encoded_size(&s_w, &bp);
    CHECK(n > 0 && n <= sizeof buf);
    CHECK(wsfmt_encode(&s_w, &bp, "SHIP", buf, n) == n);
    memset(&s_w2, 0, sizeof s_w2);
    CHECK(wsfmt_decode(buf, n, &s_w2, &bpo, nm) == WSF_OK);
    CHECK(s_w2.nextUid == s_w.nextUid);
    CHECK(alive_count(&s_w2) == alive_count(&s_w));
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        CHECK_MSG(s_w.crafts[i].alive == s_w2.crafts[i].alive, "slot %d alive differs", i);
        if (!s_w.crafts[i].alive) continue;
        CHECK_MSG(same_craft_shape(&s_w.crafts[i], &s_w2.crafts[i]), "slot %d differs after load", i);
        CHECK(links_ok(&s_w2.crafts[i]) && all_finite(&s_w2.crafts[i]));
        CHECK(dock_pairs(&s_w2.crafts[i]) == dock_pairs(&s_w.crafts[i]));
    }
    ta = world_tot(&s_w, rP, rV);
    tb = world_tot(&s_w2, rP, rV);
    same_tot(&ta, &tb, "loaded vs saved");
    for (step = 0; step < 3; step++) {
        int ci = 0, port = 0, cj = 0, portj = 0, r1, r2;
        CHECK(nth_pair(&s_w, step % 2, &ci, &port) && nth_pair(&s_w2, step % 2, &cj, &portj) && ci == cj && port == portj);
        r1 = world_undock(&s_w, ci, port);
        r2 = world_undock(&s_w2, cj, portj);
        CHECK_MSG(r1 == r2 && r1 >= 0, "step %d: undock gave %d and %d", step, r1, r2);
        ta = world_tot(&s_w, rP, rV);
        tb = world_tot(&s_w2, rP, rV);
        same_tot(&ta, &tb, "undock after load");
        CHECK(alive_count(&s_w) == alive_count(&s_w2));
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (s_w.crafts[i].alive) CHECK_MSG(same_craft_shape(&s_w.crafts[i], &s_w2.crafts[i]), "step %d slot %d differs", step, i);
    }
    (void)ia;
}

// Zero relative speed, zero spin, ships stacked exactly: merge and undock stay finite, nothing divides by zero.
// A craft with no mass is refused, not merged.
TEST(audock_zero_cases_stay_finite) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), i, ci, port;
    Craft *a = &s_w.crafts[ia], *b = &s_w.crafts[ib];
    a->angv = 0.0;
    CHECK(join(ia, 1, ib, 1, 0.0, 0.0, 0.0));
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (s_w.crafts[i].alive) CHECK(all_finite(&s_w.crafts[i]) && links_ok(&s_w.crafts[i]));
    CHECK(alive_count(&s_w) == 1);
    CHECK(nth_pair(&s_w, 0, &ci, &port) && world_undock(&s_w, ci, port) >= 0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (s_w.crafts[i].alive) CHECK_MSG(all_finite(&s_w.crafts[i]) && links_ok(&s_w.crafts[i]), "slot %d not tidy", i);
    CHECK(alive_count(&s_w) == 2);
    // massless partner: the join must be refused or stay finite, never produce NaN
    ia = add_ship(1, P_POD1, P_TANK_1x4, 0, 1, 0.5, "AA");
    ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB");
    a = &s_w.crafts[ia];
    b = &s_w.crafts[ib];
    b->mass = 0.0f;
    b->inertia = 0.0f;
    if (meet(&s_w, ia, 1, ib, 1, 0.0, 0.0, 0.0)) dock_merge(&s_w, ia, 1, ib, 1);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (s_w.crafts[i].alive) CHECK_MSG(all_finite(&s_w.crafts[i]), "slot %d has NaN after a massless merge", i);
}
