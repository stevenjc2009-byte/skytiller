// test_apland.c - the landing autopilot (ap_start_land): seeded runs from random orbits with
// four designs on six worlds, and the reasons it refuses with.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/terrain.h"

enum { LANDER = 0, WIDE, CAPSULE, LANDER_CHUTE };

typedef struct {
    int started, done, broken, parts, legs;
    double v, vh, lean;   // speed down and sideways at the first contact; lean from upright at rest (deg)
    char why[48];
} Out;

static unsigned s_rng;
static double rnd(double lo, double hi) {
    s_rng = s_rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (double)(s_rng >> 8) / 16777216.0;
}

static void design(Craft *bp, int kind) {
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, kind == WIDE ? P_POD3 : P_POD1);
    if (kind == CAPSULE) {
        blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
        p = blueprint_attach(bp, P_HEATSHIELD_2, p, ATT_BOTTOM, 0.0f, 0);
        p = blueprint_attach(bp, P_DECOUPLER_2, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
    } else {
        if (kind == LANDER_CHUTE) blueprint_attach(bp, P_CHUTE, p, ATT_TOP, 0.0f, 0);
        p = blueprint_attach(bp, P_SOLAR_DRUM, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, kind == WIDE ? P_TANK_3x4 : P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, kind == WIDE ? P_LEGS_L : P_LEGS, t, ATT_SIDE_R, kind == WIDE ? -1.5f : -1.0f, 1);
    }
    blueprint_attach(bp, kind == WIDE || kind == CAPSULE ? P_ENG_LUMEN : P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// A craft of that design somewhere on an orbit with a low point lo..hi radii above the ground.
static int orbit_start(World *w, int kind, int body, unsigned seed, double lo, double hi) {
    const Body *b = &g_bodies[body];
    Craft bp;
    double safe = b->radius + fmax(b->atmoHeight, 1.2 * b->terrainAmp + 500.0), rp, ra, e, h, th, r, dir;
    int ci;
    s_rng = seed * 2654435761u + 777u;
    design(&bp, kind);
    ci = tf_spawn(w, &bp);
    rp = safe + rnd(lo, hi) * b->radius;
    ra = rp + rnd(0.0, 1.0) * hi * b->radius;
    e = (ra - rp) / (ra + rp);
    h = sqrt(b->gm * rp * (1.0 + e));
    th = rnd(-3.0, 3.0);
    r = h * h / b->gm / (1.0 + e * cos(th));
    dir = rnd(0.0, 1.0) < 0.5 ? -1.0 : 1.0;
    w->time = rnd(0.0, 1e6);
    tf_place(w, ci, body, rnd(-3.14, 3.14), r - b->radius, 0, b->gm / h * e * sin(th), dir * h / r);
    orbit_from_state(&w->crafts[ci].orbit, body, b->gm, tf_rel_pos(w, ci), tf_rel_vel(w, ci), w->time);
    w->crafts[ci].rot = rnd(-3.0, 3.0);
    w->crafts[ci].sas = 1;
    return ci;
}

static void fly(World *w, Out *o) {
    static Autopilot ap;
    ApControl k;
    int i, j, down = 0;
    const Craft *c = &w->crafts[w->active];
    Vec2d up;
    memset(o, 0, sizeof *o);
    if (!ap_start_land(&ap, w)) { snprintf(o->why, sizeof o->why, "%s", ap.why); return; }
    o->started = 1;
    for (i = 0; i < 900000 && ap_running(&ap); i++) {
        Vec2d v = tf_rel_vel(w, w->active);
        up = v2d_norm(tf_rel_pos(w, w->active));
        ap_update(&ap, w, TF_DT, &k);
        ap_apply(w, &k);
        world_step(w, TF_DT);
        for (j = 0; j < w->nevents; j++) {
            int t = w->events[j].type;
            if (w->events[j].craft == w->active && (t == EV_EXPLODE || t == EV_BURNUP || t == EV_CHUTE_RIP || t == EV_SHATTER)) o->broken++;
        }
        w->nevents = 0;
        c = &w->crafts[w->active];
        if (!c->alive || c->destroyedFlag) { o->broken += 100; break; }
        if (c->grounded && !down) {
            down = 1;
            o->v = -v2d_dot(v, up);
            o->vh = fabs(v2d_cross(up, v));
        }
    }
    up = v2d_norm(tf_rel_pos(w, w->active));
    o->done = ap.phase == AP_DONE && c->grounded && c->throttle == 0.0f;
    o->parts = c->nparts;
    o->lean = fabs(wrap_angle(c->rot - atan2(up.y, up.x) + 1.5707963)) * 57.29578;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS && c->parts[i].anim > 0.99f) o->legs++;
    snprintf(o->why, sizeof o->why, "%s", ap.why);
}

static void many(int kind, int body, double lo, double hi, double vMax, int parts, int legs, int n) {
    static World w;
    Out o;
    int s;
    for (s = 1; s <= n; s++) {
        orbit_start(&w, kind, body, (unsigned)s, lo, hi);
        fly(&w, &o);
        CHECK_MSG(o.done && !o.broken && o.parts == parts && o.legs == legs && o.v > 0.0 && o.v < vMax && o.vh < 1.2 && o.lean < 30.0,
                  "%s design %d seed %d: done %d broken %d parts %d legs %d down %.2f sideways %.2f lean %.0f %s",
                  g_bodies[body].name, kind, s, o.done, o.broken, o.parts, o.legs, o.v, o.vh, o.lean, o.why);
    }
}

TEST(apland_moon) { many(LANDER, BODY_MOON, 0.05, 0.5, 2.0, 6, 2, 3); many(WIDE, BODY_MOON, 0.05, 0.5, 2.0, 6, 2, 2); }
TEST(apland_mars) { many(LANDER, BODY_MARS, 0.05, 0.5, 2.0, 6, 2, 2); many(LANDER_CHUTE, BODY_MARS, 0.05, 0.5, 2.0, 7, 2, 2); }
TEST(apland_mercury) { many(LANDER, BODY_MERCURY, 0.05, 0.5, 2.0, 6, 2, 2); many(WIDE, BODY_MERCURY, 0.05, 0.5, 2.0, 6, 2, 2); }
TEST(apland_phobos) { many(LANDER, BODY_PHOBOS, 0.05, 0.5, 1.0, 6, 2, 3); }
TEST(apland_jupiter_moons) { many(LANDER, BODY_GANYMEDE, 0.05, 0.5, 2.0, 6, 2, 2); many(WIDE, BODY_IO, 0.05, 0.5, 2.0, 6, 2, 2); }
TEST(apland_earth_capsule) { many(CAPSULE, BODY_EARTH, 0.02, 0.1, 8.0, 3, 0, 3); }

// A long wait for the planned burn, or a long night: it has to leave soon enough to still have the
// power to turn at the end (all of these failed with the battery check taken out).
static void power(int kind, int body, double lo, double hi, unsigned s) {
    static World w;
    Out o;
    orbit_start(&w, kind, body, s, lo, hi);
    fly(&w, &o);
    CHECK_MSG(o.done && !o.broken, "%s design %d seed %u: %s broken %d", g_bodies[body].name, kind, s, o.why, o.broken);
}

TEST(apland_leaves_before_power_is_gone) {
    power(CAPSULE, BODY_EARTH, 0.02, 0.1, 13);
    power(CAPSULE, BODY_EARTH, 0.02, 0.1, 14);
    power(WIDE, BODY_GANYMEDE, 0.05, 0.5, 12);
    power(WIDE, BODY_GANYMEDE, 0.05, 0.5, 36);
    power(LANDER, BODY_IO, 0.05, 0.5, 11);
    power(LANDER, BODY_IO, 0.05, 0.5, 36);
    power(WIDE, BODY_GANYMEDE, 0.05, 1.0, 30);   // half-lit panels taken as a steady income
    power(WIDE, BODY_IO, 0.05, 1.0, 13);
    power(LANDER, BODY_GANYMEDE, 0.05, 1.0, 12);   // a battery too small for the night side
    power(LANDER, BODY_IO, 0.05, 1.0, 143);
}

static int refused(World *w, const char *why) {
    static Autopilot ap;
    int ok = !ap_start_land(&ap, w) && !ap_running(&ap) && strcmp(ap.why, why) == 0;
    if (!ok) printf("  wanted %s, got %s\n", why, ap.why);
    return ok;
}

TEST(apland_refuses) {
    static World w;
    Craft bp;
    int c, i;
    orbit_start(&w, LANDER, BODY_JUPITER, 1, 0.1, 0.2);
    CHECK(refused(&w, "NO SURFACE TO LAND ON"));
    orbit_start(&w, WIDE, BODY_MARS, 1, 0.1, 0.2);
    CHECK(refused(&w, "NOT ENOUGH THRUST"));
    c = orbit_start(&w, LANDER, BODY_MOON, 1, 0.1, 0.2);
    for (i = 0; i < w.crafts[c].nparts; i++)
        if (part_content(w.crafts[c].parts[i].def) == PC_FUEL) w.crafts[c].parts[i].fuel *= 0.1f;
    craft_recompute(&w.crafts[c]);
    CHECK(refused(&w, "NOT ENOUGH FUEL"));
    for (i = 0; i < w.crafts[c].nparts; i++)
        if (part_content(w.crafts[c].parts[i].def) == PC_FUEL) w.crafts[c].parts[i].fuel = 0.0f;
    CHECK(refused(&w, "NO ENGINE WITH FUEL"));
    c = orbit_start(&w, CAPSULE, BODY_EARTH, 1, 0.02, 0.1);
    i = tf_find(&w.crafts[c], P_CHUTE);
    w.crafts[c].parts[i].def = P_RTG;
    CHECK(refused(&w, "NEEDS PARACHUTES"));
    c = orbit_start(&w, LANDER, BODY_EARTH, 1, 0.02, 0.1);
    for (i = 0; i < w.crafts[c].nparts; i++)
        if (part_content(w.crafts[c].parts[i].def) == PC_FUEL) w.crafts[c].parts[i].fuel *= 0.2f;
    craft_recompute(&w.crafts[c]);
    CHECK(refused(&w, "NEEDS A HEAT SHIELD OR FUEL"));
    design(&bp, LANDER);
    tf_spawn(&w, &bp);
    tf_run(&w, 3.0);
    CHECK(refused(&w, "ALREADY DOWN"));
}
