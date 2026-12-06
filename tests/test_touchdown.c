// test_touchdown.c - the TOO FAST warning (sim/touchdown.c) against real simulated landings: it must
// stay quiet on every landing that breaks nothing and come early on every one that does.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/atmo.h"
#include "sim/autopilot.h"
#include "sim/bodies.h"
#include "sim/collide.h"
#include "sim/orbit.h"
#include "sim/staging.h"
#include "sim/terrain.h"
#include "sim/thrust_lit.h"
#include "sim/touchdown.h"

enum { LANDER = 0, WIDE, CAPSULE, LANDER_CHUTE, HEAVY_CHUTE };

typedef struct {
    int broke;          // parts broke or burnt
    int warned;         // the warning showed at least once
    double lead;        // s from the first time it showed to the first break
    double shownAt;     // m above ground when it first showed
    int shownSecs;      // the seconds it first showed
} Td;

static unsigned s_rng;
static double rnd(double lo, double hi) {
    s_rng = s_rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (double)(s_rng >> 8) / 16777216.0;
}

static void design(Craft *bp, int kind) {   // the landing autopilot test designs, plus two with a chute
    int p, t;
    blueprint_clear(bp);
    int wide = kind == WIDE || kind == HEAVY_CHUTE;
    p = blueprint_place_root(bp, wide ? P_POD3 : P_POD1);
    if (kind == CAPSULE) {
        blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
        p = blueprint_attach(bp, P_HEATSHIELD_2, p, ATT_BOTTOM, 0.0f, 0);
        p = blueprint_attach(bp, P_DECOUPLER_2, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
    } else {
        if (kind == LANDER_CHUTE || kind == HEAVY_CHUTE) blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
        p = blueprint_attach(bp, P_SOLAR_DRUM, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, wide ? P_TANK_3x4 : P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, wide ? P_LEGS_L : P_LEGS, t, ATT_SIDE_R, wide ? -1.5f : -1.0f, 1);
    }
    blueprint_attach(bp, wide || kind == CAPSULE ? P_ENG_LUMEN : P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// A bare capsule: pod, parachute, heat shield.
static void capsule(Craft *bp) {
    int p;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
    blueprint_attach(bp, P_HEATSHIELD_2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Every engine lit and every leg out, upright at `alt` m over the ground (com), moving vr up, vt along.
static int place(World *w, const Craft *bp, int body, double ang, double alt, double vr, double vt, int lit) {
    int ci = tf_spawn(w, bp), i;
    Craft *c = &w->crafts[ci];
    w->time = 1000.0;
    tf_place(w, ci, body, ang, alt, 1, vr, vt);
    for (i = 0; i < c->nparts; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (k == PK_LEGS) { c->parts[i].state |= PS_ACTIVE; c->parts[i].anim = 1.0f; }
        if (k == PK_ENGINE && lit) c->parts[i].state |= PS_ACTIVE;
    }
    c->nextStage = 99;
    c->sas = 1;
    craft_recompute(c);
    return ci;
}

static double clearance(const World *w) {
    const Craft *c = &w->crafts[w->active];
    return collide_altitude(c->soi, tf_rel_pos(w, w->active)) - (double)c->halfExtent;
}

// Steps the world once with the watcher looking; keeps the record.
typedef struct { TouchdownWatch tw; double t, tShown, tHit; int down; } Run;

static void step(World *w, Run *r, Td *o) {
    int j;
    world_step(w, TF_DT);
    r->t += TF_DT;
    for (j = 0; j < w->nevents; j++) {
        int e = w->events[j].type;
        if ((e == EV_EXPLODE || e == EV_BURNUP) && w->events[j].craft == w->active) {
            if (!o->broke) r->tHit = r->t;
            o->broke++;
        }
    }
    w->nevents = 0;
    if (w->crafts[w->active].grounded || w->crafts[w->active].floating) r->down++;
    touchdown_watch(&r->tw, w);
    if (r->tw.on && !o->warned && !o->broke) {
        o->warned = 1;
        r->tShown = r->t;
        o->shownAt = clearance(w);
        o->shownSecs = touchdown_secs(&r->tw, w->time);
    }
}

static void finish(Run *r, Td *o) {
    if (o->warned && o->broke) o->lead = r->tHit - r->tShown;
}

// Hands off (the engines as they are) until it has been down 2 s.
static Td coast(World *w, double maxT) {
    static Run r;
    Td o;
    memset(&r, 0, sizeof r);
    memset(&o, 0, sizeof o);
    while (r.t < maxT && r.down < 120 && w->crafts[w->active].alive && o.broke < 1) step(w, &r, &o);
    finish(&r, &o);
    return o;
}

// A pilot who falls, then lights the engine so as to need `share` of its spare push.
static Td pilot(World *w, double share, double maxT) {
    static Run r;
    Td o;
    int burning = 0, done = 0;
    memset(&r, 0, sizeof r);
    memset(&o, 0, sizeof o);
    while (r.t < maxT && r.down < 120 && w->crafts[w->active].alive && o.broke < 1) {
        Craft *c = &w->crafts[w->active];
        Vec2d pos = tf_rel_pos(w, w->active), up = v2d_norm(pos);
        double G = g_bodies[c->soi].gm / v2d_dot(pos, pos), vz = v2d_dot(tf_rel_vel(w, w->active), up);
        double pf = g_bodies[c->soi].atmoHeight > 0.0 ? atmo_pressure_frac(c->soi, v2d_len(pos) - g_bodies[c->soi].radius - clearance(w)) : 0.0;
        double a = craft_lit_thrust(c, pf, 0.0) / (double)c->mass, spare = a - G, h = fmax(clearance(w), 0.0);
        double want = sqrt(2.0 * share * spare * h + 1.5 * 1.5);
        if (r.down) done = 1;   // touched: engine off for good
        if (-vz >= want) burning = 1;
        c->throttle = (float)(burning && !done ? clampd((G + share * spare + (-vz - want)) / a, 0.0, 1.0) : 0.0);
        if (burning && -vz < 1.5) c->throttle = (float)(done ? 0.0 : G / a);
        step(w, &r, &o);
    }
    finish(&r, &o);
    return o;
}

// The landing autopilot from a random orbit.
static Td autoland(World *w, int kind, int body, unsigned seed, double lo, double hi, int *done) {
    static Autopilot ap;
    static Run r;
    const Body *b = &g_bodies[body];
    double safe = b->radius + fmax(b->atmoHeight, 1.2 * b->terrainAmp + 500.0), rp, ra, e, h, th, rr, dir;
    ApControl k;
    Craft bp;
    Td o;
    int ci, i;
    memset(&r, 0, sizeof r);
    memset(&o, 0, sizeof o);
    s_rng = seed * 2654435761u + 777u;
    design(&bp, kind);
    ci = tf_spawn(w, &bp);
    rp = safe + rnd(lo, hi) * b->radius;
    ra = rp + rnd(0.0, 1.0) * hi * b->radius;
    e = (ra - rp) / (ra + rp);
    h = sqrt(b->gm * rp * (1.0 + e));
    th = rnd(-3.0, 3.0);
    rr = h * h / b->gm / (1.0 + e * cos(th));
    dir = rnd(0.0, 1.0) < 0.5 ? -1.0 : 1.0;
    w->time = rnd(0.0, 1e6);
    tf_place(w, ci, body, rnd(-3.14, 3.14), rr - b->radius, 0, b->gm / h * e * sin(th), dir * h / rr);
    orbit_from_state(&w->crafts[ci].orbit, body, b->gm, tf_rel_pos(w, ci), tf_rel_vel(w, ci), w->time);
    w->crafts[ci].rot = rnd(-3.0, 3.0);
    w->crafts[ci].sas = 1;
    *done = 0;
    if (!ap_start_land(&ap, w)) return o;
    for (i = 0; i < 900000 && ap_running(&ap) && w->crafts[w->active].alive; i++) {
        ap_update(&ap, w, TF_DT, &k);
        ap_apply(w, &k);
        step(w, &r, &o);
    }
    *done = ap.phase == AP_DONE && w->crafts[w->active].grounded;
    finish(&r, &o);
    return o;
}

static void quiet(const char *what, int body, int kind, Td o) {
    CHECK_MSG(!o.broke && !o.warned, "%s %s %d: broke %d warned %d at %.0f m (%d s)", what, g_bodies[body].name, kind,
              o.broke, o.warned, o.shownAt, o.shownSecs);
}

static void warned(const char *what, int body, int kind, Td o, double lead) {
    CHECK_MSG(o.broke && o.warned && o.lead >= lead, "%s %s %d: broke %d warned %d, %.2f s before (%d s shown)",
              what, g_bodies[body].name, kind, o.broke, o.warned, o.lead, o.shownSecs);
}

static void autos(int kind, int body, double lo, double hi, int n) {
    static World w;
    int s, done;
    for (s = 1; s <= n; s++) {
        Td o = autoland(&w, kind, body, (unsigned)s, lo, hi, &done);
        CHECK_MSG(done, "%s %d seed %d did not land", g_bodies[body].name, kind, s);
        quiet("autopilot", body, kind * 100 + s, o);
    }
}

TEST(touchdown_quiet_autopilot_moon) { autos(LANDER, BODY_MOON, 0.05, 0.5, 8); autos(WIDE, BODY_MOON, 0.05, 0.5, 8); }
TEST(touchdown_quiet_autopilot_mercury_io) { autos(LANDER, BODY_MERCURY, 0.05, 0.5, 6); autos(WIDE, BODY_IO, 0.05, 0.5, 6); }
TEST(touchdown_quiet_autopilot_mars) { autos(LANDER, BODY_MARS, 0.05, 0.5, 8); autos(LANDER_CHUTE, BODY_MARS, 0.05, 0.5, 8); }
TEST(touchdown_quiet_autopilot_ganymede_phobos) { autos(LANDER, BODY_GANYMEDE, 0.05, 0.5, 6); autos(LANDER, BODY_PHOBOS, 0.05, 0.5, 4); }
TEST(touchdown_quiet_autopilot_earth_capsule) { autos(CAPSULE, BODY_EARTH, 0.02, 0.1, 8); }

TEST(touchdown_quiet_hand_burns) {
    static World w;
    Craft bp;
    int s, kind, body;
    const int bodies[] = { BODY_MOON, BODY_MERCURY, BODY_IO, BODY_MARS };
    for (kind = LANDER; kind <= WIDE; kind++)
        for (body = 0; body < 4; body++)
            for (s = 0; s < 6; s++) {
                design(&bp, kind);
                if (bodies[body] == BODY_MARS && kind == WIDE) continue;   // too weak to land there on its engine
                place(&w, &bp, bodies[body], 0.7 + 0.9 * s, 40.0 + 350.0 * s, -2.0 * s, 0.0, 1);
                quiet("burn needing 0.6", bodies[body], kind * 100 + s, pilot(&w, 0.6, 300.0));
            }
}

TEST(touchdown_quiet_parachutes_and_splashdown) {
    static World w;
    Craft bp;
    int s, ci, wet = 0;
    for (s = 0; s < 8; s++) {
        double alt = 1500.0 + 900.0 * s;
        capsule(&bp);
        ci = place(&w, &bp, BODY_EARTH, 0.2 + 0.77 * s, alt, -20.0 * s, 5.0 * s, 0);
        staging_arm_chutes(&w, ci);
        quiet("capsule under a chute", BODY_EARTH, s, coast(&w, 900.0));
        wet += w.crafts[ci].floating;
    }
    CHECK_MSG(wet > 0 && wet < 8, "%d of 8 came down on the sea: the test needs both land and water", wet);
}

TEST(touchdown_quiet_low_hops_and_takeoff) {
    static World w;
    Craft bp;
    int ci;
    design(&bp, LANDER);
    place(&w, &bp, BODY_MOON, 1.0, 12.0, 0.0, 0.0, 1);
    quiet("short drop", BODY_MOON, 0, coast(&w, 60.0));
    ci = place(&w, &bp, BODY_MOON, 1.0, 40.0, 25.0, 0.0, 1);
    w.crafts[ci].throttle = 1.0f;
    {   // climbing: never while it goes up
        TouchdownWatch tw;
        int i, on = 0;
        memset(&tw, 0, sizeof tw);
        for (i = 0; i < 600; i++) {
            world_step(&w, TF_DT);
            w.nevents = 0;
            touchdown_watch(&tw, &w);
            on += tw.on;
        }
        CHECK_MSG(on == 0, "warned %d frames while climbing", on);
    }
}

TEST(touchdown_warns_falls_on_airless_ground) {
    static World w;
    Craft bp;
    const int bodies[] = { BODY_MOON, BODY_MERCURY, BODY_IO, BODY_GANYMEDE };
    int s, body;
    for (body = 0; body < 4; body++)
        for (s = 0; s < 6; s++) {
            design(&bp, s & 1 ? WIDE : LANDER);
            place(&w, &bp, bodies[body], 0.4 + s, 150.0 + 300.0 * s, -3.0 * s, 0.0, 1);
            warned("engine idle", bodies[body], s, coast(&w, 900.0), 1.0);
            design(&bp, s & 1 ? WIDE : LANDER);
            place(&w, &bp, bodies[body], 0.4 + s, 150.0 + 300.0 * s, -3.0 * s, 0.0, 0);
            warned("engine not lit", bodies[body], s, coast(&w, 900.0), 4.0);
        }
}

TEST(touchdown_warns_late_burn_and_fast_skid) {
    static World w;
    Craft bp;
    int s;
    for (s = 0; s < 6; s++) {
        design(&bp, LANDER);
        place(&w, &bp, BODY_MOON, 0.3 + s, 600.0 + 250.0 * s, 0.0, 0.0, 1);
        warned("burn far too late", BODY_MOON, s, pilot(&w, 1.8, 300.0), 0.5);
        design(&bp, LANDER);
        place(&w, &bp, BODY_MOON, 0.3 + s, 25.0, -3.0, 60.0 + 10.0 * s, 1);
        warned("fast along the ground", BODY_MOON, s, coast(&w, 120.0), 1.0);
    }
}

TEST(touchdown_warns_in_air) {
    static World w;
    Craft bp;
    int s, ci;
    for (s = 0; s < 6; s++) {
        capsule(&bp);
        place(&w, &bp, BODY_EARTH, 0.2 + 0.77 * s, 800.0 + 400.0 * s, 0.0, 0.0, 0);
        warned("chute not armed", BODY_EARTH, s, coast(&w, 300.0), 3.0);
        design(&bp, HEAVY_CHUTE);   // a heavy lander under one small canopy, engine off
        ci = place(&w, &bp, BODY_EARTH, 1.50 + 0.02 * s, 900.0 + 300.0 * s, -20.0, 0.0, 0);
        staging_arm_chutes(&w, ci);
        warned("too heavy for its chute", BODY_EARTH, s, coast(&w, 600.0), 3.0);
        design(&bp, LANDER);
        place(&w, &bp, BODY_MARS, 0.2 + 0.9 * s, 600.0 + 500.0 * s, 0.0, 0.0, 1);
        warned("engine idle", BODY_MARS, s, coast(&w, 300.0), 1.0);
    }
}

// Quiet from low enough, warns from higher, and the speed it predicts is the real crash speed.
TEST(touchdown_speed_matches_the_real_hit) {
    static World w;
    static Craft bp;
    int s, ci;
    for (s = 0; s < 6; s++) {
        Touchdown t;
        double real;
        design(&bp, LANDER);
        ci = place(&w, &bp, BODY_MOON, 0.9 + s, 120.0 + 200.0 * s, -4.0, 3.0, 0);
        touchdown_check(&w, ci, TD_BRAKE, &t);
        CHECK_MSG(t.speed > 1.2 * t.tol, "fall %d predicts %.1f over %.1f", s, t.speed, t.tol);
        while (w.crafts[ci].alive && !w.crafts[ci].crashN && w.time < 1200.0) { world_step(&w, TF_DT); w.nevents = 0; }
        real = (double)w.crafts[ci].crashV;
        CHECK_MSG(fabs(t.speed - real) < 0.1 * real + 1.0 && fabs(t.secs - (w.time - 1000.0)) < 0.1 * t.secs + 0.5,
                  "fall %d: said %.1f m/s in %.1f s, was %.1f in %.1f s", s, t.speed, t.secs, real, w.time - 1000.0);
    }
    design(&bp, LANDER);
    ci = place(&w, &bp, BODY_MOON, 1.0, 20.0, -1.0, 0.0, 0);
    {
        Touchdown low, high;
        touchdown_check(&w, ci, TD_BRAKE, &low);
        ci = place(&w, &bp, BODY_MOON, 1.0, 120.0, -1.0, 0.0, 0);
        touchdown_check(&w, ci, TD_BRAKE, &high);
        CHECK_MSG(!low.warn && high.warn && high.speed > high.tol && low.speed <= low.tol,
                  "low %d %.1f/%.1f high %d %.1f/%.1f", low.warn, low.speed, low.tol, high.warn, high.speed, high.tol);
    }
}

// An angle on Earth where the water is between lo and hi metres deep (the craft's whole width of it).
static double water_spot(double lo, double hi, int nth) {
    double a, sea = terrain_sea_level(BODY_EARTH), r = g_bodies[BODY_EARTH].radius;
    int found = 0;
    for (a = -3.14; a < 3.14; a += 2.0 / r) {
        double d0 = sea - terrain_height(BODY_EARTH, a - 4.0 / r), d1 = sea - terrain_height(BODY_EARTH, a);
        double d2 = sea - terrain_height(BODY_EARTH, a + 4.0 / r);
        if (d0 > lo && d0 < hi && d1 > lo && d1 < hi && d2 > lo && d2 < hi) {
            if (found++ == nth) return a;
            a += 200.0 / r;
        }
    }
    return 100.0;
}

// place() counts from the ground: this much more puts the height over the water instead.
static double above_bed(double ang) {
    return fmax(0.0, terrain_sea_level(BODY_EARTH) - terrain_height(BODY_EARTH, ang));
}

// The sea forgives a harder hit, but not where the bed is just under the surface.
TEST(touchdown_shallow_water_counts_as_ground) {
    static World w;
    Craft bp;
    int s;
    for (s = 0; s < 4; s++) {
        double shallow = water_spot(0.1, 0.5, s), deep = water_spot(12.0, 1e9, s);
        CHECK_MSG(shallow < 99.0 && deep < 99.0, "no water spot %d: %f %f", s, shallow, deep);
        design(&bp, CAPSULE);   // from 4.5 m: about 9 m/s, over the engine bell on ground and under it at sea
        place(&w, &bp, BODY_EARTH, shallow, 4.5 + above_bed(shallow), 0.0, 0.0, 0);
        warned("over shallow water", BODY_EARTH, s, coast(&w, 60.0), 0.2);
        place(&w, &bp, BODY_EARTH, deep, 4.5 + above_bed(deep), 0.0, 0.0, 0);
        quiet("over deep water", BODY_EARTH, s, coast(&w, 60.0));
        place(&w, &bp, BODY_EARTH, deep, 18.0 + above_bed(deep), 0.0, 0.0, 0);   // about 18 m/s: too much for the sea too
        warned("hard into deep water", BODY_EARTH, s, coast(&w, 60.0), 0.5);
        design(&bp, LANDER);   // its feet never touch the sea: the engine bell is what goes in first
        place(&w, &bp, BODY_EARTH, deep, 18.0 + above_bed(deep), 0.0, 0.0, 0);
        warned("lander into deep water", BODY_EARTH, s, coast(&w, 60.0), 0.5);
    }
}

// ASK-A5 with NEW-2: on Titan a bare capsule breaks at a speed its parts take elsewhere.
TEST(touchdown_titan_capsule_without_a_chute) {
    static World w;
    Craft bp;
    int s, ci;
    for (s = 0; s < 5; s++) {
        capsule(&bp);   // low drops hit under what the parts take (about 8 m/s), and still lose the pod
        place(&w, &bp, BODY_TITAN, 0.3 + s, 30.0 + 5.0 * s, -3.0, 0.0, 0);
        warned("capsule, chute packed, low", BODY_TITAN, s, coast(&w, 200.0), 3.0);
        capsule(&bp);   place(&w, &bp, BODY_TITAN, 0.3 + s, 150.0 + 60.0 * s, -3.0, 0.0, 0);
        warned("capsule, chute packed", BODY_TITAN, s, coast(&w, 900.0), 5.0);
        capsule(&bp);   ci = place(&w, &bp, BODY_TITAN, 0.3 + s, 600.0 + 200.0 * s, -3.0, 0.0, 0);
        staging_arm_chutes(&w, ci);
        quiet("capsule under a chute", BODY_TITAN, s, coast(&w, 2000.0));
    }
}
