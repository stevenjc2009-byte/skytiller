// test_audit_auap.c - audit (agent tag -auap): autopilot properties driven through the real sim
// (ap_update / ap_apply / world_step): landing envelope, ascent, ground-too-steep boundary, degenerate
// crafts, time warp, determinism. Numbers are printed so design limits are on record.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot.h"
#include "sim/autopilot_int.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/terrain.h"
#include "sim/transfer.h"
#include "sim/launchsite.h"

void nav_test_rocket(Craft *bp, int full);              // test_transfer.c
int nav_test_orbit(World *w, int body, double alt, double ang);

// ------------------------------------------------------------------------------------------ helpers

typedef struct { int engine, tank, nEng; } Dsg;

// pod + drum + tank + engine(s) + legs. nEng 1 = bottom engine, 2 = two side engines (mirrored).
static void lander(Craft *bp, const Dsg *d) {
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    p = blueprint_attach(bp, P_SOLAR_DRUM, p, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, d->tank, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_LEGS, t, ATT_SIDE_R, blueprint_leg_off(P_LEGS, &bp->parts[t], -9.0f), 1);   // lowest on the tank: legs have a fixed length, the feet must clear the bell as far as they can
    if (d->nEng == 1) blueprint_attach(bp, d->engine, t, ATT_BOTTOM, 0.0f, 0);
    else blueprint_attach(bp, d->engine, t, ATT_SIDE_R, 0.5f, 1);
    blueprint_autostage(bp);
}

static void set_fuel(Craft *c, double frac) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_content(c->parts[i].def) == PC_FUEL) c->parts[i].fuel = (float)(frac * (double)g_parts[c->parts[i].def].fuelMax);
    craft_recompute(c);
}

static double lit_thrust(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_ENGINE) f += (double)g_parts[c->parts[i].def].thrust;
    return f;
}

static double twr_of(const Craft *c, int body) {
    double g = g_bodies[body].gm / (g_bodies[body].radius * g_bodies[body].radius);
    return lit_thrust(c) / ((double)c->mass * g);
}


// A design (engine, tank, n) and a fuel share whose start TWR on `body` is nearest `twr`, with at least
// dvMin m/s. Returns the TWR it really has.
static double pick_design(int body, double twr, double dvMin, Dsg *out, double *fracOut) {
    static const int engs[] = { P_ENG_WREN, P_ENG_KESTREL, P_ENG_LUMEN };
    static const int tanks[] = { P_TANK_2x2, P_TANK_2x4, P_TANK_2x8, P_TANK_3x8 };
    static World w;
    double bestErr = 1e30, bestT = 0.0, f;
    int e, t, ci;
    Craft bp;
    *fracOut = 1.0;
    for (e = 0; e < 3; e++)
        for (t = 0; t < 4; t++) {
            Dsg d;
            d.engine = engs[e]; d.tank = tanks[t]; d.nEng = 1;
            lander(&bp, &d);
            ci = tf_spawn(&w, &bp);
            for (f = 1.0; f >= 0.1; f -= 0.02) {
                double tw, err;
                set_fuel(&w.crafts[ci], f);
                if (transfer_dv_have(&w.crafts[ci]) < dvMin) continue;
                tw = twr_of(&w.crafts[ci], body);
                err = fabs(log(tw / twr));
                if (err < bestErr) { bestErr = err; bestT = tw; *out = d; *fracOut = f; }
            }
        }
    return bestT;
}

// ------------------------------------------------------------------------------------ the flight loop

typedef struct {
    int started, done, failed, frames, nan, broke, grounded, running, maxWarpBurn, maxWarpAny;
    double burnT0;
    double simT, vz, vh, fuel0, fuel1, dvUsed, dvHave0, dvHave1, maxFlips1s, flips;
    char why[40], status[48];
    unsigned long long hash;
} Run;

static double fuel_kg(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_content(c->parts[i].def) == PC_FUEL) f += (double)c->parts[i].fuel;
    return f;
}

static int fin(double x) { return isfinite(x); }

static int craft_finite(const Craft *c) {
    int i;
    if (!fin(c->pos.x) || !fin(c->pos.y) || !fin(c->vel.x) || !fin(c->vel.y) || !fin(c->rot) || !fin(c->angv) ||
        !fin(c->mass) || !fin(c->throttle)) return 0;
    for (i = 0; i < c->nparts; i++)
        if (!fin(c->parts[i].fuel) || c->parts[i].fuel < -0.001f) return 0;
    return 1;
}

static unsigned long long mix(unsigned long long h, double d) {
    unsigned long long u;
    memcpy(&u, &d, sizeof u);
    h ^= u + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
    return h;
}

// Fly the running autopilot `ap` until it ends or maxFrames. warpFloor > 0: the warp level is never
// below that after ap_apply (a player holding the warp button).
static double s_dryAlt, s_dryT;   // > 0: all fuel vanishes when the craft is under that height / that long after the start
static int s_dried, s_trace;

static void fly(World *w, Autopilot *ap, int maxFrames, int warpFloor, Run *r) {
    ApControl k;
    double flipT[64];
    int nFlip = 0, on = 0, i, j;
    const Craft *c = &w->crafts[w->active];
    double t0 = w->time;
    r->fuel0 = fuel_kg(c);
    r->dvHave0 = transfer_dv_have(c);
    for (i = 0; i < maxFrames && ap_running(ap); i++) {
        Vec2d rel = tf_rel_pos(w, w->active), vel = tf_rel_vel(w, w->active), up = v2d_norm(rel);
        int now;
        if (!s_dried && ((s_dryAlt > 0.0 && (double)c->altitude < s_dryAlt && c->altitude > 0.0f) || (s_dryT > 0.0 && w->time - t0 > s_dryT))) {
            Craft *m = &w->crafts[w->active];
            int q;
            for (q = 0; q < m->nparts; q++)
                if (part_content(m->parts[q].def) == PC_FUEL) m->parts[q].fuel = 0.0f;
            craft_recompute(m);
            s_dried = 1;
        }
        ap_update(ap, w, TF_DT, &k);
        ap_apply(w, &k);
        if (w->warpIndex < warpFloor) w->warpIndex = world_clamp_warp(w, warpFloor);
        if (w->warpIndex > r->maxWarpAny) r->maxWarpAny = w->warpIndex;
        if (k.throttle > 0.1f) {
            if (w->warpIndex > r->maxWarpBurn) r->maxWarpBurn = w->warpIndex;
            if (r->burnT0 == 0.0) r->burnT0 = w->time;
        }
        if (!fin(k.throttle) || !fin(k.rotInput) || !fin(k.rcsX) || !fin(k.rcsY) || k.throttle < 0.0f || k.throttle > 1.0f) r->nan++;
        r->hash = mix(mix(mix(r->hash, (double)k.throttle), (double)k.rotInput), (double)k.warp + 0.5 * k.stage);
        world_step(w, TF_DT);
        for (j = 0; j < w->nevents; j++) {
            int t = w->events[j].type;
            if (w->events[j].craft == w->active && (t == EV_EXPLODE || t == EV_BURNUP || t == EV_CHUTE_RIP || t == EV_SHATTER)) r->broke++;
        }
        w->nevents = 0;
        c = &w->crafts[w->active];
        if (!c->alive || c->destroyedFlag) { r->broke += 100; break; }
        if (!craft_finite(c)) r->nan++;
        now = c->throttle > 0.1f;   // the last trim of a burn feathers 0.00-0.03 for a moment: not counted
        if (now != on) {   // throttle on / off edge
            on = now;
            r->flips += 1.0;
            if (s_trace) printf("    flip t=%.2f on=%d phase %d thr %.2f alt %.0f fuel %.0f\n", w->time - t0, on, (int)ap->phase, (double)c->throttle, (double)c->altitude, fuel_kg(c));
            if (nFlip < 64) flipT[nFlip++] = w->time;
            else { memmove(flipT, flipT + 1, 63 * sizeof *flipT); flipT[63] = w->time; }
            for (j = nFlip - 1; j >= 0 && w->time - flipT[j] <= 1.0; j--) {}
            if ((double)(nFlip - 1 - j) > r->maxFlips1s) r->maxFlips1s = (double)(nFlip - 1 - j);
        }
        if (c->grounded && !r->grounded) {
            r->grounded = 1;
            r->vz = -v2d_dot(vel, up);
            r->vh = fabs(v2d_cross(up, vel));
        }
        r->frames++;
    }
    r->simT = w->time - t0;
    r->fuel1 = fuel_kg(c);
    r->dvHave1 = transfer_dv_have(c);
    r->dvUsed = ap->dvUsed;
    r->done = ap->phase == AP_DONE;
    r->failed = ap->phase == AP_ABORT;
    snprintf(r->why, sizeof r->why, "%s", ap->why);
    snprintf(r->status, sizeof r->status, "%s", k.status);
    r->hash = mix(mix(mix(mix(r->hash, c->pos.x), c->pos.y), c->vel.x), c->vel.y);
    r->hash = mix(mix(r->hash, c->rot), r->fuel1);
}

// A flat patch (small ap_site_rough everywhere within +-600 m) of `body`.
static double flat_angle(int body) {
    double a, R = g_bodies[body].radius, x;
    for (a = 0.3; a < 6.2; a += 40.0 / R) {
        double m = 0.0;
        for (x = -600.0; x <= 600.0; x += 20.0) m = fmax(m, ap_site_rough(body, a + x / R));
        if (m < 0.04 && !terrain_sea_at(body, a)) return a;
    }
    return 0.3;
}

static void print_run(const char *tag, const Run *r) {
    printf("  [%s] start %d done %d failed %d '%s' | %d fr %.0f s | touch vz %.2f vh %.2f | broke %d nan %d | flips %.0f (max %.0f/s) | fuel %.0f->%.0f dv %.0f->%.0f\n",
           tag, r->started, r->done, r->failed, r->why, r->frames, r->simT, r->vz, r->vh, r->broke, r->nan, r->flips,
           r->maxFlips1s, r->fuel0, r->fuel1, r->dvHave0, r->dvHave1);
}

// ------------------------------------------------------------------------------------ (1) landing sweep

static int s_nan, s_crash;

static void land_case(int body, double twrWant, int kind, double h, double vz, double vh) {
    static World w;
    static Autopilot ap;
    Craft bp;
    Dsg d;
    Run r;
    double frac, twr, a = flat_angle(body), R = g_bodies[body].radius;
    char tag[80];
    int ci;
    twr = pick_design(body, twrWant, kind == 0 ? 2300.0 : 800.0, &d, &frac);
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    set_fuel(&w.crafts[ci], frac);
    memset(&r, 0, sizeof r);
    if (kind == 0) {
        double v = sqrt(g_bodies[body].gm / (R + h));
        tf_place(&w, ci, body, a, h, 0, 0.0, v);
        orbit_from_state(&w.crafts[ci].orbit, body, g_bodies[body].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time);
    } else {
        tf_place(&w, ci, body, a, h, 1, vz, vh);
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    w.crafts[ci].sas = 1;
    r.started = ap_start_land(&ap, &w);
    snprintf(tag, sizeof tag, "%s TWR %.2f(want %.1f) %s h%.0f vz%.0f vh%.0f", g_bodies[body].name, twr, twrWant, kind ? "direct" : "orbit", h, vz, vh);
    if (r.started) fly(&w, &ap, 600000, 0, &r);
    else snprintf(r.why, sizeof r.why, "%s", ap.why);
    print_run(tag, &r);
    s_nan += r.nan;
    if (r.started && (!r.done || r.broke || r.vz > 3.0)) s_crash++;
    if (twr < 1.0) CHECK_MSG(!r.started, "%s: started with TWR < 1", tag);
}

TEST(auap_land_sweep_moon) {
    static const double twr[] = { 0.9, 1.2, 2.0, 5.0 };
    int i;
    s_nan = s_crash = 0;
    for (i = 0; i < 4; i++) {
        land_case(BODY_MOON, twr[i], 0, 25000.0, 0.0, 0.0);
        land_case(BODY_MOON, twr[i], 1, 3000.0, -40.0, 0.0);
        land_case(BODY_MOON, twr[i], 1, 800.0, -60.0, 15.0);
    }
    CHECK(s_nan == 0 && s_crash == 0);
}

TEST(auap_land_sweep_mars) {
    static const double twr[] = { 0.9, 1.2, 2.0, 5.0 };
    int i;
    s_nan = s_crash = 0;
    for (i = 0; i < 4; i++) {
        land_case(BODY_MARS, twr[i], 1, 3000.0, -40.0, 0.0);
        land_case(BODY_MARS, twr[i], 1, 800.0, -60.0, 15.0);
    }
    CHECK(s_nan == 0 && s_crash == 0);
}

// ---- (1b) direct (already coming down) starts: accepted => must land softly, whether or not the engine is lit

static int s_bad;

static void direct_case(int body, double twrWant, int prelit, double h, double vz, double vh) {
    static World w;
    static Autopilot ap;
    Craft bp;
    Dsg d;
    Run r;
    double frac, twr, a = flat_angle(body);
    char tag[96];
    int ci;
    twr = pick_design(body, twrWant, 800.0, &d, &frac);
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    set_fuel(&w.crafts[ci], frac);
    tf_place(&w, ci, body, a, h, 1, vz, vh);
    world_step(&w, TF_DT);
    w.nevents = 0;
    if (prelit) world_stage(&w);
    w.crafts[ci].sas = 1;
    memset(&r, 0, sizeof r);
    r.started = ap_start_land(&ap, &w);
    snprintf(tag, sizeof tag, "%s TWR %.2f %s h%.0f vz%.0f vh%.0f", g_bodies[body].name, twr, prelit ? "lit" : "unlit", h, vz, vh);
    if (r.started) fly(&w, &ap, 60000, 0, &r);
    else snprintf(r.why, sizeof r.why, "%s", ap.why);
    print_run(tag, &r);
    s_nan += r.nan;
    if (r.started && (!r.done || r.broke || r.vz > 3.0)) {
        s_bad++;
        printf("    ^^^ accepted but did not land softly\n");
    }
}

static void direct_grid(int body, double twr, int prelit) {
    static const double hs[] = { 300.0, 2000.0 }, vzs[] = { -20.0, -110.0 }, vhs[] = { 0.0, 20.0 };
    int i, j, k;
    for (i = 0; i < 2; i++)
        for (j = 0; j < 2; j++)
            for (k = 0; k < 2; k++) direct_case(body, twr, prelit, hs[i], vzs[j], vhs[k]);
}

TEST(auap_land_direct_accepted_means_soft_moon) {
    s_nan = s_bad = 0;
    direct_grid(BODY_MOON, 2.0, 0);
    direct_grid(BODY_MOON, 2.0, 1);
    CHECK_MSG(s_bad == 0, "%d accepted runs did not land softly", s_bad);
    CHECK(s_nan == 0);
}

TEST(auap_land_direct_accepted_means_soft_mars) {
    s_nan = s_bad = 0;
    direct_grid(BODY_MARS, 2.0, 0);
    direct_grid(BODY_MARS, 2.0, 1);
    CHECK_MSG(s_bad == 0, "%d accepted runs did not land softly", s_bad);
    CHECK(s_nan == 0);
}

// ---- (1c) the tank runs dry on the way down: it must give up cleanly (stop, say so, no chatter, no NaN)

static void dry_case(int body, int kind, double h, double vz, double dryAlt, double dryT) {
    static World w;
    static Autopilot ap;
    Craft bp;
    Dsg d;
    Run r;
    double frac, a = flat_angle(body), R = g_bodies[body].radius;
    char tag[96];
    int ci, i;
    ApControl k;
    pick_design(body, 2.0, kind == 0 ? 2300.0 : 800.0, &d, &frac);
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    set_fuel(&w.crafts[ci], frac);
    if (kind == 0) {
        tf_place(&w, ci, body, a, h, 0, 0.0, sqrt(g_bodies[body].gm / (R + h)));
        orbit_from_state(&w.crafts[ci].orbit, body, g_bodies[body].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time);
    } else {
        tf_place(&w, ci, body, a, h, 1, vz, 0.0);
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    w.crafts[ci].sas = 1;
    memset(&r, 0, sizeof r);
    s_dryAlt = dryAlt;
    s_dryT = dryT;
    s_dried = 0;
    r.started = ap_start_land(&ap, &w);
    snprintf(tag, sizeof tag, "dry %s %s h%.0f dryAlt %.0f dryT %.0f", g_bodies[body].name, kind ? "direct" : "orbit", h, dryAlt, dryT);
    if (r.started) fly(&w, &ap, 200000, 0, &r);
    print_run(tag, &r);
    CHECK_MSG(r.started && s_dried, "%s: did not start / never ran dry", tag);
    CHECK_MSG((r.failed && !ap_running(&ap) && strcmp(r.why, "OUT OF FUEL") == 0) || r.done, "%s: ended '%s' failed %d", tag, r.why, r.failed);
    CHECK_MSG(r.nan == 0, "%s: %d non-finite / out-of-range controls", tag, r.nan);
    CHECK_MSG(r.maxFlips1s <= 3.0, "%s: throttle chatter, %.0f flips in one second", tag, r.maxFlips1s);
    ap_update(&ap, &w, TF_DT, &k);   // after the end: nothing may be asked
    CHECK(k.throttle == 0.0f && k.stage == 0 && k.warp == 0);
    for (i = 0; i < 600; i++) { world_step(&w, TF_DT); w.nevents = 0; }   // the world goes on without NaN
    CHECK(craft_finite(&w.crafts[ci]));
    s_dryAlt = s_dryT = 0.0;
}

TEST(auap_land_dry_tank_mid_descent) {
    dry_case(BODY_MOON, 1, 3000.0, -40.0, 2500.0, 0.0);   // coasting down: the first thing it does at fuel 0
    dry_case(BODY_MOON, 1, 3000.0, -40.0, 600.0, 0.0);    // during the braking / landing burn
    dry_case(BODY_MOON, 1, 3000.0, -40.0, 60.0, 0.0);     // on the last metres
    dry_case(BODY_MARS, 1, 3000.0, -40.0, 800.0, 0.0);
    dry_case(BODY_MOON, 0, 25000.0, 0.0, 0.0, 400.0);     // dry in orbit while it plans / waits
}

// ---- (2) ascent from every launch berth

static int spawn_site(World *w, const Craft *bp, int site, int slot) {
    Craft c;
    int i;
    world_init(w);
    w->site = (uint8_t)site;
    w->slot = (uint8_t)slot;
    launchsite_set_ground(w, 0);
    blueprint_spawn(bp, &c, 0.0, 0, launchsite_berth(site, slot));
    i = world_add_craft(w, &c);
    w->active = i;
    return i;
}

static int s_ascFrames;

// Fly an ascent (ap_start to Earth) from berth (site, slot). fuelShare < 1: the tanks hold only that.
static void ascent_case(int site, int slot, double fuelShare, int warpFloor, Run *r, Orbit *o, int *orbitOk) {
    static World w;
    static Autopilot ap;
    Craft bp;
    int ci;
    const Craft *c;
    nav_test_rocket(&bp, 1);
    ci = spawn_site(&w, &bp, site, slot);
    if (fuelShare < 1.0) set_fuel(&w.crafts[ci], fuelShare);
    memset(r, 0, sizeof *r);
    r->started = ap_start(&ap, &w, BODY_EARTH);
    fly(&w, &ap, 300000, warpFloor, r);
    c = &w.crafts[ci];
    *orbitOk = c->alive && orbit_from_state(o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci), w.time) == 0;
    r->running = ap_running(&ap);
    s_ascFrames = r->frames;
    terrain_set_pads(1);
}

TEST(auap_ascent_every_site_reaches_orbit) {
    static const int site[] = { 1, 2, 3, 4, 4 }, slot[] = { 0, 0, 0, 0, 1 };
    int i;
    double safe = transfer_safe_radius(BODY_EARTH);
    for (i = 0; i < 5; i++) {
        Run r;
        Orbit o;
        int ok;
        char tag[48];
        ascent_case(site[i], slot[i], 1.0, 0, &r, &o, &ok);
        snprintf(tag, sizeof tag, "ascent site %d slot %d", site[i], slot[i]);
        print_run(tag, &r);
        if (ok) printf("    final orbit: pe %.0f m ap %.0f m e %.4f (safe radius %.0f)\n", o.rp - g_bodies[BODY_EARTH].radius,
                       o.e < 1.0 ? o.ra - g_bodies[BODY_EARTH].radius : -1.0, o.e, safe - g_bodies[BODY_EARTH].radius);
        CHECK_MSG(r.done && ok && o.e < 1.0 && o.rp > safe, "%s: done %d why '%s' status '%s' pe %.0f", tag, r.done, r.why, r.status, ok ? o.rp - g_bodies[BODY_EARTH].radius : -1.0);
        CHECK_MSG(r.nan == 0 && r.broke == 0, "%s: nan %d broke %d", tag, r.nan, r.broke);
    }
}

// Fuel for only part of the climb: it must stop and say so, not loop (and not spin the throttle).
TEST(auap_ascent_runs_out_of_fuel_and_stops) {
    static const double share[] = { 0.15, 0.3, 0.45, 0.6 };
    int i;
    for (i = 0; i < 4; i++) {
        Run r;
        Orbit o;
        int ok;
        char tag[48];
        ascent_case(1, 0, share[i], 0, &r, &o, &ok);
        snprintf(tag, sizeof tag, "ascent fuel %.2f", share[i]);
        print_run(tag, &r);
        if (ok) printf("    end state: pe %.0f ap %.0f e %.3f running %d\n", o.rp - g_bodies[BODY_EARTH].radius, o.e < 1.0 ? o.ra - g_bodies[BODY_EARTH].radius : -1.0, o.e, r.running);
        CHECK_MSG(!r.running, "%s: still running after %d frames (status '%s')", tag, r.frames, r.status);
        CHECK_MSG(r.nan == 0, "%s: nan %d", tag, r.nan);
        CHECK_MSG(r.done || r.failed, "%s: neither done nor failed", tag);
        CHECK_MSG(r.maxFlips1s <= 3.0, "%s: chatter %.0f/s", tag, r.maxFlips1s);
    }
}

// ---- (3) GROUND TOO STEEP: the decision is a pure function of the state, and the boundary is where it says

#define SLOPE_LIM 0.20   // = SLOPE_MAX in autopilot_landchk.c

// What ap_land_ground answers for a craft hovering hb m over angle a with horizontal speed vh.
static const char *steep_ask(World *w, int ci, int body, double a, double hb, double vh) {
    LandAp la;
    Craft *c;
    memset(&la, 0, sizeof la);
    la.powered = 1;
    tf_place(w, ci, body, a, hb, 1, 0.0, vh);
    c = &w->crafts[ci];
    c->altitude = (float)hb;
    return ap_land_ground(c, tf_rel_pos(w, ci), tf_rel_vel(w, ci), &la);
}

// The roughness the check looks at for the same state (mirrors the formula: reach, window, flattest pick).
static double steep_best(int body, double a, double hb, double vh) {
    const Body *b = &g_bodies[body];
    double g = b->gm / (b->radius * b->radius), reach = 0.2 * hb + 10.0 + vh * 1.2 * sqrt(2.0 * fmax(hb, 1.0) / fmax(g, 1e-3));
    return ap_site_rough(body, ap_land_pick(body, a, reach, reach, fmax(3.0, reach / 30.0)));
}

static unsigned s_sr = 12345u;
static double srnd(void) {
    s_sr = s_sr * 1664525u + 1013904223u;
    return (double)(s_sr >> 8) / 16777216.0;
}

typedef struct { double a, best; } Site;

static void steep_scan(int body, int *refusedOut, Site *below, int *nBelow, Site *above, int *nAbove) {
    static World w;
    static const double hbs[] = { 100.0, 1000.0, 3500.0 };
    Craft bp;
    Dsg d = { P_ENG_WREN, P_TANK_2x2, 1 };
    int ci, i, j, nRef = 0, nAll = 0, impure = 0, mismatch = 0, flipHb = 0;
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    *nBelow = *nAbove = 0;
    for (i = 0; i < 1500; i++) {
        double a = srnd() * 6.283185307, prev = -1.0;
        int ref100 = 0;
        for (j = 0; j < 3; j++) {
            const char *r1 = steep_ask(&w, ci, body, a, hbs[j], 0.0), *r2 = steep_ask(&w, ci, body, a, hbs[j], 0.0);
            double best = steep_best(body, a, hbs[j], 0.0);
            int ref = r1 != NULL;
            nAll++;
            nRef += ref;
            if ((r1 == NULL) != (r2 == NULL) || (r1 && r2 && strcmp(r1, r2) != 0)) impure++;
            if (ref != (best > SLOPE_LIM)) mismatch++;
            if (r1 && strcmp(r1, "GROUND TOO STEEP") != 0) mismatch++;
            if (j == 0) ref100 = ref;
            if (j == 0 && best > 0.15 && best <= SLOPE_LIM && *nBelow < 4) { below[*nBelow].a = a; below[*nBelow].best = best; (*nBelow)++; }
            if (j == 0 && best > SLOPE_LIM && best < 0.5 && *nAbove < 4) { above[*nAbove].a = a; above[*nAbove].best = best; (*nAbove)++; }
            if (j > 0 && ref != ref100) flipHb++;
            prev = best;
        }
        (void)prev;
    }
    printf("  [steep scan %s] %d states, %d refused (%.1f%%), impure %d, boundary mismatch %d, refused-at-100m-but-not-higher or reverse %d\n",
           g_bodies[body].name, nAll, nRef, 100.0 * nRef / nAll, impure, mismatch, flipHb);
    *refusedOut = nRef;
    CHECK_MSG(impure == 0, "%s: ap_land_ground answered differently for the same state %d times", g_bodies[body].name, impure);
    CHECK_MSG(mismatch == 0, "%s: ap_land_ground disagrees with its own %.2f boundary %d times", g_bodies[body].name, SLOPE_LIM, mismatch);
}

TEST(auap_steep_boundary_is_consistent) {
    Site below[4], above[4];
    int nb, na, ref, i;
    steep_scan(BODY_MOON, &ref, below, &nb, above, &na);
    CHECK_MSG(ref > 0, "no steep ground found on the Moon to test with");
    for (i = 0; i < nb; i++) printf("    accepted site a=%.6f roughness %.3f\n", below[i].a, below[i].best);
    for (i = 0; i < na; i++) printf("    refused  site a=%.6f roughness %.3f\n", above[i].a, above[i].best);
    steep_scan(BODY_MARS, &ref, below, &nb, above, &na);
    steep_scan(BODY_MERCURY, &ref, below, &nb, above, &na);
}

// The check is skipped above vh 40 m/s and above 4000 m: how many steep sites slip through at the cut-off.
TEST(auap_steep_cutoffs_measured) {
    static World w;
    Craft bp;
    Dsg d = { P_ENG_WREN, P_TANK_2x2, 1 };
    int ci, i, nSteep = 0, nVh = 0, nHb = 0, nHbSteep = 0;
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    for (i = 0; i < 12000; i++) {
        double a = srnd() * 6.283185307;
        if (steep_best(BODY_MOON, a, 100.0, 39.9) > SLOPE_LIM) {
            nSteep++;
            if (steep_ask(&w, ci, BODY_MOON, a, 100.0, 39.9) && !steep_ask(&w, ci, BODY_MOON, a, 100.0, 40.1)) nVh++;
        }
        if (steep_best(BODY_MOON, a, 3999.0, 0.0) > SLOPE_LIM) {
            nHbSteep++;
            if (steep_ask(&w, ci, BODY_MOON, a, 3999.0, 0.0) && !steep_ask(&w, ci, BODY_MOON, a, 4001.0, 0.0)) nHb++;
        }
    }
    printf("  [steep cut-offs, Moon] vh 39.9 -> 40.1 m/s: %d of %d refused sites no longer asked; 3999 -> 4001 m: %d of %d\n", nVh, nSteep, nHb, nHbSteep);
    CHECK(nVh == 0 || nVh <= nSteep);   // measurement: the counts above are the finding
}

// One real-sim descent from rest at 100 m over angle a on the Moon with the given lander. Returns the
// Run; *lean gets the final lean in degrees.
static void steep_fly(const Dsg *d, double frac, double a, Run *r, double *lean) {
    static World w;
    static Autopilot ap;
    Craft bp;
    Vec2d ur;
    int ci;
    double up;
    lander(&bp, d);
    ci = tf_spawn(&w, &bp);
    set_fuel(&w.crafts[ci], frac);
    tf_place(&w, ci, BODY_MOON, a, 100.0, 1, 0.0, 0.0);
    world_step(&w, TF_DT);
    w.nevents = 0;
    w.crafts[ci].sas = 1;
    memset(r, 0, sizeof *r);
    r->started = ap_start_land(&ap, &w);
    if (r->started) fly(&w, &ap, 60000, 0, r);
    else snprintf(r->why, sizeof r->why, "%s", ap.why);
    ur = v2d_norm(tf_rel_pos(&w, ci));
    up = atan2(ur.y, ur.x) - 1.5707963;
    *lean = fabs(remainder(w.crafts[ci].rot - up, 6.283185307)) * 57.29578;
}

// Real sim, both sides of the 0.20 limit. Refused sites must say GROUND TOO STEEP. For accepted ones the
// measured tip-over rate per roughness band is printed (a design number: the limit is a tuning choice).
TEST(auap_steep_real_sim_both_sides_of_limit) {
    static const double lo[] = { 0.05, 0.12, 0.16, 0.215 }, hi[] = { 0.12, 0.16, 0.19, 0.30 };   // the last band is above SLOPE_LIM
    static const int tanks[] = { P_TANK_2x2, P_TANK_3x4 };
    int band, t, n, tries, nRefusedOk = 0, nBad = 0;
    for (t = 0; t < 2; t++) {
        Dsg d;
        double frac;
        d.engine = P_ENG_LUMEN; d.tank = tanks[t]; d.nEng = 1;
        frac = 1.0;
        for (band = 0; band < 4; band++) {
            int found = 0, tipped = 0, soft = 0;
            double worst = 0.0;
            s_sr = 777u + (unsigned)band;
            for (tries = 0; tries < 4000 && found < 4; tries++) {
                double a = srnd() * 6.283185307, m = steep_best(BODY_MOON, a, 100.0, 0.0), lean;
                Run r;
                if (m < lo[band] || m >= hi[band]) continue;
                found++;
                steep_fly(&d, frac, a, &r, &lean);
                if (!r.started) {   // above the limit that is the right answer; below it the check refused a site it had accepted
                    if (m < 0.15 || strcmp(r.why, "GROUND TOO STEEP") != 0) { nBad++; printf("    BAD refused: roughness %.3f why '%s'\n", m, r.why); }
                    continue;
                }
                if (m >= SLOPE_LIM) { nBad++; printf("    BAD started above limit: roughness %.3f\n", m); continue; }   // above the limit and still started
                if (r.done && r.broke == 0 && lean < 30.0) soft++;
                else { tipped++; worst = fmax(worst, lean); }
                if (r.nan || (r.broke && lean < 30.0)) { nBad++; printf("    BAD flight: roughness %.3f nan %d broke %d lean %.0f\n", m, r.nan, r.broke, lean); }   // a lander that tipped over may break parts (fixed legs, 0.4.0); NaN or broken parts while upright never
            }
            printf("  [tip rate] %s roughness %.2f-%.2f: %d sites, landed upright %d, tipped/failed %d (worst lean %.0f)\n",
                   t ? "3x4 tank lander" : "2x2 tank lander", lo[band], hi[band], found, soft, tipped, worst);
        }
    }
    for (n = 0; n < 6; n++) {
        double a, m = 0.0;
        Run r;
        double lean;
        Dsg d = { P_ENG_LUMEN, P_TANK_2x2, 1 };
        s_sr = 999u + (unsigned)n;
        for (tries = 0; tries < 20000; tries++) {
            a = srnd() * 6.283185307;
            m = steep_best(BODY_MOON, a, 100.0, 0.0);
            if (m > SLOPE_LIM && m < 0.5) break;
        }
        if (!(m > SLOPE_LIM && m < 0.5)) continue;
        steep_fly(&d, 1.0, a, &r, &lean);
        if (!r.started && strcmp(r.why, "GROUND TOO STEEP") == 0) nRefusedOk++;
        else printf("    NOT refused above the limit: roughness %.3f started %d why '%s'\n", m, r.started, r.why);
    }
    printf("  [steep above limit] refused with GROUND TOO STEEP: %d of 6\n", nRefusedOk);
    CHECK_MSG(nRefusedOk == 6, "only %d of 6 sites above the limit were refused", nRefusedOk);
    CHECK_MSG(nBad == 0, "%d accepted runs ended with NaN / broken parts / refused after the check passed", nBad);
}

// ---- (4) crafts that cannot fly: no engine, no fuel, a destroyed engine, an engine staged away, one SRB

enum { D_POD, D_TANK_ONLY, D_NOFUEL, D_DEADENG, D_STAGED, D_SRB_SIDE, D_SRB_BOTTOM, D_N };
static const char *const D_NAME[] = { "pod only", "tank no engine", "zero fuel", "destroyed engine", "engine staged away", "single SRB (side)", "single SRB (bottom)" };

static void degen_bp(Craft *bp, int kind) {
    int p, t;
    blueprint_clear(bp);
    p = blueprint_place_root(bp, P_POD1);
    if (kind == D_POD) { blueprint_autostage(bp); return; }
    if (kind == D_STAGED) {
        p = blueprint_attach(bp, P_DECOUPLER_2, p, ATT_BOTTOM, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
        blueprint_autostage(bp);
        return;
    }
    p = blueprint_attach(bp, P_SOLAR_DRUM, p, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    if (kind == D_SRB_SIDE) {   // one booster on a side separator (no mirror)
        int sep = blueprint_attach(bp, P_SIDESEP, t, ATT_SIDE_R, 0.0f, 0);
        CHECK_MSG(sep >= 0 && blueprint_attach(bp, P_SRB_S, sep, ATT_SIDE_R, 0.0f, 0) >= 0, "side SRB did not attach");
    }
    else if (kind == D_SRB_BOTTOM) CHECK_MSG(blueprint_attach(bp, P_SRB_S, t, ATT_BOTTOM, 0.0f, 0) >= 0, "bottom SRB did not attach");
    else if (kind != D_TANK_ONLY) blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Make the craft into the degenerate kind (after spawning) and point w->active at the piece that has the pod.
static void degen_apply(World *w, int ci, int kind) {
    Craft *c = &w->crafts[ci];
    int i, k;
    if (kind == D_NOFUEL) set_fuel(c, 0.0);
    if (kind == D_DEADENG) {
        for (i = 0; i < c->nparts; i++)
            if (g_parts[c->parts[i].def].kind == PK_ENGINE) c->parts[i].state |= PS_DESTROYED;
        craft_recompute(c);
    }
    if (kind == D_STAGED) {
        world_stage(w);
        world_stage(w);
        for (k = 0; k < WORLD_MAX_CRAFTS; k++)
            if (w->crafts[k].alive && tf_find(&w->crafts[k], P_POD1) >= 0) w->active = k;
        w->nevents = 0;
    }
}

static int count_engines(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++)
        if (!(c->parts[i].state & PS_DESTROYED) && g_parts[c->parts[i].def].kind == PK_ENGINE) n++;
    return n;
}

typedef struct { int started, ended, done, running, nan, broke, frames, engines; char why[40]; } DegOut;

// Start one autopilot kind (0 = ascent from the pad, 1 = to Mars from orbit, 2 = land (orbit), 3 = node burn) on the craft.
static void degen_run(int kind, int what, DegOut *o) {
    World *w = malloc(sizeof *w);
    Autopilot *ap = malloc(sizeof *ap);
    Craft bp;
    ApControl k;
    Run r;
    int ci, i;
    memset(o, 0, sizeof *o);
    degen_bp(&bp, kind);
    if (what == 0) { ci = tf_spawn(w, &bp); }
    else {
        double alt = what == 2 ? 30000.0 : 200000.0;
        int body = what == 2 ? BODY_MOON : BODY_EARTH;
        ci = tf_spawn(w, &bp);
        tf_place(w, ci, body, 0.3, alt, 0, 0.0, sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)));
        orbit_from_state(&w->crafts[ci].orbit, body, g_bodies[body].gm, tf_rel_pos(w, ci), tf_rel_vel(w, ci), w->time);
    }
    degen_apply(w, ci, kind);
    o->engines = count_engines(&w->crafts[w->active]);
    w->crafts[w->active].sas = 1;
    memset(&r, 0, sizeof r);
    memset(ap, 0, sizeof *ap);
    if (what == 0 || what == 1) o->started = ap_start(ap, w, what == 0 ? BODY_EARTH : BODY_MARS);
    else if (what == 2) o->started = ap_start_land(ap, w);
    else { Vec2d dv = { 60.0, 0.0 }; o->started = ap_start_node(ap, w, w->time + 300.0, dv); }
    if (o->started) {
        fly(w, ap, 40000, 0, &r);
        o->nan = r.nan;
        o->broke = r.broke;
        o->frames = r.frames;
        o->ended = r.done || r.failed;
        o->done = r.done;
        o->running = ap_running(ap);
        if (o->running) {
            int j;
            const Craft *cc = &w->crafts[w->active];
            printf("    [run ended early] broke %d alive %d destroyed %d at frame %d, alt %.0f, parts %d\n", r.broke, cc->alive, cc->destroyedFlag, r.frames, (double)cc->altitude, cc->nparts);
            for (j = 0; j < 300 && ap_running(ap); j++) { ap_update(ap, w, TF_DT, &k); ap_apply(w, &k); world_step(w, TF_DT); w->nevents = 0; }
            printf("    after 300 more frames: running %d phase %d why '%s'\n", ap_running(ap), (int)ap->phase, ap->why);
            o->running = ap_running(ap);
            o->ended = !o->running;   // lost with the craft: the run noticed and stopped
        }
    }
    snprintf(o->why, sizeof o->why, "%s", ap->why);
    for (i = 0; i < 5; i++) ap_update(ap, w, TF_DT, &k);   // refused / ended: idle, nothing asked
    if (!ap_running(ap)) { if (k.throttle != 0.0f || k.stage) o->nan += 1000; }
    free(ap);
    free(w);
}

TEST(auap_degenerate_crafts_refuse_or_idle) {
    static const char *const WHAT[] = { "ascent", "to Mars", "land", "node burn" };
    int kind, what, nStart = 0;
    for (kind = 0; kind < D_N; kind++)
        for (what = 0; what < 4; what++) {
            DegOut o;
            degen_run(kind, what, &o);
            printf("  [%s | %s] engines %d, %s why '%s'%s, %d frames\n", D_NAME[kind], WHAT[what], o.engines, o.started ? "STARTED" : "refused", o.why,
                   o.started ? (o.done ? ", DONE" : o.ended ? ", failed" : o.running ? ", STILL RUNNING" : ", stopped") : "", o.frames);
            nStart += o.started;
            if (kind == D_POD || kind == D_TANK_ONLY || kind == D_DEADENG || kind == D_STAGED) {
                CHECK_MSG(o.engines == 0, "%s: test craft still has %d engines", D_NAME[kind], o.engines);
                CHECK_MSG(!(o.started && o.done), "%s | %s: an engineless craft reports DONE", D_NAME[kind], WHAT[what]);
            }
            CHECK_MSG(o.started || o.why[0], "%s | %s: refused without a message", D_NAME[kind], WHAT[what]);
            CHECK_MSG(o.nan == 0, "%s | %s: non-finite controls or a command after the end (%d)", D_NAME[kind], WHAT[what], o.nan);
            CHECK_MSG(!o.running, "%s | %s: still running after %d frames", D_NAME[kind], WHAT[what], o.frames);
            if (kind <= D_STAGED && kind != D_TANK_ONLY + 100)
                CHECK_MSG(!o.started || o.ended, "%s | %s: started but never ended", D_NAME[kind], WHAT[what]);
        }
    printf("  [degenerate] %d of %d runs were accepted\n", nStart, D_N * 4);
}

// ---- (5) time warp

// ap_apply: rails warp never survives a lit engine; staging drops rails warp first.
TEST(auap_warp_apply_clamps_and_drops) {
    static World w;
    Craft bp;
    ApControl k;
    int ci;
    nav_test_rocket(&bp, 1);
    ci = tf_spawn(&w, &bp);
    (void)ci;
    memset(&k, 0, sizeof k);
    k.throttle = 1.0f;
    k.warp = 9;
    ap_apply(&w, &k);
    CHECK_MSG(w.warpIndex >= 0 && w.warpIndex <= WORLD_PHYS_WARP_MAX, "throttle 1 + warp request 9 left warpIndex %d", w.warpIndex);
    k.throttle = 0.0f;
    k.warp = 9;
    ap_apply(&w, &k);   // on the pad: rails are not allowed at all
    CHECK_MSG(w.warpIndex <= WORLD_PHYS_WARP_MAX, "pad: warp request 9 left warpIndex %d", w.warpIndex);
    k.warp = 99;
    ap_apply(&w, &k);
    CHECK_MSG(w.warpIndex >= 0 && w.warpIndex < world_warp_count, "warp request 99 left warpIndex %d", w.warpIndex);
    k.warp = -5;
    ap_apply(&w, &k);
    CHECK_MSG(w.warpIndex == 0, "negative warp request left warpIndex %d", w.warpIndex);
    // in orbit, coasting: rails granted; then a stage request must come out at physics warp or lower
    nav_test_orbit(&w, BODY_EARTH, 200000.0, 0.3);
    w.crafts[w.active].onRails = 0;
    k.warp = 8;
    ap_apply(&w, &k);
    printf("  [warp] orbit coast, request 8 -> warpIndex %d\n", w.warpIndex);
    w.warpIndex = 8;
    k.stage = 1;
    k.warp = 8;
    ap_apply(&w, &k);
    w.nevents = 0;
    printf("  [warp] stage with rails request 8 -> warpIndex %d\n", w.warpIndex);
    k.throttle = 1.0f;
    ap_apply(&w, &k);
    CHECK_MSG(w.warpIndex <= WORLD_PHYS_WARP_MAX, "staging + throttle left warpIndex %d", w.warpIndex);
}

// The same flights at forced physics warp 1x..4x (a player pressing the warp button every frame):
// still lands soft / reaches orbit, fuel within a few percent of the 1x run.
TEST(auap_warp_landing_and_ascent_stable) {
    int wi;
    double fuel1x = 0.0, fuelAsc1x = 0.0;
    for (wi = 0; wi <= 3; wi++) {
        static World w;
        static Autopilot ap;
        Craft bp;
        Dsg d;
        Run r;
        Orbit o;
        double frac, a = flat_angle(BODY_MOON);
        int ci;
        char tag[64];
        pick_design(BODY_MOON, 2.0, 800.0, &d, &frac);
        lander(&bp, &d);
        ci = tf_spawn(&w, &bp);
        set_fuel(&w.crafts[ci], frac);
        tf_place(&w, ci, BODY_MOON, a, 3000.0, 1, -40.0, 0.0);
        world_step(&w, TF_DT);
        w.nevents = 0;
        w.crafts[ci].sas = 1;
        memset(&r, 0, sizeof r);
        r.started = ap_start_land(&ap, &w);
        if (r.started) fly(&w, &ap, 200000, wi, &r);
        snprintf(tag, sizeof tag, "land warp %dx", wi + 1);
        print_run(tag, &r);
        CHECK_MSG(r.started && r.done && r.broke == 0 && r.nan == 0 && r.vz < 3.0, "%s: done %d broke %d nan %d vz %.2f why '%s'", tag, r.done, r.broke, r.nan, r.vz, r.why);
        CHECK_MSG(r.maxFlips1s <= 3.0, "%s: chatter %.0f/s", tag, r.maxFlips1s);
        if (wi == 0) fuel1x = r.fuel0 - r.fuel1;
        else CHECK_MSG(fabs((r.fuel0 - r.fuel1) - fuel1x) < 0.2 * fuel1x + 20.0, "%s: fuel used %.0f vs %.0f at 1x", tag, r.fuel0 - r.fuel1, fuel1x);
        {
            int ok;
            ascent_case(1, 0, 1.0, wi, &r, &o, &ok);
            snprintf(tag, sizeof tag, "ascent warp %dx", wi + 1);
            print_run(tag, &r);
            if (ok) printf("    pe %.0f ap %.0f e %.4f\n", o.rp - g_bodies[BODY_EARTH].radius, o.ra - g_bodies[BODY_EARTH].radius, o.e);
            CHECK_MSG(r.done && ok && o.e < 1.0 && o.rp > transfer_safe_radius(BODY_EARTH) && r.nan == 0 && r.broke == 0, "%s: done %d why '%s' broke %d nan %d", tag, r.done, r.why, r.broke, r.nan);
            if (wi == 0) fuelAsc1x = r.fuel0 - r.fuel1;
            else CHECK_MSG(fabs((r.fuel0 - r.fuel1) - fuelAsc1x) < 0.2 * fuelAsc1x, "%s: fuel used %.0f vs %.0f at 1x", tag, r.fuel0 - r.fuel1, fuelAsc1x);
        }
    }
}

// A node burn after a long coast: the run may use rails warp while it waits, but must be down to physics warp
// before the engine lights, and light it at the node time (not late).
TEST(auap_warp_node_burn_drops_rails_before_burn) {
    static World w;
    static Autopilot ap;
    Run r;
    Vec2d dv = { 90.0, 0.0 };
    double tNode;
    int ci, i;
    ci = nav_test_orbit(&w, BODY_EARTH, 200000.0, 0.3);
    w.crafts[ci].sas = 1;
    tNode = w.time + 3000.0;
    memset(&r, 0, sizeof r);
    r.started = ap_start_node(&ap, &w, tNode, dv);
    CHECK_MSG(r.started, "node run refused: %s", ap.why);
    if (r.started) fly(&w, &ap, 400000, 0, &r);
    (void)i;
    print_run("node burn after 3000 s", &r);
    printf("    highest warp index %d (rails above %d), at burn %d, burn lit %.1f s after the node time\n", r.maxWarpAny, WORLD_PHYS_WARP_MAX, r.maxWarpBurn, r.burnT0 - tNode);
    CHECK_MSG(r.done && r.nan == 0, "ended done %d failed %d why '%s'", r.done, r.failed, r.why);
    CHECK_MSG(r.maxWarpBurn <= WORLD_PHYS_WARP_MAX, "engine ran at warp index %d", r.maxWarpBurn);
    CHECK_MSG(r.maxWarpAny > WORLD_PHYS_WARP_MAX, "never used rails warp on a 3000 s wait (index %d): test is not exercising the drop", r.maxWarpAny);
    CHECK_MSG(r.burnT0 > 0.0 && fabs(r.burnT0 - tNode) < 0.6 * 90.0 / 1.0 + 30.0, "burn lit at %.1f s from node time", r.burnT0 - tNode);
}

// ---- (6) determinism: the same run twice (with an unrelated autopilot run between) is bit-identical

static void land_once(Run *r) {
    static World w;
    static Autopilot ap;
    Craft bp;
    Dsg d = { P_ENG_LUMEN, P_TANK_2x4, 1 };
    double a = flat_angle(BODY_MOON);
    int ci;
    lander(&bp, &d);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, a, 3000.0, 1, -40.0, 12.0);
    world_step(&w, TF_DT);
    w.nevents = 0;
    w.crafts[ci].sas = 1;
    memset(r, 0, sizeof *r);
    r->started = ap_start_land(&ap, &w);
    if (r->started) fly(&w, &ap, 200000, 0, r);
}

TEST(auap_determinism_bit_identical) {
    Run a, b, x, y, other;
    Orbit oa, ob;
    int okA, okB;
    land_once(&a);
    ascent_case(2, 0, 1.0, 0, &other, &oa, &okA);   // an unrelated run in between
    land_once(&b);
    print_run("land run 1", &a);
    print_run("land run 2", &b);
    CHECK_MSG(a.started && a.done, "landing did not finish: '%s'", a.why);
    CHECK_MSG(a.hash == b.hash && a.frames == b.frames && a.fuel1 == b.fuel1 && a.vz == b.vz && a.vh == b.vh, "landing differs: hash %016llx vs %016llx, frames %d vs %d, fuel %.6f vs %.6f", a.hash, b.hash, a.frames, b.frames, a.fuel1, b.fuel1);
    ascent_case(1, 0, 1.0, 0, &x, &oa, &okA);
    land_once(&a);
    ascent_case(1, 0, 1.0, 0, &y, &ob, &okB);
    print_run("ascent run 1", &x);
    print_run("ascent run 2", &y);
    CHECK(x.done && y.done);
    CHECK_MSG(x.hash == y.hash && x.frames == y.frames && x.fuel1 == y.fuel1, "ascent differs: hash %016llx vs %016llx, frames %d vs %d", x.hash, y.hash, x.frames, y.frames);
    CHECK_MSG(okA && okB && memcmp(&oa, &ob, sizeof oa) == 0, "final orbits differ bit for bit");
}
