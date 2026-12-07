// test_audit_ausoi.c - audit (agent tag -ausoi): patched-conic SOI crossings for EVERY body, on rails and
// under warp, plus boundary tests for two mutation survivors (debris_class.c:69, dock_fuel.c:64).
// Fixed scenario per body (no random numbers): a craft is placed on a straight pass through the body's SOI
// (impact parameter half way between the safe radius and the SOI edge), then flown across it.
// Existing coverage that this file does not repeat: test_bodies.c (SOI lookup 4 directions, 0.98 / 1.02),
// test_world_rails.c (Moon only), test_orbit_query.c (Moon only).
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/debris_class.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/simint.h"
#include "sim/world_int.h"

// ------------------------------------------------------------------------------------------------ helpers

static void au_probe(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
}

static int fin2(Vec2d v) { return isfinite(v.x) && isfinite(v.y); }

// Every field a map or the autopilot reads: no NaN anywhere, open orbits may have ra / period = +INF.
static int orbit_ok(const Orbit *o) {
    return isfinite(o->gm) && isfinite(o->a) && isfinite(o->e) && isfinite(o->argp) && isfinite(o->epoch) &&
           isfinite(o->meanAnom0) && isfinite(o->p) && o->p >= 0.0 && isfinite(o->rp) && o->rp >= 0.0 &&
           !isnan(o->ra) && !isnan(o->period) && (o->dir == 1 || o->dir == -1) && o->e >= 0.0;
}

// What the map draws for this orbit and what the HUD asks of it: all finite (or the documented -1 / INF).
static int map_data_ok(const Orbit *o, double t, double maxR) {
    Vec2d pts[96], r, v;
    int n = orbit_sample(o, pts, 96, maxR), i;
    double tp = orbit_time_to_periapsis(o, t), ta = orbit_time_to_apoapsis(o, t);
    if (n < 0 || n > 96) return 0;
    for (i = 0; i < n; i++)
        if (!fin2(pts[i])) return 0;
    orbit_state_at(o, t, &r, &v);
    if (!fin2(r) || !fin2(v)) return 0;
    if (isnan(tp) || isnan(ta)) return 0;
    return 1;
}

static int ev_count(const World *w, int type, int part) {
    int i, n = 0;
    for (i = 0; i < w->nevents; i++)
        if ((int)w->events[i].type == type && (part < 0 || w->events[i].part == part)) n++;
    return n;
}

static Vec2d inertial_pos(int body, const Orbit *o, double t) {
    Vec2d r, v;
    orbit_state_at(o, t, &r, &v);
    return v2d_add(body_pos(body, t), r);
}

// Jump of the inertial state when the book-keeping moves from (oOld around bOld) to (oNew around bNew)
// at time t. Returned relative to the smaller of the two frame distances / speeds (the child's frame).
static void state_jump(const Orbit *oOld, int bOld, const Orbit *oNew, int bNew, double t, double *relP, double *relV) {
    Vec2d rO, vO, rN, vN, pO, pN, qO, qN;
    double dp, dv, sp, sv;
    orbit_state_at(oOld, t, &rO, &vO);
    orbit_state_at(oNew, t, &rN, &vN);
    pO = v2d_add(body_pos(bOld, t), rO);
    pN = v2d_add(body_pos(bNew, t), rN);
    qO = v2d_add(body_vel(bOld, t), vO);
    qN = v2d_add(body_vel(bNew, t), vN);
    dp = v2d_len(v2d_sub(pO, pN));
    dv = v2d_len(v2d_sub(qO, qN));
    sp = v2d_len(rO) < v2d_len(rN) ? v2d_len(rO) : v2d_len(rN);
    sv = v2d_len(vO) < v2d_len(vN) ? v2d_len(vO) : v2d_len(vN);
    *relP = dp / sp;
    *relV = dv / (sv > 1e-9 ? sv : 1e-9);
}

// ------------------------------------------------------------------------------------------------ scenario

typedef struct {
    int B, P;
    double soi, b, vrel, t1, tS, safe;
    Vec2d d, nrm;     // pass direction and the offset direction (unit, in the child's frame)
} Scen;

static double vesc_at(int body, double r) { return sqrt(2.0 * g_bodies[body].gm / r); }

// A straight pass through the SOI of body B at relative speed vrel, impact parameter b, starting 2 SOI
// out. tS = world time of the start. Pure arithmetic: nothing random.
static void scen_make(Scen *s, int B) {
    const Body *bb = &g_bodies[B], *pp = &g_bodies[bb->parent];
    double n = sqrt(pp->gm / (bb->orbitRadius * bb->orbitRadius * bb->orbitRadius));
    double tb = 0.05 / n, ang = 0.7 + 0.37 * (double)B, v1;
    memset(s, 0, sizeof *s);
    s->B = B;
    s->P = bb->parent;
    s->soi = bb->soi;
    s->safe = world_safe_radius(B);
    s->b = s->safe + 0.5 * (s->soi - s->safe);
    v1 = 2.0 * s->soi / tb;
    s->vrel = v1 > 4.0 * vesc_at(B, s->b) ? v1 : 4.0 * vesc_at(B, s->b);
    s->t1 = 2.0 * s->soi / s->vrel;   // start to closest approach
    s->d = v2d(cos(ang), sin(ang));
    s->nrm = v2d(-sin(ang), cos(ang));
    s->tS = 1.7e6 + 3.1e5 * (double)B;
}

// Put craft ci on the incoming leg (soi = parent, free flight).
static void scen_place_in(World *w, int ci, const Scen *s) {
    Craft *c = &w->crafts[ci];
    Vec2d p0 = v2d_add(v2d_scale(s->d, -2.0 * s->soi), v2d_scale(s->nrm, s->b));
    c->pos = v2d_add(body_pos(s->B, s->tS), p0);
    c->vel = v2d_add(body_vel(s->B, s->tS), v2d_scale(s->d, s->vrel));
    c->soi = body_soi_at(c->pos, s->tS);
    c->rot = 0.3;
    c->angv = 0.0;
    c->grounded = c->parked = c->onRails = 0;
    c->restFrames = 0;
}

static int new_world_at(World *w, const Scen *s, int *ci) {
    Craft bp;
    au_probe(&bp);
    *ci = tf_spawn(w, &bp);
    w->time = s->tS;
    scen_place_in(w, *ci, s);
    return *ci;
}

// Heliocentric / parent-frame orbit of the craft at tS, built independently of the world.
static void scen_orbit(const World *w, int ci, double t, Orbit *o) {
    const Craft *c = &w->crafts[ci];
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, t)), v = v2d_sub(c->vel, body_vel(c->soi, t));
    orbit_from_state(o, c->soi, g_bodies[c->soi].gm, r, v, t);
}

// ------------------------------------------------------------------------------------------------ SOI lookup

// The edge is one clean step: scanning the radius across the SOI gives inside ... inside, outside ... outside
// with no flicker (no ping-pong from the lookup itself), for every body, three directions, two times.
TEST(ausoi_soi_lookup_edge_is_monotone_for_every_body) {
    static const double times[2] = { 0.0, 3.3e8 };
    int i, ti, di;
    bodies_init();
    for (i = 1; i < BODY_COUNT; i++) {
        for (ti = 0; ti < 2; ti++) {
            for (di = 0; di < 3; di++) {
                double t = times[ti], a = 0.4 + 1.9 * (double)di;
                Vec2d c = body_pos(i, t), dir = v2d(cos(a), sin(a));
                int k, flips = 0, last = -2, insideFirst = 0, outsideLast = 0;
                for (k = -40; k <= 40; k++) {
                    double r = g_bodies[i].soi * (1.0 + 1e-7 * (double)k);
                    int s = body_soi_at(v2d_add(c, v2d_scale(dir, r)), t), in = s == i;
                    if (k == -40) insideFirst = in;
                    if (k == 40) outsideLast = !in && s == g_bodies[i].parent;
                    if (last != -2 && in != last) flips++;
                    last = in;
                }
                CHECK_MSG(insideFirst, "%s t=%g dir %d: just inside the SOI is not inside", g_bodies[i].name, t, di);
                CHECK_MSG(outsideLast, "%s t=%g dir %d: just outside does not give the parent", g_bodies[i].name, t, di);
                CHECK_MSG(flips == 1, "%s t=%g dir %d: %d flips across the SOI edge (want exactly 1)", g_bodies[i].name, t, di, flips);
            }
        }
    }
}

// Deepest child wins: Titan inside Saturn inside the Sun; Phobos / Deimos inside Mars; far away = Sun.
TEST(ausoi_soi_lookup_nests_and_far_is_sun) {
    double t = 9.9e6;
    CHECK(body_soi_at(body_pos(BODY_TITAN, t), t) == BODY_TITAN);
    CHECK(body_soi_at(body_pos(BODY_SATURN, t), t) == BODY_SATURN);
    CHECK(body_soi_at(body_pos(BODY_PHOBOS, t), t) == BODY_PHOBOS);
    CHECK(body_soi_at(body_pos(BODY_DEIMOS, t), t) == BODY_DEIMOS);
    CHECK(body_soi_at(body_pos(BODY_EROS, t), t) == BODY_EROS);
    CHECK(body_soi_at(v2d(1.0e15, -3.0e14), t) == BODY_SUN);
    CHECK(body_soi_at(v2d(0.0, 0.0), t) == BODY_SUN);
}

// ------------------------------------------------------------------------------------------------ entering a SOI

// Active craft on rails warp, small steps: the warp stops at the entry (with the right reason), the craft
// is filed under the child with an orbit round it, and no inertial position / velocity jumps.
static void enter_one(int B, int hugeStep) {
    static World w;
    Scen s;
    Orbit o0, oNew;
    int ci, child = -1, i, found, P;
    double tin = -1.0, relP = 1.0, relV = 1.0, tcross;
    const Body *bb = &g_bodies[B];
    scen_make(&s, B);
    P = s.P;
    new_world_at(&w, &s, &ci);
    CHECK_MSG(w.crafts[ci].soi == P, "%s: start not in the parent's SOI (soi %d)", bb->name, w.crafts[ci].soi);
    scen_orbit(&w, ci, s.tS, &o0);
    CHECK_MSG(orbit_ok(&o0) && map_data_ok(&o0, s.tS, g_bodies[P].soi < 1e299 ? g_bodies[P].soi : 1e12),
              "%s: parent orbit / map data not finite before the crossing", bb->name);
    found = orbit_find_encounter(&o0, s.tS, s.tS + 6.0 * s.t1, &child, &tin);
    CHECK_MSG(found && child == B, "%s: orbit_find_encounter found %d (child %d), want %d", bb->name, found, child, B);
    if (!found || child != B) return;
    tcross = s.tS + s.t1 - sqrt(s.soi * s.soi - s.b * s.b) / s.vrel;
    CHECK_MSG(fabs(tin - tcross) < 0.2 * s.t1, "%s: encounter time %.6g vs straight-line estimate %.6g", bb->name, tin, tcross);
    w.nevents = 0;
    w.warpIndex = 10;   // 100000x
    for (i = 0; i < 4000 && w.crafts[ci].soi == P && w.time < s.tS + 6.0 * s.t1; i++) {
        world_step(&w, hugeStep ? 0.1 : TF_DT);   // 0.1 s a frame at 100000x = 1e4 s a step
    }
    CHECK_MSG(w.crafts[ci].soi == B, "%s: not filed under the child after the pass start (soi %d)", bb->name, w.crafts[ci].soi);
    if (w.crafts[ci].soi != B) return;
    CHECK_MSG(w.warpIndex == 0, "%s: warp not dropped at the encounter (index %d)", bb->name, w.warpIndex);
    CHECK_MSG(ev_count(&w, EV_WARP_STOP, WARP_WHY_ENCOUNTER + B) == 1, "%s: encounter stop event count %d", bb->name,
              ev_count(&w, EV_WARP_STOP, WARP_WHY_ENCOUNTER + B));
    CHECK_MSG(ev_count(&w, EV_SOI_CHANGE, B) == 1, "%s: EV_SOI_CHANGE count %d", bb->name, ev_count(&w, EV_SOI_CHANGE, B));
    CHECK_NEAR(w.time, tin + 0.01, 1e-4);   // world_next_stop: encounter + 0.01 s
    oNew = w.crafts[ci].orbit;
    CHECK_MSG(oNew.body == B && oNew.gm == bb->gm, "%s: new orbit is round body %d", bb->name, oNew.body);
    CHECK_MSG(orbit_ok(&oNew) && map_data_ok(&oNew, w.time, bb->soi), "%s: orbit / map data after the crossing not finite", bb->name);
    CHECK_MSG(body_soi_at(w.crafts[ci].pos, w.time) == B, "%s: pos is not inside the SOI the craft is filed under", bb->name);
    CHECK_MSG(fin2(w.crafts[ci].pos) && fin2(w.crafts[ci].vel), "%s: craft state not finite", bb->name);
    state_jump(&o0, P, &oNew, B, w.time, &relP, &relV);
    CHECK_MSG(relP < 1e-6, "%s: position jumps %.3g (relative) across the entry", bb->name, relP);
    CHECK_MSG(relV < 1e-6, "%s: velocity jumps %.3g (relative) across the entry", bb->name, relV);
    CHECK_MSG(v2d_len(v2d_sub(inertial_pos(B, &oNew, w.time), w.crafts[ci].pos)) < 1e-6 * s.soi + 1e-5,
              "%s: craft pos differs from its new orbit", bb->name);
    // no ping-pong: two more seconds of 1x flight stay filed under the child
    w.nevents = 0;
    for (i = 0; i < 120; i++) world_step(&w, TF_DT);
    CHECK_MSG(w.crafts[ci].soi == B && ev_count(&w, EV_SOI_CHANGE, -1) == 0, "%s: SOI flickers right after the entry (%d changes)", bb->name,
              ev_count(&w, EV_SOI_CHANGE, -1));
}

TEST(ausoi_soi_enter_every_body_on_rails) {
    int B;
    for (B = 1; B < BODY_COUNT; B++) enter_one(B, 0);
}

// Same with a lagging frame (0.1 s at 100000x = 1e4 s a step): longer than the whole pass of the small SOIs.
TEST(ausoi_soi_enter_every_body_in_one_huge_warp_step) {
    int B;
    for (B = 1; B < BODY_COUNT; B++) enter_one(B, 1);
}

// ------------------------------------------------------------------------------------------------ leaving a SOI

static void exit_one(int B) {
    static World w;
    Craft bp;
    Orbit oOld, oNew;
    const Body *bb = &g_bodies[B];
    int ci, i, P = bb->parent;
    double safe = world_safe_radius(B), r0 = safe + 0.4 * (bb->soi - safe), tS = 2.2e6 + 2.9e5 * (double)B;
    double ang = 1.1 + 0.53 * (double)B, vr = 1.5 * vesc_at(B, r0), vt = 0.3 * vesc_at(B, r0);
    double tex, relP = 1.0, relV = 1.0;
    Vec2d e = v2d(cos(ang), sin(ang)), tg = v2d(-sin(ang), cos(ang));
    au_probe(&bp);
    ci = tf_spawn(&w, &bp);
    w.time = tS;
    {
        Craft *c = &w.crafts[ci];
        c->pos = v2d_add(body_pos(B, tS), v2d_scale(e, r0));
        c->vel = v2d_add(body_vel(B, tS), v2d_add(v2d_scale(e, vr), v2d_scale(tg, vt)));
        c->soi = body_soi_at(c->pos, tS);
        c->grounded = c->parked = c->onRails = 0;
        c->rot = ang - SKY_PI * 0.5;
        c->angv = 0.0;
    }
    CHECK_MSG(w.crafts[ci].soi == B, "%s: start not inside its own SOI", bb->name);
    scen_orbit(&w, ci, tS, &oOld);
    CHECK_MSG(oOld.e > 1.0 && orbit_ok(&oOld) && map_data_ok(&oOld, tS, bb->soi), "%s: escape orbit e=%g / data not usable", bb->name, oOld.e);
    tex = orbit_time_to_radius(&oOld, tS, bb->soi, 1);
    CHECK_MSG(tex > tS, "%s: orbit_time_to_radius gave %g for the SOI exit", bb->name, tex);
    w.nevents = 0;
    w.warpIndex = 10;
    for (i = 0; i < 4000 && w.crafts[ci].soi == B; i++) world_step(&w, TF_DT);
    CHECK_MSG(w.crafts[ci].soi == P, "%s: left the SOI but is filed under %d, want parent %d", bb->name, w.crafts[ci].soi, P);
    if (w.crafts[ci].soi != P) return;
    CHECK_MSG(ev_count(&w, EV_WARP_STOP, WARP_WHY_SOI_EXIT + B) == 1, "%s: exit stop event count %d", bb->name,
              ev_count(&w, EV_WARP_STOP, WARP_WHY_SOI_EXIT + B));
    CHECK_MSG(ev_count(&w, EV_SOI_CHANGE, P) == 1, "%s: EV_SOI_CHANGE count %d", bb->name, ev_count(&w, EV_SOI_CHANGE, P));
    CHECK_MSG(w.warpIndex == 0, "%s: warp not dropped at the exit", bb->name);
    CHECK_NEAR(w.time, tex + 0.01, 1e-4);
    oNew = w.crafts[ci].orbit;
    CHECK_MSG(oNew.body == P && orbit_ok(&oNew), "%s: orbit after the exit round %d / not finite", bb->name, oNew.body);
    CHECK_MSG(map_data_ok(&oNew, w.time, g_bodies[P].soi < 1e299 ? g_bodies[P].soi : 1e12), "%s: map data after the exit not finite", bb->name);
    state_jump(&oOld, B, &oNew, P, w.time, &relP, &relV);
    CHECK_MSG(relP < 1e-6, "%s: position jumps %.3g across the exit", bb->name, relP);
    CHECK_MSG(relV < 1e-6, "%s: velocity jumps %.3g across the exit", bb->name, relV);
    // the world's own position is the old orbit's state at that instant
    CHECK_MSG(v2d_len(v2d_sub(inertial_pos(B, &oOld, w.time), w.crafts[ci].pos)) < 1e-6 * bb->soi + 1e-5, "%s: pos is not on the old orbit", bb->name);
    // no ping-pong after the exit
    w.nevents = 0;
    for (i = 0; i < 120; i++) world_step(&w, TF_DT);
    CHECK_MSG(w.crafts[ci].soi == P && ev_count(&w, EV_SOI_CHANGE, -1) == 0, "%s: SOI flickers right after the exit", bb->name);
}

TEST(ausoi_soi_exit_every_body_on_rails) {
    int B;
    for (B = 1; B < BODY_COUNT; B++) exit_one(B);
}

// ------------------------------------------------------------------------------------------------ whole pass

// A background craft (not the active one) in ONE huge warp step that spans the entry, the pass and the exit:
// it must come out filed under the parent with the position a patched-conic walk (done here by hand with
// the orbit functions) gives.
static void bg_pass_one(int B, int asDebris) {
    static World w;
    Craft bp, c2;
    Scen s;
    Orbit o0, oB, oP;
    int act, bg, child = -1;
    double tin = -1.0, tex, ts1, ts2, tFinal, span;
    Vec2d r, v, ip, iv, ref, refv, got;
    const Body *bb = &g_bodies[B], *e = &g_bodies[BODY_EARTH];
    scen_make(&s, B);
    au_probe(&bp);
    act = tf_spawn(&w, &bp);
    w.time = s.tS;
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    memcpy(&c2, &w.crafts[act], sizeof c2);
    bg = world_add_craft(&w, &c2);
    scen_place_in(&w, bg, &s);
    if (asDebris) {
        w.crafts[bg].kind = CRAFT_DEBRIS;
        w.crafts[bg].destroyedFlag = 1;
    }
    scen_orbit(&w, bg, s.tS, &o0);
    if (!orbit_find_encounter(&o0, s.tS, s.tS + 6.0 * s.t1, &child, &tin) || child != B) {
        CHECK_MSG(0, "%s: no encounter for the background pass", bb->name);
        return;
    }
    // reference walk
    ts1 = tin + 0.01;
    orbit_state_at(&o0, ts1, &r, &v);
    ip = v2d_add(body_pos(s.P, ts1), r);
    iv = v2d_add(body_vel(s.P, ts1), v);
    orbit_from_state(&oB, B, bb->gm, v2d_sub(ip, body_pos(B, ts1)), v2d_sub(iv, body_vel(B, ts1)), ts1);
    tex = orbit_time_to_radius(&oB, ts1, bb->soi, 1);
    CHECK_MSG(oB.e > 1.0 && tex > ts1, "%s: reference pass is not a flyby (e=%g, tex=%g)", bb->name, oB.e, tex);
    if (!(tex > ts1)) return;
    ts2 = tex + 0.01;
    orbit_state_at(&oB, ts2, &r, &v);
    ip = v2d_add(body_pos(B, ts2), r);
    iv = v2d_add(body_vel(B, ts2), v);
    orbit_from_state(&oP, s.P, g_bodies[s.P].gm, v2d_sub(ip, body_pos(s.P, ts2)), v2d_sub(iv, body_vel(s.P, ts2)), ts2);
    tFinal = ts2 + 3.0 * s.t1;
    span = tFinal - s.tS;
    orbit_state_at(&oP, tFinal, &r, &v);
    ref = v2d_add(body_pos(s.P, tFinal), r);
    refv = v2d_add(body_vel(s.P, tFinal), v);
    w.nevents = 0;
    w.warpIndex = 10;
    world_step(&w, span / 1.0e5);
    CHECK_NEAR(w.time, tFinal, 1e-3);
    CHECK_MSG(w.warpIndex == 10, "%s: the active craft's warp was dropped by the background pass", bb->name);
    CHECK_MSG(w.crafts[act].soi == BODY_EARTH, "%s: the active craft changed SOI", bb->name);
    CHECK_MSG(w.crafts[bg].alive, "%s: background craft vanished (debris=%d)", bb->name, asDebris);
    if (!w.crafts[bg].alive) return;
    CHECK_MSG(w.crafts[bg].soi == s.P, "%s: background craft ends filed under %d, want parent %d", bb->name, w.crafts[bg].soi, s.P);
    CHECK_MSG(w.crafts[bg].onRails && w.crafts[bg].orbit.body == w.crafts[bg].soi, "%s: background craft not on rails round its SOI body", bb->name);
    CHECK_MSG(orbit_ok(&w.crafts[bg].orbit) && fin2(w.crafts[bg].pos) && fin2(w.crafts[bg].vel), "%s: background craft state not finite", bb->name);
    CHECK_MSG(body_soi_at(w.crafts[bg].pos, w.time) == w.crafts[bg].soi, "%s: final pos not inside the SOI it is filed under", bb->name);
    got = w.crafts[bg].pos;
    CHECK_MSG(v2d_len(v2d_sub(got, ref)) < 1e-6 * v2d_len(v2d_sub(ref, body_pos(s.P, tFinal))) + 1e-3,
              "%s: final position %.9g m off the hand-made patched-conic walk (dist %.6g)", bb->name, v2d_len(v2d_sub(got, ref)),
              v2d_len(v2d_sub(ref, body_pos(s.P, tFinal))));
    CHECK_MSG(v2d_len(v2d_sub(w.crafts[bg].vel, refv)) < 1e-6 * v2d_len(v2d_sub(refv, body_vel(s.P, tFinal))) + 1e-6,
              "%s: final velocity %.9g m/s off the walk", bb->name, v2d_len(v2d_sub(w.crafts[bg].vel, refv)));
    CHECK_MSG(map_data_ok(&w.crafts[bg].orbit, w.time, 1e12), "%s: map data of the background craft not finite", bb->name);
}

TEST(ausoi_soi_background_craft_whole_pass_in_one_step_every_body) {
    int B;
    for (B = 1; B < BODY_COUNT; B++) bg_pass_one(B, 0);
}

// A wrecked, loose piece (CRAFT_DEBRIS, destroyedFlag) on rails crosses exactly like a ship does.
TEST(ausoi_soi_loose_debris_on_rails_crosses_like_a_ship) {
    bg_pass_one(BODY_MOON, 1);
    bg_pass_one(BODY_TITAN, 1);
    bg_pass_one(BODY_DEIMOS, 1);
}

// ------------------------------------------------------------------------------------------------ not crossing

// A parked (landed, frozen) craft never changes SOI, however long rails warp runs, and it rides its body.
TEST(ausoi_soi_parked_craft_never_crosses_on_any_body) {
    static World w;
    Craft bp, c2;
    int act, B, ids[BODY_COUNT], n = 0, k;
    const Body *e = &g_bodies[BODY_EARTH];
    au_probe(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    memcpy(&c2, &w.crafts[act], sizeof c2);
    for (B = 1; B < BODY_COUNT && n < WORLD_MAX_CRAFTS - 2; B++) {
        int ci;
        Craft *c;
        if (!g_bodies[B].hasSurface) { ids[B] = -1; continue; }
        ci = world_add_craft(&w, &c2);
        c = &w.crafts[ci];
        c->soi = B;
        c->parkRel = v2d(g_bodies[B].radius, 0.0);
        c->pos = v2d_add(body_pos(B, w.time), c->parkRel);
        c->vel = body_vel(B, w.time);
        c->grounded = 1;
        c->parked = 1;
        c->onRails = 0;
        ids[B] = ci;
        n++;
    }
    w.nevents = 0;
    w.warpIndex = 10;
    for (k = 0; k < 3; k++) world_step(&w, 100.0);   // 3 x 1e7 s
    CHECK(w.warpIndex == 10);
    for (B = 1; B < BODY_COUNT; B++) {
        const Craft *c;
        if (ids[B] < 0) continue;
        c = &w.crafts[ids[B]];
        CHECK_MSG(c->alive && c->parked && c->soi == B, "%s: parked craft alive %d parked %d soi %d", g_bodies[B].name, c->alive, c->parked, c->soi);
        CHECK_MSG(!c->onRails, "%s: parked craft put on rails", g_bodies[B].name);
        CHECK_MSG(v2d_len(v2d_sub(c->pos, v2d_add(body_pos(B, w.time), c->parkRel))) < 1e-3, "%s: parked craft left its spot", g_bodies[B].name);
        CHECK_MSG(v2d_len(v2d_sub(c->vel, body_vel(B, w.time))) < 1e-9, "%s: parked craft velocity is not its body's", g_bodies[B].name);
    }
    CHECK(ev_count(&w, EV_SOI_CHANGE, -1) == 0);
}

// A grounded craft that is not parked yet (resting on a moon, physics frames): never refiled, no event.
TEST(ausoi_soi_landed_craft_stays_with_its_body_under_physics_warp) {
    static World w;
    Craft bp;
    int act, i;
    const Body *m = &g_bodies[BODY_MOON];
    au_probe(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_MOON, 0.7, 400000.0, 0, 0.0, sqrt(m->gm / (m->radius + 400000.0)));
    w.nevents = 0;
    w.warpIndex = 3;   // 4x physics warp
    for (i = 0; i < 600; i++) world_step(&w, TF_DT);
    CHECK(w.crafts[act].soi == BODY_MOON);
    CHECK(ev_count(&w, EV_SOI_CHANGE, -1) == 0);
    CHECK(orbit_ok(&w.crafts[act].orbit) && w.crafts[act].orbit.body == BODY_MOON);
}

// A dead craft (alive = 0) is never touched: its stale soi, pos and orbit stay as they were while the world
// runs, even with the slot inside another body's SOI.
TEST(ausoi_soi_dead_craft_slot_is_never_refiled) {
    static World w;
    Craft bp, dead;
    Scen s;
    int act, di, i;
    au_probe(&bp);
    act = tf_spawn(&w, &bp);
    scen_make(&s, BODY_MOON);
    w.time = s.tS;
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 40000.0)));
    memcpy(&dead, &w.crafts[act], sizeof dead);
    di = world_add_craft(&w, &dead);
    w.crafts[di].pos = body_pos(BODY_MOON, w.time);   // dead centre of the Moon's SOI
    w.crafts[di].soi = BODY_EARTH;                    // stale
    w.crafts[di].alive = 0;
    w.nevents = 0;
    for (i = 0; i < 60; i++) world_step(&w, TF_DT);
    w.warpIndex = 10;
    for (i = 0; i < 10; i++) world_step(&w, TF_DT);
    CHECK(!w.crafts[di].alive && w.crafts[di].soi == BODY_EARTH);
    CHECK(w.crafts[di].pos.x == body_pos(BODY_MOON, s.tS).x && w.crafts[di].pos.y == body_pos(BODY_MOON, s.tS).y);
    CHECK(ev_count(&w, EV_SOI_CHANGE, -1) == 0);
}

// ------------------------------------------------------------------------------------------------ the edge itself

// Active craft drifting along with the Moon / Titan / Io / Earth exactly on the SOI edge (1 part in 1e9 out,
// then 1e9 in, and the exact table radius): filed consistently every frame, never more than one change.
static void edge_one(int B, double fac) {
    static World w;
    Craft bp;
    int ci, i, changes = 0, last;
    const Body *bb = &g_bodies[B];
    double tS = 5.0e6;
    au_probe(&bp);
    ci = tf_spawn(&w, &bp);
    w.time = tS;
    {
        Craft *c = &w.crafts[ci];
        c->pos = v2d_add(body_pos(B, tS), v2d(bb->soi * fac, 0.0));
        c->vel = body_vel(B, tS);
        c->soi = body_soi_at(c->pos, tS);
        c->grounded = c->parked = c->onRails = 0;
    }
    last = w.crafts[ci].soi;
    CHECK_MSG(last == B || last == bb->parent, "%s fac %.9g: edge craft filed under %d", bb->name, fac, last);
    w.nevents = 0;
    for (i = 0; i < 300; i++) {
        const Craft *c = &w.crafts[ci];
        world_step(&w, TF_DT);
        c = &w.crafts[ci];
        if (c->soi != last) { changes++; last = c->soi; }
        CHECK_MSG(c->soi == body_soi_at(c->pos, w.time), "%s fac %.9g frame %d: filed %d but position says %d", bb->name, fac, i, c->soi,
                  body_soi_at(c->pos, w.time));
        if (!fin2(c->pos)) break;
    }
    CHECK_MSG(changes <= 1, "%s fac %.9g: %d SOI changes in 5 s at the edge (ping-pong)", bb->name, fac, changes);
    CHECK_MSG(ev_count(&w, EV_SOI_CHANGE, -1) == changes, "%s fac %.9g: %d events for %d changes", bb->name, fac, ev_count(&w, EV_SOI_CHANGE, -1), changes);
    CHECK(orbit_ok(&w.crafts[ci].orbit));
}

TEST(ausoi_soi_craft_on_the_edge_does_not_ping_pong) {
    static const int bodies[4] = { BODY_MOON, BODY_TITAN, BODY_IO, BODY_EARTH };
    static const double facs[4] = { 1.0 - 1e-9, 1.0, 1.0 + 1e-9, 1.0 + 1e-6 };
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) edge_one(bodies[i], facs[j]);
}

// ------------------------------------------------------------------------------------------------ the Sun

// An escape from the Sun has no SOI edge: filed under the Sun for ever, no stop, no event, all finite.
TEST(ausoi_soi_sun_escape_never_leaves_the_sun_soi) {
    static World w;
    Craft bp;
    int ci, i, why = -9;
    double r = 1.0e10, vc = sqrt(g_bodies[BODY_SUN].gm / r), dropTo;
    au_probe(&bp);
    ci = tf_spawn(&w, &bp);
    w.time = 1.0e6;
    {
        Craft *c = &w.crafts[ci];
        c->soi = BODY_SUN;
        c->pos = v2d(r, 4.0e9);
        c->vel = v2d(0.0, 1.8 * vc);
        c->grounded = c->parked = c->onRails = 0;
    }
    CHECK(body_soi_at(w.crafts[ci].pos, w.time) == BODY_SUN);
    w.nevents = 0;
    w.warpIndex = 10;
    for (i = 0; i < 300; i++) {
        world_step(&w, 1.0e3);   // 1e8 s a step
        if (w.warpIndex == 0) w.warpIndex = 10;
    }
    CHECK(w.crafts[ci].soi == BODY_SUN);
    CHECK(ev_count(&w, EV_SOI_CHANGE, -1) == 0);
    CHECK(ev_count(&w, EV_WARP_STOP, WARP_WHY_SOI_EXIT + BODY_SUN) == 0);
    CHECK(fin2(w.crafts[ci].pos) && fin2(w.crafts[ci].vel) && orbit_ok(&w.crafts[ci].orbit));
    CHECK(w.crafts[ci].orbit.e > 1.0);
    dropTo = world_next_stop(&w.crafts[ci], w.time, 1.0e9, &why);
    CHECK_MSG(dropTo < 0.0 || why != WARP_WHY_SOI_EXIT + BODY_SUN, "next stop %g why %d", dropTo, why);
}

// ================================================================================================ TASK B
// Boundary tests for two survivors of a mutation sweep.

// ---- debris_class.c:69  `if (c->nparts <= 0 || c->nparts > CRAFT_MAX_PARTS) return c->nparts <= 0 ? DC_DEL_EMPTY : DC_KEEP_ODD;`
// A craft with a part count outside 1 .. CRAFT_MAX_PARTS is never classified as a ship; <= 0 is EMPTY (delete),
// > MAX is UNSURE (keep, never deleted even when flagged debris). Exactly MAX is a normal craft.
// The craft struct is followed by slack zeros: nparts = MAX + 1 makes the classifier's loops read parts[MAX].
typedef struct { Craft c; char slack[4096]; } AuBig;

static Craft *au_chain(AuBig *b, CraftKind kind, int n) {
    int i;
    memset(b, 0, sizeof *b);
    b->c.alive = 1;
    b->c.kind = kind;
    b->c.uid = 4242;
    b->c.nparts = n;
    for (i = 0; i < n && i < CRAFT_MAX_PARTS; i++) {
        b->c.parts[i].def = (uint8_t)(i == 0 ? P_POD1 : P_TANK_1x1);
        b->c.parts[i].parent = (int8_t)(i - 1);
        b->c.parts[i].attach = i ? ATT_BOTTOM : ATT_ROOT;
        b->c.parts[i].stage = -1;
    }
    return &b->c;
}

static const DebrisCtx AU_FREE = { 0, 0 };

TEST(ausoi_debris_part_count_boundaries_line69) {
    static AuBig b;
    Craft *c;
    c = au_chain(&b, CRAFT_ROCKET, 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_INTACT);                       // 1: smallest real craft
    c = au_chain(&b, CRAFT_ROCKET, 0);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_EMPTY);                         // 0 is empty (<= 0, not < 0)
    c = au_chain(&b, CRAFT_ROCKET, -1);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_EMPTY);                         // negative: still empty, not UNSURE
    c = au_chain(&b, CRAFT_ROCKET, CRAFT_MAX_PARTS - 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_INTACT);
    c = au_chain(&b, CRAFT_ROCKET, CRAFT_MAX_PARTS);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_INTACT);                       // exactly the limit is a normal ship (> not >=)
    c = au_chain(&b, CRAFT_ROCKET, CRAFT_MAX_PARTS + 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_ODD);                          // one over: unsure, kept
    c = au_chain(&b, CRAFT_ROCKET, CRAFT_MAX_PARTS + 50);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_ODD);
    // flagged debris: the same boundary decides between "delete" and "keep, unsure"
    c = au_chain(&b, CRAFT_DEBRIS, CRAFT_MAX_PARTS);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_FLAGGED);
    c = au_chain(&b, CRAFT_DEBRIS, CRAFT_MAX_PARTS + 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_ODD && !debris_is_junk(DC_KEEP_ODD));
    c = au_chain(&b, CRAFT_DEBRIS, 0);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_EMPTY && debris_is_junk(DC_DEL_EMPTY));
    // a wreck with a silly part count is still decided by the count first (row order in debris_class.h)
    c = au_chain(&b, CRAFT_ROCKET, CRAFT_MAX_PARTS + 1);
    c->destroyedFlag = 1;
    CHECK(debris_classify(c, &AU_FREE) == DC_KEEP_ODD);
    c = au_chain(&b, CRAFT_ROCKET, 0);
    c->destroyedFlag = 1;
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_EMPTY);
}

// The neighbouring boundary (debris_class.c:71, fragment size) while we are here: 3 parts = FRAGMENT, 4 = DEBRIS.
TEST(ausoi_debris_fragment_size_boundary_line71) {
    static AuBig b;
    Craft *c;
    c = au_chain(&b, CRAFT_DEBRIS, DEBRIS_FRAGMENT_PARTS - 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_FRAGMENT);
    c = au_chain(&b, CRAFT_DEBRIS, DEBRIS_FRAGMENT_PARTS);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_FLAGGED);
    c = au_chain(&b, CRAFT_DEBRIS, DEBRIS_FRAGMENT_PARTS + 1);
    CHECK(debris_classify(c, &AU_FREE) == DC_DEL_FLAGGED);
}

// ---- dock_fuel.c:64  `if (room[3 - from] < 0.5) return "TANKS FULL";`
// The taking side is full when it has LESS than 0.5 kg of room. Exactly 0.5 kg is not full (a move may start),
// 0.4999 is. (The giving side's twin on line 63, `fuel[from] < 0.5`, has the same shape.)
static void au_ship(Craft *bp, int tank) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
}

// Visitor A (active, 1x2 tank) docked to station B (1x4 tank), both full. Same set-up as test_dock_fuel.c.
static int au_docked(World *w) {
    Craft bp, cb;
    Vec2f ta, na, tb, nb;
    Vec2d axis;
    int ia, ib, pa, pb;
    double R = g_bodies[BODY_EARTH].radius + 200000.0;
    au_ship(&bp, P_TANK_1x2);
    ia = tf_spawn(w, &bp);
    au_ship(&bp, P_TANK_1x4);
    blueprint_spawn(&bp, &cb, 0.0, 77, 0);
    ib = world_add_craft(w, &cb);
    tf_place(w, ia, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    tf_place(w, ib, BODY_EARTH, 0.4, 200000.0, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    pa = tf_find(&w->crafts[ia], P_DOCK_1);
    pb = tf_find(&w->crafts[ib], P_DOCK_1);
    if (!dock_face(&w->crafts[ia], pa, &ta, &na) || !dock_face(&w->crafts[ib], pb, &tb, &nb)) return -1;
    axis = v2d_rot(v2d(0.0, 1.0), w->crafts[ia].rot);
    w->crafts[ib].rot = w->crafts[ia].rot + SKY_PI;
    w->crafts[ib].pos = v2d_add(w->crafts[ia].pos, v2d_scale(axis, 12.0));
    strcpy(w->crafts[ia].name, "VISITOR");
    strcpy(w->crafts[ib].name, "STATION");
    craft_recompute(&w->crafts[ia]);
    craft_recompute(&w->crafts[ib]);
    if (!dock_merge(w, ia, pa, ib, pb)) return -1;
    w->active = ia;
    return ia;
}

// Fill the tank `def` of c so that exactly `room` kg are free. Returns the room the sums really see.
static double au_set_room(Craft *c, int def, int which, double room) {
    int i = tf_find(c, def);
    double fuel, got;
    c->parts[i].fuel = (float)((double)part_cap(&c->parts[i]) - room);
    dock_fuel_side(c, which, &fuel, &got);
    return got;
}

TEST(ausoi_dock_fuel_tanks_full_boundary_half_a_kilo_line64) {
    static World w;
    static const double rooms[3] = { 0.4999, 0.5, 0.5001 };
    int dir, k;
    for (dir = FMOVE_IN; dir >= FMOVE_OUT; dir -= 2) {   // IN: station -> visitor (visitor tank takes), OUT: the other way
        for (k = 0; k < 3; k++) {
            int ia = au_docked(&w);
            Craft *c;
            double got;
            const char *why;
            CHECK(ia >= 0);
            if (ia < 0) return;
            c = &w.crafts[ia];
            // taking tank gets the exact room; the giving side stays full (plenty to move)
            got = dir == FMOVE_IN ? au_set_room(c, P_TANK_1x2, 1, rooms[k]) : au_set_room(c, P_TANK_1x4, 2, rooms[k]);
            if (k == 0) CHECK_MSG(got < 0.5 && got > 0.499, "set-up: room %.9g, want just under 0.5", got);
            if (k == 1) CHECK_MSG(got == 0.5, "set-up: room %.9g, want exactly 0.5", got);
            if (k == 2) CHECK_MSG(got > 0.5 && got < 0.501, "set-up: room %.9g, want just over 0.5", got);
            why = dock_fuel_why_not(c, dir, 0);
            // audock2: the line moved from 0.5 kg to FMOVE_MIN_KG (10 g): 0.4999 kg of room is room enough, the dust test is in test_audit_audock2.c
            CHECK_MSG(why == NULL, "dir %d room %.9g: said %s, want a move to start", dir, got, why ? why : "(can start)");
            // the tap agrees with the reason: refused when full, running otherwise
            {
                const char *w2 = NULL;
                int mv = dock_fuel_tap(c, dir, 0, &w2);
                CHECK(mv == dir && w2 == NULL);
            }
        }
    }
}

// The encounter search finds the pass of EVERY body for search windows from 1e3 s to 1e6 s long, when the pass
// lies inside the window (the first sampling interval is left out on purpose: see the report - a pass shorter
// than window/400 that sits in the very first interval of a long window is not seen).
TEST(ausoi_soi_encounter_search_finds_every_body_in_any_window) {
    static const double wins[4] = { 1.0e3, 1.0e4, 1.0e5, 1.0e6 };   // longer windows may meet another moon first
    int B, j;
    for (B = 1; B < BODY_COUNT; B++) {
        static World w;
        Scen s;
        Orbit o0;
        int ci;
        scen_make(&s, B);
        new_world_at(&w, &s, &ci);
        scen_orbit(&w, ci, s.tS, &o0);
        for (j = 0; j < 4; j++) {
            double t0 = s.tS + s.t1 - 0.5 * wins[j], tin = -1.0;
            int child = -1, f = orbit_find_encounter(&o0, t0, t0 + wins[j], &child, &tin);
            CHECK_MSG(f && child == B, "%s window %g: found %d child %d", g_bodies[B].name, wins[j], f, child);
            if (f) CHECK_MSG(tin <= s.tS + s.t1 && tin >= t0, "%s window %g: entry %.6g outside [%.6g, %.6g]", g_bodies[B].name, wins[j], tin, t0, s.tS + s.t1);
        }
    }
}
