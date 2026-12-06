// test_dockap.c - the docking autopilot (ap_start_dock): qualification reasons and seeded
// random runs from different orbits, craft designs, port sizes and sides, and a tumbling target.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dockap.h"
#include "sim/simint.h"

// One run's outcome.
typedef struct {
    int docked, collided, ticks;
    double time, fuel, worst;   // game seconds, mass spent (kg), closest speed seen near contact
    char why[48];
    double closeIn, vHit;   // s from closing in to docked; speed between the two just before
    int broke, kept;        // something blew up or shattered; still docked and whole 25 s later
} Out;

static unsigned s_rng;
static double rnd(double lo, double hi) {
    s_rng = s_rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (double)(s_rng >> 8) / 16777216.0;
}

// Tug / ship: pod, port (top or bottom of the stack), tank, mono tank, engine, two RCS quads.
// kind 0: port on the nose; 1: port 2 on the nose (2 m parts); 2: port below the engine stack
// (the nose carries a probe core instead).
static int s_rcsA = 1;   // 0: the flying craft in run() has no thrusters
static int s_noport;   // 1: build ships without a docking port
static double s_ang, s_altd;   // fixed phase offset (rad) and altitude difference (m) for run(); 0 = random
static void ship(Craft *bp, int kind, int rcs) {
    int pod, t, m, e, d = kind == 1 ? P_DOCK_2 : P_DOCK_1;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, kind == 1 ? P_POD3 : P_POD1);
    if (kind != 2 && !s_noport) blueprint_attach(bp, d, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, kind == 1 ? P_TANK_2x2 : P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    m = blueprint_attach(bp, kind == 1 ? P_MONO_2 : P_MONO_1, t, ATT_BOTTOM, 0.0f, 0);
    e = blueprint_attach(bp, kind == 1 ? P_ENG_LUMEN : P_ENG_WREN, m, ATT_BOTTOM, 0.0f, 0);
    if (kind == 2 && !s_noport) blueprint_attach(bp, d, e, ATT_BOTTOM, 0.0f, 0);
    if (rcs) blueprint_attach(bp, P_RCS_QUAD, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(bp, P_RTG, m, ATT_SIDE_L, 0.0f, 0);
    blueprint_autostage(bp);
}

static void place(World *w, int ci, double ang, double alt, double dir) {
    const Body *e = &g_bodies[BODY_EARTH];
    tf_place(w, ci, BODY_EARTH, ang, alt, 0, 0.0, dir * sqrt(e->gm / (e->radius + alt)));
}

static void run(unsigned seed, int kindA, int kindB, double spin, Out *o) {
    static World w;
    static Craft bpa, bpb;
    static Autopilot ap;
    ApControl k;
    Craft cb;
    const Craft *a, *b;
    int ia, ib, pairs0, uidB, i, j, parts0, near = 0;
    double tIn = -1.0;
    double altA, altB, ang, dir;
    memset(o, 0, sizeof *o);
    s_rng = seed * 2654435761u + 12345u;
    altA = rnd(120e3, 300e3);
    altB = rnd(120e3, 300e3);
    ang = rnd(0.15, 1.2) * (rnd(0.0, 1.0) < 0.5 ? -1.0 : 1.0);
    if (s_ang != 0.0) { ang = s_ang; altA = 250e3; altB = altA + s_altd; }
    dir = 1.0;
    ship(&bpa, kindA, s_rcsA);
    ship(&bpb, kindB, 1);
    ia = tf_spawn(&w, &bpa);
    place(&w, ia, 0.4, altA, dir);
    blueprint_spawn(&bpb, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    place(&w, ib, 0.4 + ang, altB, dir);
    w.crafts[ib].rot += rnd(-3.0, 3.0);
    w.crafts[ib].angv = spin;
    w.crafts[ib].sas = 0;   // a dead target keeps tumbling
    w.crafts[ib].onRails = 0;
    w.active = ia;
    a = &w.crafts[ia];
    b = &w.crafts[ib];
    uidB = b->uid;
    pairs0 = dock_pairs(a);
    parts0 = a->nparts + b->nparts;
    if (!ap_start_dock(&ap, &w, ib)) { snprintf(o->why, sizeof o->why, "%s", ap.why); return; }
    for (i = 0; i < 400000 && ap_running(&ap); i++) {
        Vec2d d;
        double rs;
        ap_update(&ap, &w, TF_DT, &k);
        ap_apply(&w, &k);
        world_step(&w, TF_DT);
        for (j = 0; j < w.nevents; j++) o->broke |= w.events[j].type == EV_EXPLODE || w.events[j].type == EV_SHATTER;
        w.nevents = 0;
        if (ap.dk.nr && tIn < 0.0) tIn = w.time;
        d = v2d_sub(a->pos, b->pos);
        rs = v2d_len(v2d_sub(a->vel, b->vel));
        if (dock_pairs(a) == pairs0) o->vHit = rs;
        if (v2d_len(d) < 6.0 && rs > 1.2 && dock_pairs(a) == pairs0) { o->collided = 1; o->worst = rs; }
        if (v2d_len(d) < 40.0) near++;
        b = &w.crafts[ib];
        if (!b->alive || b->uid != uidB) break;
    }
    o->ticks = i;
    o->time = w.time;
    o->docked = dock_pairs(a) > pairs0;
    o->fuel = ap.dk.mass0 - ap.dk.massLast;
    snprintf(o->why, sizeof o->why, "%s", ap.why);
    (void)near;
    if (!o->docked) return;
    o->closeIn = tIn < 0.0 ? 0.0 : o->time - tIn;
    for (i = 0; i < 1500; i++) {
        world_step(&w, TF_DT);
        for (j = 0; j < w.nevents; j++) o->broke |= w.events[j].type == EV_EXPLODE || w.events[j].type == EV_SHATTER;
        w.nevents = 0;
    }
    o->kept = dock_pairs(a) > pairs0 && a->nparts == parts0;
}

// Seeded sweep: every seed picks its own altitudes, phase angle, designs (nose / bottom
// ports, 1 m / 2 m ports) and a tumble rate; all must dock without a hard contact.
static void sweep(int n, int first, int *pass, int *coll, double *fuel, double *tmax, double spinMax) {
    int s;
    *pass = *coll = 0;
    *fuel = *tmax = 0.0;
    for (s = first; s < first + n; s++) {
        Out o;
        int big = s % 4 == 3, ka = big ? 1 : (s % 2) * 2, kb = big ? 1 : ((s / 2) % 2) * 2;
        double spin = spinMax * (double)((s % 3) - 1);
        run((unsigned)s, ka, kb, spin, &o);
        if (o.docked && !o.collided) {
            (*pass)++;
            *fuel += o.fuel;
            if (o.time > *tmax) *tmax = o.time;
        } else printf("  seed %d A%d B%d spin %.4f: docked=%d collided=%d (%.1f m/s) t=%.0f why=%s\n", s, ka, kb, spin, o.docked, o.collided, o.worst, o.time, o.why);
        if (o.collided) (*coll)++;
    }
}

TEST(dockap_sweep_still_target) {
    int pass, coll, n = getenv("DK_LONG") ? 24 : 6;
    double fuel, tmax;
    sweep(n, 1, &pass, &coll, &fuel, &tmax, 0.0);
    printf("  still target: %d / %d docked, %d hard contacts, mean mass spent %.1f kg, longest %.0f s\n", pass, n, coll, fuel / (pass ? pass : 1), tmax);
    CHECK(pass == n);
    CHECK(coll == 0);
}

TEST(dockap_sweep_tumbling_target) {
    int pass, coll, n = getenv("DK_LONG") ? 24 : 6;
    double fuel, tmax;
    sweep(n, 101, &pass, &coll, &fuel, &tmax, 0.02);
    printf("  tumbling target: %d / %d docked, %d hard contacts, mean mass spent %.1f kg, longest %.0f s\n", pass, n, coll, fuel / (pass ? pass : 1), tmax);
    CHECK(pass == n);
    CHECK(coll == 0);
}

// Start 117: the ship came in at 50 m/s, braked late and hit the target.
TEST(dockap_brakes_in_time) {
    int pass, coll;
    double fuel, tmax;
    sweep(1, 117, &pass, &coll, &fuel, &tmax, 0.02);
    CHECK(pass == 1);
}

// A second craft of design `kind` in the same Earth orbit height, `ang` rad ahead.
static int add_ship(World *w, int kind, int rcs, int noport, double ang) {
    static Craft bp, cb;
    int i;
    s_noport = noport;
    ship(&bp, kind, rcs);
    s_noport = 0;
    blueprint_spawn(&bp, &cb, 0.0, 50 + kind, 0);
    i = world_add_craft(w, &cb);
    place(w, i, 0.4 + ang, 200e3, 1.0);
    return i;
}

static void drain(Craft *c, int fuel, int mono) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        PartContent pc = part_content(c->parts[i].def);
        if ((pc == PC_FUEL && fuel) || (pc == PC_MONO && mono)) c->parts[i].fuel = 0.0f;
    }
}

static int is(const char *a, const char *b) { return a && strcmp(a, b) == 0; }

// Every reason the lists can show, and that START refuses with the same words.
TEST(dockap_reasons) {
    static World w;
    static Craft bp;
    static Autopilot ap;
    int a, ok, nop, big, land, moon, nr, i;
    s_noport = 0;
    ship(&bp, 0, 1);
    a = tf_spawn(&w, &bp);
    place(&w, a, 0.4, 200e3, 1.0);
    ok = add_ship(&w, 0, 1, 0, 0.3);
    nop = add_ship(&w, 0, 1, 1, 0.5);
    big = add_ship(&w, 1, 1, 0, 0.7);
    land = add_ship(&w, 0, 1, 0, 0.9);
    w.crafts[land].grounded = 1;
    moon = add_ship(&w, 0, 1, 0, 1.1);
    w.crafts[moon].soi = BODY_MOON;
    nr = add_ship(&w, 0, 0, 0, 1.3);
    CHECK(dockap_why_a(&w, a) == NULL);
    CHECK(dockap_why_b(&w, a, ok) == NULL);
    CHECK(is(dockap_why_b(&w, a, a), "THIS IS THE FLYING CRAFT"));
    CHECK(is(dockap_why_b(&w, a, nop), "NO FREE DOCKING PORT"));
    CHECK(is(dockap_why_b(&w, a, big), "NO PORT THAT FITS"));
    CHECK(is(dockap_why_b(&w, a, land), "NOT IN ORBIT"));
    CHECK(is(dockap_why_b(&w, a, moon), "DIFFERENT PLANET"));
    CHECK(dockap_why_b(&w, a, nr) == NULL);          // the target needs no RCS
    CHECK(dockap_why_a(&w, nr) == NULL);             // wheels and the engine do it
    CHECK(is(dockap_why_a(&w, nop), "NO FREE DOCKING PORT"));
    CHECK(is(dockap_why_a(&w, land), "NOT IN ORBIT"));
    drain(&w.crafts[ok], 1, 1);
    CHECK(is(dockap_why_a(&w, ok), "NO FUEL"));
    drain(&w.crafts[a], 0, 1);
    CHECK(dockap_why_a(&w, a) == NULL);
    drain(&w.crafts[nr], 1, 0);
    CHECK(is(dockap_why_a(&w, nr), "NO FUEL"));
    for (i = 0; i < w.crafts[a].nparts; i++)         // no wheels left: only the dry thrusters
        if (g_parts[w.crafts[a].parts[i].def].torque > 0.0f) w.crafts[a].parts[i].def = P_TANK_1x2;
    CHECK(dockap_why_a(&w, a) != NULL);
    w.active = nop;
    CHECK(!ap_start_dock(&ap, &w, a) && is(ap.why, "NO FREE DOCKING PORT") && !ap_running(&ap));
    w.active = a;
    w.active = ok;
    CHECK(!ap_start_dock(&ap, &w, moon) && is(ap.why, "NO FUEL"));
}

// A run ends cleanly when the player stops it, the target is lost, or it leaves the planet.
TEST(dockap_run_ends) {
    static World w;
    static Craft bp;
    static Autopilot ap;
    ApControl k;
    int a, b, i, r;
    for (r = 0; r < 3; r++) {
        s_noport = 0;
        ship(&bp, 0, 1);
        a = tf_spawn(&w, &bp);
        place(&w, a, 0.4, 200e3, 1.0);
        b = add_ship(&w, 0, 1, 0, 0.3);
        CHECK(ap_start_dock(&ap, &w, b));
        for (i = 0; i < 600; i++) {
            ap_update(&ap, &w, TF_DT, &k);
            ap_apply(&w, &k);
            world_step(&w, TF_DT);
            w.nevents = 0;
        }
        CHECK(ap_running(&ap));
        if (r == 0) ap_stop(&ap);
        if (r == 1) w.crafts[b].alive = 0;
        if (r == 2) w.crafts[b].soi = BODY_MOON;
        ap_update(&ap, &w, TF_DT, &k);
        ap_apply(&w, &k);
        CHECK(!ap_running(&ap));
        if (r == 1) CHECK(is(ap.why, "TARGET LOST"));
        if (r == 2) CHECK(is(ap.why, "DIFFERENT PLANET"));
        ap_update(&ap, &w, TF_DT, &k);
        ap_apply(&w, &k);
        CHECK(w.crafts[a].throttle == 0.0f && w.crafts[a].rcsX == 0.0f && w.crafts[a].rcsY == 0.0f);   // hands back: nothing pushing
    }
}

// The RCS fuel goes halfway through: the wheels and the main engine finish the docking.
TEST(dockap_rcs_runs_out) {
    static World w;
    static Craft bp;
    static Autopilot ap;
    ApControl k;
    int a, b, i, pairs, hard = 0;
    s_noport = 0;
    ship(&bp, 0, 1);
    a = tf_spawn(&w, &bp);
    place(&w, a, 0.4, 200e3, 1.0);
    b = add_ship(&w, 0, 1, 0, 1e-4);
    pairs = dock_pairs(&w.crafts[a]);
    CHECK(ap_start_dock(&ap, &w, b));
    for (i = 0; i < 400000 && ap_running(&ap); i++) {
        if (i == 300) drain(&w.crafts[a], 0, 1);
        ap_update(&ap, &w, TF_DT, &k);
        ap_apply(&w, &k);
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (w.crafts[b].alive && v2d_len(v2d_sub(w.crafts[a].pos, w.crafts[b].pos)) < 6.0 &&
            v2d_len(v2d_sub(w.crafts[a].vel, w.crafts[b].vel)) > 1.2) hard = 1;
    }
    CHECK_MSG(dock_pairs(&w.crafts[a]) == pairs + 1, "not docked: %s", ap.why);
    CHECK(!hard);
}

// No thrusters at all, three designs, still and tumbling targets.
TEST(dockap_no_rcs) {
    static const double spin[] = { 0.0, 0.02, 0.002 };
    int pass, coll, i, n = getenv("DK_LONG") ? 24 : 5;
    double fuel, tmax;
    s_rcsA = 0;
    for (i = 0; i < 3; i++) {
        sweep(n, 1, &pass, &coll, &fuel, &tmax, spin[i]);
        printf("  no RCS, spin %.3f: %d / %d docked, %d hard contacts, longest %.0f s\n", spin[i], pass, n, coll, tmax);
        CHECK(pass == n);
        CHECK(coll == 0);
    }
    s_rcsA = 1;
}

// No thrusters, closing in faster (it took about 215 s still and 200 s turning slowly): never a
// part broken or a bounce, and the two meet well under the speed the ports take.
TEST(dockap_no_rcs_closes_faster) {
    static const double spin[] = { 0.0, 0.002 };
    int i, s, n = getenv("DK_LONG") ? 40 : 10;
    s_rcsA = 0;
    for (i = 0; i < 2; i++) {
        double mean = 0.0, vmax = 0.0;
        for (s = 1; s <= n; s++) {
            Out o;
            int big = s % 4 == 3, ka = big ? 1 : (s % 2) * 2, kb = big ? 1 : ((s / 2) % 2) * 2;
            run((unsigned)s, ka, kb, s % 2 ? spin[i] : -spin[i], &o);
            CHECK_MSG(o.docked && !o.collided && !o.broke && o.kept, "seed %d: docked %d collided %d broke %d kept %d %s", s, o.docked, o.collided, o.broke, o.kept, o.why);
            mean += o.closeIn / n;
            vmax = fmax(vmax, o.vHit);
        }
        printf("  no RCS, spin %.3f: close-in %.0f s on average, fastest meeting %.2f m/s\n", spin[i], mean, vmax);
        CHECK(mean > 0.0 && mean < 180.0);
        CHECK(vmax < 0.9);
    }
    s_rcsA = 1;
}

// With thrusters the flight is still the old one (numbers from before the no-RCS mode).
TEST(dockap_rcs_same_as_before) {
    Out o;
    run(1, 2, 0, 0.0, &o);
    CHECK_NEAR(o.time, 2791.8, 5.0);
    CHECK_NEAR(o.fuel, 463.4, 2.0);
    run(4, 0, 0, 0.0, &o);
    CHECK_NEAR(o.time, 2349.6, 5.0);
    CHECK_NEAR(o.fuel, 335.3, 2.0);
}

// Starts that ended in NO SAFE TRANSFER when it looked only one orbit ahead.
TEST(dockap_looks_several_orbits_ahead) {
    int pass, coll;
    double fuel, tmax;
    sweep(1, 53, &pass, &coll, &fuel, &tmax, 0.0);
    CHECK(pass == 1);
    sweep(1, 278, &pass, &coll, &fuel, &tmax, 0.0);
    CHECK(pass == 1);
    sweep(1, 1016, &pass, &coll, &fuel, &tmax, 0.02);
    CHECK(pass == 1);
    sweep(1, 1284, &pass, &coll, &fuel, &tmax, 0.02);
    CHECK(pass == 1);
}

// Starts only a few hundred metres to a few km apart (the straight-to-close-in path).
TEST(dockap_near_starts) {
    static const double ang[] = { 1.7e-4, 4e-4, 1.5e-3, -1.7e-4, 1.7e-5, -3e-5 };
    int i;
    for (i = 0; i < 6; i++) {
        Out o;
        s_ang = ang[i];
        s_altd = 0.0;
        run(7u + (unsigned)i, 0, 0, 0.0, &o);
        s_ang = 0.0;
        printf("  near start %.1e rad: docked=%d collided=%d t=%.0f s mass %.1f kg why=%s\n", ang[i], o.docked, o.collided, o.time, o.fuel, o.why);
        CHECK(o.docked && !o.collided);
    }
}
