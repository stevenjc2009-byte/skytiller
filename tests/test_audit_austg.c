// test_audit_austg.c - audit of staging and the debris lifecycle (source/sim: staging.c, world_split.c,
// world_slots.c, debris_class.c): what a stage fire / split / cap eviction keeps and loses (parts, mass,
// fuel, crew, linear and angular momentum), uids, and the 24-craft world cap. Agent -austg.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/fairing.h"
#include "sim/simint.h"
#include "sim/world_int.h"
#include "sim/staging.h"
#include "sim/debris_class.h"

#define ALT 300000.0

static World s_w;
static Craft s_bp;

// ---- sums over every craft in the world ---------------------------------------------------------
typedef struct {
    int parts, crew, alive;
    double mass, fuel;
    Vec2d p;      // momentum relative to the reference velocity
    double L;     // angular momentum about the reference point
    int bad;      // non-finite numbers seen
} Tot;

static void tot_add(Tot *t, const Craft *c, Vec2d refP, Vec2d refV) {
    int i;
    double m = 0.0;
    t->alive++;
    t->parts += c->nparts;
    t->crew += c->crew;
    for (i = 0; i < c->nparts; i++) {
        m += (double)part_mass(&c->parts[i]);
        t->fuel += (double)c->parts[i].fuel;
    }
    t->mass += m;
    t->p = v2d_add(t->p, v2d_scale(v2d_sub(c->vel, refV), m));
    t->L += (double)c->inertia * c->angv + m * v2d_cross(v2d_sub(c->pos, refP), v2d_sub(c->vel, refV));
    if (!isfinite(c->pos.x) || !isfinite(c->pos.y) || !isfinite(c->vel.x) || !isfinite(c->vel.y) ||
        !isfinite(c->angv) || !isfinite(c->rot) || !isfinite(c->mass) || !isfinite(c->inertia))
        t->bad++;
}

static Tot world_tot(const World *w, Vec2d refP, Vec2d refV) {
    Tot t;
    int i;
    memset(&t, 0, sizeof t);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive) tot_add(&t, &w->crafts[i], refP, refV);
    return t;
}

static double circ(void) { return sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + ALT)); }

// spawn bp in a circular orbit with some spin; returns its slot
static int orbit_spawn(const Craft *bp, double spin) {
    int ci = tf_spawn(&s_w, bp);
    tf_place(&s_w, ci, BODY_EARTH, 0.4, ALT, 0, 0.0, circ());
    s_w.crafts[ci].angv = spin;
    s_w.crafts[ci].sas = 0;
    craft_recompute(&s_w.crafts[ci]);
    return ci;
}

// ---- designs --------------------------------------------------------------------------------------
// pod / tank / decoupler / tank / engine : a stack. If `side` the lower tank also carries one side booster pair
// on a side separator (symmetry) or, when asym, a single booster on the right only (com leaves the axis).
static void stack(Craft *bp, int side, int asym) {
    int pod, t1, d, t2, s;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD3);
    t1 = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    d = blueprint_attach(bp, P_DECOUPLER_2, t1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    if (side) {
        s = blueprint_attach(bp, P_SIDESEP, t2, ATT_SIDE_R, 0.0f, asym ? 0 : 1);
        if (s >= 0) blueprint_attach(bp, P_SRB_S, s, ATT_SIDE_R, 0.0f, 0);
        if (s >= 0 && !asym) {
            int k;
            for (k = 0; k < bp->nparts; k++)   // the mirrored separator got its own booster? attach to it too
                if (bp->parts[k].def == P_SIDESEP && k != s) blueprint_attach(bp, P_SRB_S, k, ATT_SIDE_L, 0.0f, 0);
        }
    }
    blueprint_autostage(bp);
}

// Fire stage by stage until nothing is left to fire; at every press the totals must be conserved.
// Returns the number of presses.
static int fire_all_check(int ci, int checkL, int checkP, const char *what) {
    int presses = 0, guard;
    Vec2d refP = s_w.crafts[ci].pos, refV = s_w.crafts[ci].vel;
    for (guard = 0; guard < 40; guard++) {
        Tot a, b;
        Craft *c = &s_w.crafts[s_w.active];
        if (craft_next_live_stage(c) < 0) break;
        a = world_tot(&s_w, refP, refV);
        world_stage(&s_w);
        presses++;
        b = world_tot(&s_w, refP, refV);
        CHECK_MSG(b.bad == 0, "%s press %d: non-finite state", what, presses);
        CHECK_MSG(b.parts == a.parts, "%s press %d: parts %d -> %d", what, presses, a.parts, b.parts);
        CHECK_MSG(fabs(b.mass - a.mass) < 1e-3 * a.mass + 1e-3, "%s press %d: mass %.3f -> %.3f", what, presses, a.mass, b.mass);
        CHECK_MSG(fabs(b.fuel - a.fuel) < 1e-6 * a.fuel + 1e-3, "%s press %d: fuel %.3f -> %.3f", what, presses, a.fuel, b.fuel);
        CHECK_MSG(b.crew == a.crew, "%s press %d: crew %d -> %d", what, presses, a.crew, b.crew);
        if (checkP) {
            double dp = v2d_len(v2d_sub(b.p, a.p)), scale = a.mass * 1.0;   // 1 m/s of the whole craft
            CHECK_MSG(dp < 1e-3 * scale, "%s press %d: linear momentum changed by %.4f kg m/s (craft %.0f kg)", what, presses, dp, a.mass);
        }
        if (checkL) {
            double dL = fabs(b.L - a.L);
            CHECK_MSG(dL < 1e-3 * (fabs(a.L) + 1.0) && dL < 50.0, "%s press %d: angular momentum %.3f -> %.3f", what, presses, a.L, b.L);
        }
        s_w.nevents = 0;
    }
    return presses;
}

TEST(austg_stage_fire_conserves_parts_mass_fuel_crew_momentum) {
    int sc;
    for (sc = 0; sc < 3; sc++) {
        int ci, n;
        char what[48];
        stack(&s_bp, sc > 0, sc == 2);
        ci = orbit_spawn(&s_bp, 0.0);
        s_w.crafts[ci].crew = 3;
        snprintf(what, sizeof what, "stack scenario %d", sc);
        n = fire_all_check(ci, 0, 1, what);
        CHECK_MSG(n >= 2, "%s: only %d presses", what, n);
    }
}

// Equal and opposite impulses at the separator must leave the angular momentum of the whole alone: with the
// centres of mass off the separation axis (one booster, a side tank on one half) the pieces have to start turning.
static void stack_side_tank(Craft *bp) {
    int k;
    stack(bp, 0, 0);
    for (k = 0; k < bp->nparts; k++)
        if (bp->parts[k].def == P_TANK_2x2) { blueprint_attach(bp, P_TANK_1x2, k, ATT_SIDE_R, 0.0f, 0); break; }
    blueprint_autostage(bp);
}

TEST(austg_stage_fire_conserves_angular_momentum) {
    int sc;
    for (sc = 0; sc < 5; sc++) {
        int ci;
        char what[48];
        if (sc == 4) stack_side_tank(&s_bp);
        else stack(&s_bp, sc > 0, sc >= 2);
        ci = orbit_spawn(&s_bp, sc == 0 || sc == 3 ? 0.0 : 0.05);
        s_w.crafts[ci].crew = 1;
        snprintf(what, sizeof what, "scenario %d (L)", sc);
        fire_all_check(ci, 1, 0, what);
    }
}

// ---- world cap: a split that needs more slots than are free ----------------------------------------------
// pod / tank / decoupler / tank / decoupler / tank : two decouplers gone = the pod stack plus two debris pieces.
static void three_piece(Craft *bp, int *dec1, int *dec2) {
    int pod, t1, d1, t2, d2;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD3);
    t1 = blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_DECOUPLER_2, t1, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(bp, P_TANK_2x2, d1, ATT_BOTTOM, 0.0f, 0);
    d2 = blueprint_attach(bp, P_DECOUPLER_2, t2, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_TANK_2x2, d2, ATT_BOTTOM, 0.0f, 0);
    *dec1 = d1;
    *dec2 = d2;
}

// fill the world until `freeSlots` are free, with crewed rockets far away (they can never be evicted)
static void fill_world(int ci, int freeSlots) {
    int i, made = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS && 1 + made < WORLD_MAX_CRAFTS - freeSlots; i++) {
        Craft *o;
        int k;
        if (s_w.crafts[i].alive) continue;
        o = &s_w.crafts[i];
        *o = s_w.crafts[ci];
        o->alive = 1;
        o->uid = s_w.nextUid++;
        o->crew = 1;
        o->needSplit = 0;
        o->pos = v2d_add(o->pos, v2d(2000.0 * (double)(i + 1), 0.0));
        for (k = 0; k < o->nparts; k++) o->parts[k].seated = k == 0 ? 1 : 0;
        made++;
    }
}

TEST(austg_split_world_full_keeps_pieces_made_in_the_same_split) {
    int ci, d1, d2, n, i, evFull, nAlive = 0;
    int pc[CRAFT_MAX_PARTS];
    three_piece(&s_bp, &d1, &d2);
    ci = orbit_spawn(&s_bp, 0.0);
    s_w.crafts[ci].crew = 1;
    s_w.crafts[ci].parts[0].seated = 1;
    fill_world(ci, 1);   // one free slot, two pieces to place
    s_w.nevents = 0;
    s_w.crafts[ci].parts[d1].state |= PS_DESTROYED;
    s_w.crafts[ci].parts[d2].state |= PS_DESTROYED;
    n = world_split(&s_w, ci, pc);
    evFull = tf_events(&s_w, EV_WORLD_FULL, 1);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) nAlive += s_w.crafts[i].alive;
    CHECK_MSG(nAlive == WORLD_MAX_CRAFTS, "world not full after the split: %d alive", nAlive);
    CHECK_MSG(evFull == 1, "one piece had no slot but EV_WORLD_FULL x%d", evFull);
    CHECK_MSG(n == 2, "split reports %d crafts, only 2 fit", n);
    {   // every part of the original maps to a live craft; the two lower tanks must map to different crafts
        int b = pc[d1 + 1], c = pc[d2 + 1];
        CHECK_MSG(b >= 0 && s_w.crafts[b].alive, "piece B has no live craft (%d)", b);
        CHECK_MSG(b != c, "pieces B and C share slot %d (one silently overwrote the other)", b);
    }
}

// ---- split fuzz: random designs, random cuts ------------------------------------------------------------
static unsigned s_seed = 20261207u;
static double frnd(void) {   // 0..1, deterministic
    s_seed = s_seed * 1664525u + 1013904223u;
    return (double)(s_seed >> 8) / 16777216.0;
}
static int irnd(int n) { return (int)(frnd() * (double)n) % n; }

static int random_design(Craft *bp, int nwant) {
    static const int roots[] = { P_POD1, P_POD3, P_PROBE, P_TANK_2x2 };
    int tries;
    blueprint_clear(bp);
    if (blueprint_place_root(bp, roots[irnd(4)]) < 0) return 0;
    for (tries = 0; tries < nwant * 8 && bp->nparts < nwant; tries++) {
        double r = frnd();
        int att = r < 0.3 ? ATT_TOP : r < 0.6 ? ATT_BOTTOM : r < 0.8 ? ATT_SIDE_R : ATT_SIDE_L;
        blueprint_attach(bp, irnd(P_BUILDER_COUNT), irnd(bp->nparts), att, (float)(frnd() * 2.0 - 1.0), frnd() < 0.3 ? 1 : 0);
    }
    blueprint_autostage(bp);
    return bp->nparts;
}

static int live_parts(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += part_alive(&c->parts[i]);
    return n;
}

// every craft made or kept by this split: one connected piece, crew within seats, debris uncrewed, sane links
static void check_piece(const Craft *c, int slot, const char *what) {
    int lab[CRAFT_MAX_PARTS], i, root = -2;
    CHECK_MSG(c->nparts > 0 && c->nparts <= CRAFT_MAX_PARTS, "%s: slot %d has %d parts", what, slot, c->nparts);
    sim_label(c, lab, 0);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p)) continue;
        CHECK_MSG(p->parent < c->nparts && p->parent != i, "%s: slot %d part %d parent %d", what, slot, i, p->parent);
        CHECK_MSG(lab[i] >= 0, "%s: slot %d part %d unlabelled", what, slot, i);
        if (root == -2) root = lab[i];
        CHECK_MSG(lab[i] == root, "%s: slot %d is not one connected piece (part %d)", what, slot, i);
    }
    CHECK_MSG(c->crew >= 0 && c->crew <= craft_seats(c), "%s: slot %d crew %d, seats %d", what, slot, c->crew, craft_seats(c));
    CHECK_MSG(c->kind != CRAFT_DEBRIS || c->crew == 0, "%s: slot %d is DEBRIS with %d crew", what, slot, c->crew);
}

static void split_fuzz(int destroy, int ntrials) {
    static Craft bp;
    int k, ran = 0, pieces = 0, crewed = 0, rockets = 0;
    for (k = 0; k < ntrials; k++) {
        int ci, i, n, nfree, seats, ncut, uid0, uidBefore, crewBefore, lostCrew = 0, evFull, pc[CRAFT_MAX_PARTS];
        Tot a, b;
        Vec2d refP, refV;
        double dm = 0.0, df = 0.0;   // mass and fuel of the parts that are cut away for good
        int dparts = 0;
        char what[64];
        n = random_design(&bp, 8 + irnd(40));
        if (n < 3) continue;
        ci = orbit_spawn(&bp, (frnd() - 0.5) * 0.2);
        seats = craft_seats(&s_w.crafts[ci]);
        s_w.crafts[ci].crew = seats > 0 ? irnd(seats + 1) : 0;
        crew_sync(&s_w.crafts[ci]);
        nfree = destroy ? 20 : 4 + irnd(8);   // always enough slots: nothing may be lost
        fill_world(ci, nfree);
        refP = s_w.crafts[ci].pos;
        refV = s_w.crafts[ci].vel;
        for (ncut = 1 + irnd(4); ncut > 0; ncut--) {
            int p = destroy ? irnd(n) : 1 + irnd(n - 1);
            if (destroy) s_w.crafts[ci].parts[p].state |= PS_DESTROYED;
            else s_w.crafts[ci].parts[p].parent = -1;
        }
        snprintf(what, sizeof what, "split fuzz %s #%d", destroy ? "destroy" : "detach", k);
        a = world_tot(&s_w, refP, refV);
        for (i = 0; i < s_w.crafts[ci].nparts; i++) {
            const Part *p = &s_w.crafts[ci].parts[i];
            if (part_alive(p)) continue;
            dparts++;
            dm += (double)part_mass(p);
            df += (double)p->fuel;
        }
        a.parts -= dparts;
        a.mass -= dm;
        a.fuel -= df;
        crewBefore = a.crew;
        uidBefore = s_w.crafts[ci].uid;
        uid0 = s_w.nextUid;
        s_w.nevents = 0;
        world_split(&s_w, ci, pc);
        for (i = 0; i < s_w.nevents; i++)
            if (s_w.events[i].type == EV_CREW_LOST) lostCrew += s_w.events[i].part;
        evFull = tf_events(&s_w, EV_WORLD_FULL, 1);
        b = world_tot(&s_w, refP, refV);
        ran++;
        pieces += b.alive - a.alive;
        crewed += crewBefore > 0;
        CHECK_MSG(b.bad == 0, "%s: non-finite state", what);
        CHECK_MSG(evFull == 0, "%s: world full with %d free slots", what, nfree);
        CHECK_MSG(b.parts == a.parts, "%s: parts %d -> %d", what, a.parts, b.parts);
        CHECK_MSG(fabs(b.mass - a.mass) < 1e-3 * a.mass + 1e-3, "%s: mass %.3f -> %.3f", what, a.mass, b.mass);
        CHECK_MSG(fabs(b.fuel - a.fuel) < 1e-6 * a.fuel + 1e-3, "%s: fuel %.3f -> %.3f", what, a.fuel, b.fuel);
        CHECK_MSG(b.crew + lostCrew == crewBefore, "%s: crew %d -> %d (+%d reported lost)", what, crewBefore, b.crew, lostCrew);
        CHECK_MSG(!s_w.crafts[ci].alive || s_w.crafts[ci].uid == uidBefore, "%s: the split craft changed uid", what);
        CHECK_MSG(!s_w.crafts[ci].needSplit, "%s: the split craft left needSplit set", what);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &s_w.crafts[i];
            int j;
            if (!c->alive) continue;
            for (j = i + 1; j < WORLD_MAX_CRAFTS; j++)
                CHECK_MSG(!s_w.crafts[j].alive || s_w.crafts[j].uid != c->uid, "%s: uid %d on slots %d and %d", what, c->uid, i, j);
            if (i == ci || c->uid >= uid0) check_piece(c, i, what);
            if (i != ci && c->uid >= uid0) {
                CHECK_MSG(c->ncGroup == s_w.crafts[ci].ncGroup, "%s: slot %d ncGroup %d vs %d", what, i, c->ncGroup, s_w.crafts[ci].ncGroup);
                CHECK_MSG(!c->needSplit, "%s: slot %d left needSplit set", what, i);
            }
        }
        if (!destroy) {   // rigid-body separation: momentum and angular momentum of the whole are untouched
            double dp = v2d_len(v2d_sub(b.p, a.p));
            CHECK_MSG(dp < 1e-3 * a.mass + 1e-3, "%s: linear momentum changed by %.4f", what, dp);
            CHECK_MSG(fabs(b.L - a.L) < 1e-3 * (fabs(a.L) + 1.0) + 1.0, "%s: angular momentum %.3f -> %.3f", what, a.L, b.L);
        }
    }
    (void)rockets;
    CHECK_MSG(ran >= ntrials / 2, "fuzz coverage: only %d of %d trials ran", ran, ntrials);
    CHECK_MSG(pieces >= ran && crewed >= ran / 4, "fuzz coverage: %d new pieces, %d crewed trials in %d", pieces, crewed, ran);
}

TEST(austg_split_fuzz_detach_conserves_everything) { split_fuzz(0, 300); }
TEST(austg_split_fuzz_destroy_accounts_for_crew_and_parts) { split_fuzz(1, 300); }

// ---- the sweep rules: what cull / clear / evict may and may not take ---------------------------------------
static int put_craft(int ci, CraftKind kind, int crew, double dx) {
    int i, k;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (!s_w.crafts[i].alive && i != s_w.active) break;
    if (i == WORLD_MAX_CRAFTS) return -1;
    s_w.crafts[i] = s_w.crafts[ci];
    s_w.crafts[i].alive = 1;
    s_w.crafts[i].uid = s_w.nextUid++;
    s_w.crafts[i].kind = kind;
    s_w.crafts[i].crew = crew;
    s_w.crafts[i].remote = 0;
    s_w.crafts[i].needSplit = 0;
    s_w.crafts[i].onRails = 0;
    s_w.crafts[i].pos = v2d_add(s_w.crafts[ci].pos, v2d(dx, 0.0));
    for (k = 0; k < s_w.crafts[i].nparts; k++) s_w.crafts[i].parts[k].seated = 0;
    if (crew > 0) s_w.crafts[i].parts[0].seated = (uint8_t)crew;
    return i;
}

static int lineup(int *deb, int *rem, int *pend, int *unm, int *crw, int *astro, int *rails) {
    int ci;
    stack(&s_bp, 0, 0);
    ci = orbit_spawn(&s_bp, 0.0);
    s_w.crafts[ci].crew = 1;
    *deb = put_craft(ci, CRAFT_DEBRIS, 0, 40000.0);   // far piece of debris
    *rem = put_craft(ci, CRAFT_DEBRIS, 0, 50000.0);
    s_w.crafts[*rem].remote = 1;                      // another player's: only its owner may touch it
    *pend = put_craft(ci, CRAFT_DEBRIS, 0, 60000.0);
    s_w.crafts[*pend].needSplit = 1;                  // still waiting for world_split
    *unm = put_craft(ci, CRAFT_ROCKET, 0, 70000.0);
    *crw = put_craft(ci, CRAFT_ROCKET, 1, 80000.0);
    *astro = put_craft(ci, CRAFT_ASTRONAUT, 0, 90000.0);
    *rails = put_craft(ci, CRAFT_DEBRIS, 0, 100000.0);
    s_w.crafts[*rails].onRails = 1;
    return ci;
}

TEST(austg_clear_debris_takes_only_free_debris) {
    int ci, deb, rem, pend, unm, crw, astro, rails, n;
    ci = lineup(&deb, &rem, &pend, &unm, &crw, &astro, &rails);
    n = world_clear_debris(&s_w);
    CHECK_MSG(n == 2, "cleared %d (want the free piece and the on-rails one)", n);
    CHECK(!s_w.crafts[deb].alive);
    CHECK_MSG(s_w.crafts[ci].alive && s_w.crafts[rem].alive && s_w.crafts[pend].alive, "active / remote / pending craft swept");
    CHECK_MSG(s_w.crafts[unm].alive && s_w.crafts[crw].alive && s_w.crafts[astro].alive, "a ship or astronaut swept as debris");
}

TEST(austg_cull_takes_only_far_free_debris) {
    int ci, deb, rem, pend, unm, crw, astro, rails;
    ci = lineup(&deb, &rem, &pend, &unm, &crw, &astro, &rails);
    world_cull(&s_w);
    CHECK_MSG(!s_w.crafts[deb].alive, "free debris 40 km away kept");
    CHECK_MSG(s_w.crafts[ci].alive && s_w.crafts[rem].alive && s_w.crafts[rails].alive, "active / remote / on-rails craft culled");
    CHECK_MSG(s_w.crafts[unm].alive && s_w.crafts[crw].alive && s_w.crafts[astro].alive, "a ship or astronaut culled as debris");
    {   // near debris is never culled
        int near = put_craft(ci, CRAFT_DEBRIS, 0, 100.0);
        world_cull(&s_w);
        CHECK(s_w.crafts[near].alive);
    }
}

TEST(austg_evict_slot_order_and_protection) {
    int ci, deb, rem, pend, unm, crw, astro, rails, got, nDrop;
    ci = lineup(&deb, &rem, &pend, &unm, &crw, &astro, &rails);
    s_w.nevents = 0;
    got = world_evict_slot(&s_w);   // farthest debris that is not remote / pending
    CHECK_MSG(got == rails, "first pick %d, want the farthest free debris %d", got, rails);
    got = world_evict_slot(&s_w);
    CHECK_MSG(got == deb, "second pick %d, want %d", got, deb);
    CHECK_MSG(tf_events(&s_w, EV_CRAFT_DROPPED, 0) == 0, "a drop was announced while debris was still taken");
    got = world_evict_slot(&s_w);   // no debris left: the uncrewed ship, never the crewed one or the astronaut
    CHECK_MSG(got == unm, "third pick %d, want the uncrewed ship %d", got, unm);
    nDrop = tf_events(&s_w, EV_CRAFT_DROPPED, 1);
    CHECK_MSG(nDrop == 1, "dropping a ship must be announced once, got %d", nDrop);
    got = world_evict_slot(&s_w);
    CHECK_MSG(got < 0, "evicted %d: crewed ship, astronaut, active, remote and pending must all be safe", got);
    CHECK(s_w.crafts[ci].alive && s_w.crafts[rem].alive && s_w.crafts[pend].alive && s_w.crafts[crw].alive && s_w.crafts[astro].alive);
}

// ---- staging order: every press fires a later stage, every staged part of the flown craft fires, it ends ----------
static int unfired(const Part *p) {
    switch (g_parts[p->def].kind) {
    case PK_ENGINE: case PK_SRB: case PK_DECOUPLER: case PK_SIDESEP: return !(p->state & PS_ACTIVE);
    case PK_SHELL: return !(p->state & PS_HALF);
    default: return 0;
    }
}

TEST(austg_staging_presses_fire_each_stage_once_in_order) {
    static Craft bp;
    int k, trials = 0, presses = 0;
    for (k = 0; k < 120; k++) {
        int ci, n, press, last = -1, guard;
        char what[48];
        n = random_design(&bp, 6 + irnd(40));
        if (n < 3) continue;
        ci = orbit_spawn(&bp, 0.0);
        s_w.crafts[ci].crew = 0;
        fill_world(ci, 18);
        trials++;
        snprintf(what, sizeof what, "staging fuzz #%d", k);
        guard = craft_max_stage(&s_w.crafts[ci]) + 3;
        for (press = 0; press < guard; press++) {
            const Craft *c = &s_w.crafts[s_w.active];
            int s = craft_next_live_stage(c);
            if (s < 0) break;
            CHECK_MSG(s > last, "%s: press %d fires stage %d after stage %d", what, press, s, last);
            last = s;
            world_stage(&s_w);
            presses++;
            CHECK_MSG(s_w.crafts[s_w.active].alive, "%s: the flown craft vanished on press %d", what, press);
            CHECK_MSG(s_w.crafts[s_w.active].nextStage > s, "%s: nextStage %d did not pass stage %d", what, s_w.crafts[s_w.active].nextStage, s);
            s_w.nevents = 0;
        }
        CHECK_MSG(press < guard, "%s: still %d presses after the highest stage", what, press);
        {
            const Craft *c = &s_w.crafts[s_w.active];
            int i;
            for (i = 0; i < c->nparts; i++)
                CHECK_MSG(!(part_alive(&c->parts[i]) && c->parts[i].stage >= 0 && c->parts[i].stage < c->nextStage && unfired(&c->parts[i])),
                          "%s: part %d (def %d, stage %d) was skipped by staging", what, i, c->parts[i].def, c->parts[i].stage);
        }
    }
    CHECK_MSG(trials >= 60 && presses >= trials, "staging fuzz coverage: %d trials, %d presses", trials, presses);
}

// ---- fairing: the shell halves leave with the stage; nothing else may appear or vanish ----------------------------
TEST(austg_fairing_stage_fire_conserves_parts_mass_fuel_momentum) {
    int fairs[2] = { P_FAIRING_2, P_FAIRING_3 }, v;
    for (v = 0; v < 2; v++) {
        int base, t, ci, presses, shells = 0, i;
        char what[40];
        blueprint_clear(&s_bp);
        base = blueprint_place_root(&s_bp, P_TANK_2x2);
        t = blueprint_attach(&s_bp, fairs[v], base, ATT_TOP, 0.0f, 0);
        if (t >= 0) blueprint_attach(&s_bp, P_PROBE, t, ATT_TOP, 0.0f, 0);
        fairing_autofit(&s_bp);
        blueprint_autostage(&s_bp);
        for (i = 0; i < s_bp.nparts; i++) shells += g_parts[s_bp.parts[i].def].kind == PK_SHELL;
        ci = orbit_spawn(&s_bp, 0.02);
        snprintf(what, sizeof what, "fairing %d", v);
        CHECK_MSG(shells >= 2, "%s: design has %d shell halves", what, shells);
        presses = fire_all_check(ci, 0, 1, what);
        CHECK_MSG(presses >= 1, "%s: no press", what);
    }
}
