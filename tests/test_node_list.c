// test_node_list.c - the autopilot flying a list of planned burns (ap_start_nodes) in the real
// sim: a burn after a moon encounter started from the beginning of the trip (BUG-6), and
// several burns in order (MAP-2).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/autopilot.h"
#include "sim/bodies.h"
#include "sim/maneuver.h"
#include "sim/transfer.h"

int nav_test_orbit(World *w, int body, double alt, double ang);   // test_transfer.c

static World s_w;
static int s_seen;      // bit i: burn i was the one being flown at some time
static int s_far;       // frames the run coasted in another SOI than the burn's

static void orbit_now(const World *w, Orbit *o) {
    const Craft *c = &w->crafts[w->active];
    CHECK(orbit_from_state(o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(w, w->active), tf_rel_vel(w, w->active), w->time) == 0);
}

// Runs to the end; returns 1 when it is done (not failed).
static int fly(World *w, Autopilot *ap, ApControl *k) {
    int frames = 0;
    memset(k, 0, sizeof *k);
    s_seen = s_far = 0;
    while (frames++ < 400000 && !k->done && !k->failed) {
        ap_update(ap, w, TF_DT, k);
        ap_apply(w, k);
        if (ap_running(ap)) {
            s_seen |= 1 << ap->iNode;
            s_far += w->crafts[w->active].soi != ap->nodes[ap->iNode].body;
        }
        world_step(w, TF_DT);
        w->nevents = 0;
    }
    return k->done;
}

// The Moon transfer's burn as a node on the craft's orbit.
static MnvBurn to_moon(const World *w, Orbit *o, MnvPredict *p) {
    TransferPlan plan;
    MnvBurn b = { 0 };
    Vec2d pro, rad;
    CHECK(transfer_plan(w, w->active, BODY_MOON, &plan));
    orbit_now(w, o);
    mnv_dirs(o, plan.tBurn, &pro, &rad);
    b.body = BODY_EARTH;
    b.t = plan.tBurn;
    b.pro = v2d_dot(plan.dvVec, pro);
    b.rad = v2d_dot(plan.dvVec, rad);
    CHECK(mnv_predict(o, b.t, b.pro, b.rad, p));
    CHECK(p->enc && p->child == BODY_MOON && p->innerOk && p->peAlt > 0.0);
    return b;
}

// Brake at the periapsis of `in` (the pass at a body) into an orbit with apoapsis radius ra.
static MnvBurn brake(const Orbit *in, double t, double ra, MnvPredict *p) {
    MnvBurn b = { 0 };
    double gm = in->gm;
    b.body = in->body;
    b.t = orbit_next_periapsis(in, t);
    b.pro = sqrt(gm * (2.0 / in->rp - 2.0 / (in->rp + ra))) - sqrt(gm * (2.0 / in->rp - 1.0 / in->a));
    b.rad = 0.0;
    CHECK(b.pro < -5.0);
    CHECK(mnv_predict(in, b.t, b.pro, b.rad, p));
    return b;
}

static void same_orbit_end(const World *w, const MnvPredict *p, double tol, const char *what) {
    Orbit e;
    orbit_now(w, &e);
    printf("  %s: planned pe %.0f ap %.0f / flown pe %.0f ap %.0f (%s, t %.0f)\n", what, p->after.rp, p->after.ra,
           e.rp, e.ra, g_bodies[e.body].name, w->time);
    CHECK_MSG(e.body == p->after.body, "%s: ended at body %d", what, e.body);
    CHECK_MSG(fabs(e.rp - p->after.rp) < tol * p->after.rp, "%s: pe %.0f vs %.0f", what, e.rp, p->after.rp);
    CHECK_MSG(fabs(e.ra - p->after.ra) < tol * p->after.ra, "%s: ap %.0f vs %.0f", what, e.ra, p->after.ra);
    CHECK_MSG(e.dir == p->after.dir, "%s: goes the other way round", what);
}

// BUG-6: one burn at the Moon, started while the craft is still coasting in Earth's SOI.
TEST(node_list_burn_after_moon_encounter) {
    World *w = &s_w;
    Autopilot ap;
    ApControl k;
    Orbit o;
    MnvPredict p, q;
    MnvBurn b;
    nav_test_orbit(w, BODY_EARTH, 46000.0, 0.3);
    b = to_moon(w, &o, &p);
    CHECK(ap_start_nodes(&ap, w, &b, 1));
    CHECK_MSG(fly(w, &ap, &k), "transfer ended '%s'", k.status);
    orbit_now(w, &o);
    CHECK(o.body == BODY_EARTH);
    CHECK(mnv_predict(&o, w->time + 1.0, 0.0, 0.0, &q) && q.enc && q.child == BODY_MOON && q.innerOk);
    b = brake(&q.inner, q.tEnd, 3.0 * q.inner.rp, &p);
    CHECK(b.t - w->time > 3600.0);                     // a real trip still ahead
    CHECK(ap_start_nodes(&ap, w, &b, 1));              // started from here, in Earth's SOI
    CHECK_MSG(fly(w, &ap, &k), "brake ended '%s'", k.status);
    CHECK(strcmp(k.status, "NODE BURN DONE") == 0);
    CHECK(s_far > 10);
    same_orbit_end(w, &p, 0.02, "burn at the moon");
}

// Both burns of a Moon trip planned in low orbit and flown in one go.
TEST(node_list_whole_moon_trip) {
    double ang;
    for (ang = 0.3; ang < 6.0; ang += 1.9) {
        World *w = &s_w;
        Autopilot ap;
        ApControl k;
        Orbit o;
        MnvPredict p0, p1;
        MnvBurn b[2] = { 0 };
        nav_test_orbit(w, BODY_EARTH, 46000.0, ang);
        b[0] = to_moon(w, &o, &p0);
        b[1] = brake(&p0.inner, p0.tEnd, 3.0 * p0.inner.rp, &p1);
        CHECK(ap_start_nodes(&ap, w, b, 2));
        CHECK_MSG(fly(w, &ap, &k), "trip ended '%s'", k.status);
        CHECK(s_seen == 3 && s_far > 10);
        {
            Orbit e;
            orbit_now(w, &e);
            printf("  trip %.1f: planned moon pe %.0f ap %.0f / flown pe %.0f ap %.0f\n", ang, p1.after.rp, p1.after.ra, e.rp, e.ra);
            CHECK(e.body == BODY_MOON && e.dir == p1.after.dir);
            CHECK_MSG(fabs(e.rp - p1.after.rp) < 0.1 * p1.after.rp && fabs(e.ra - p1.after.ra) < 0.1 * p1.after.ra, "off the plan");
            CHECK_MSG(isfinite(e.ra) && e.ra < g_bodies[BODY_MOON].soi && e.rp > g_bodies[BODY_MOON].radius, "pe %.0f ap %.0f", e.rp, e.ra);
        }
    }
}

// Three burns in one SOI, in order, each where the one before left the craft.
TEST(node_list_three_burns_in_order) {
    World *w = &s_w;
    Autopilot ap;
    ApControl k;
    Orbit o;
    MnvPredict p[3];
    MnvBurn b[3] = { 0 };
    nav_test_orbit(w, BODY_EARTH, 46000.0, 1.0);
    orbit_now(w, &o);
    b[0].body = b[1].body = b[2].body = BODY_EARTH;
    b[0].t = w->time + 500.0; b[0].pro = 60.0; b[0].rad = 0.0;
    CHECK(mnv_predict(&o, b[0].t, b[0].pro, b[0].rad, &p[0]));
    b[1].t = orbit_next_apoapsis(&p[0].after, b[0].t); b[1].pro = 25.0; b[1].rad = 0.0;
    CHECK(mnv_predict(&p[0].after, b[1].t, b[1].pro, b[1].rad, &p[1]));
    b[2].t = b[1].t + 300.0; b[2].pro = -10.0; b[2].rad = 30.0;
    CHECK(mnv_predict(&p[1].after, b[2].t, b[2].pro, b[2].rad, &p[2]));
    CHECK(ap_start_nodes(&ap, w, b, 3));
    CHECK_MSG(fly(w, &ap, &k), "run ended '%s'", k.status);
    CHECK(s_seen == 7 && ap.nNodes == 3);
    same_orbit_end(w, &p[2], 0.01, "three burns");
    CHECK_MSG(fabs(ap.dvUsed - ap.dvPlanned) < 3.0, "used %.1f planned %.1f", ap.dvUsed, ap.dvPlanned);
}

// Out of the Moon's SOI, then a burn round Earth.
TEST(node_list_burn_after_leaving) {
    World *w = &s_w;
    Autopilot ap;
    ApControl k;
    Orbit o, e;
    MnvPredict p0, p1;
    MnvBurn b[2] = { 0 };
    nav_test_orbit(w, BODY_MOON, 20000.0, 2.0);
    orbit_now(w, &o);
    b[0].body = BODY_MOON;
    b[0].t = w->time + 600.0; b[0].pro = 0.45 * sqrt(o.gm / o.rp); b[0].rad = 0.0;
    CHECK(mnv_predict(&o, b[0].t, b[0].pro, b[0].rad, &p0));
    CHECK(p0.exits && p0.outerOk && p0.outer.body == BODY_EARTH);
    b[1].body = BODY_EARTH;
    b[1].t = p0.tEnd + 5000.0; b[1].pro = -20.0; b[1].rad = 0.0;
    CHECK(mnv_predict(&p0.outer, b[1].t, b[1].pro, b[1].rad, &p1));
    CHECK(ap_start_nodes(&ap, w, b, 2));
    CHECK_MSG(fly(w, &ap, &k), "run ended '%s'", k.status);
    CHECK(s_far > 10);
    orbit_now(w, &e);
    printf("  leaving: planned earth pe %.0f ap %.0f / flown pe %.0f ap %.0f\n", p1.after.rp, p1.after.ra, e.rp, e.ra);
    CHECK(e.body == BODY_EARTH);
    CHECK_MSG(fabs(e.rp - p1.after.rp) < 0.05 * p1.after.rp, "pe %.0f vs %.0f", e.rp, p1.after.rp);
}

// A list that cannot be flown is refused, or given up with the warp off; a burn at a body the
// craft never reaches is not made anywhere else.
TEST(node_list_refused_or_missed) {
    World *w = &s_w;
    Autopilot ap;
    ApControl k;
    Orbit o, e;
    MnvBurn b[2] = { 0 };
    nav_test_orbit(w, BODY_EARTH, 46000.0, 1.0);
    orbit_now(w, &o);
    b[0].body = BODY_MOON; b[0].t = w->time + 3000.0; b[0].pro = 50.0; b[0].rad = 0.0;
    b[1] = b[0];
    b[1].t += 1000.0;
    CHECK(ap_start_nodes(&ap, w, b, 1));
    CHECK(!fly(w, &ap, &k));
    CHECK_MSG(strcmp(ap.why, "MISSED THE NODE") == 0, "why '%s'", ap.why);
    CHECK(w->warpIndex == 0 && w->time < b[0].t + 200.0 && ap.dvUsed == 0.0);
    orbit_now(w, &e);
    CHECK_NEAR(e.ra, o.ra, 1e-4 * o.ra);
    b[0].body = BODY_EARTH;
    b[0].t = w->time + 1000.0;
    b[1].t = b[0].t + 500.0;
    b[0].pro = b[0].rad = 0.0;
    CHECK(!ap_start_nodes(&ap, w, b, 1));       // no burn at all
    b[1].pro = 1.0e6;
    b[0].pro = 10.0;
    CHECK(!ap_start_nodes(&ap, w, b, 2) && strcmp(ap.why, "NOT ENOUGH DELTA-V") == 0);   // together too much
    b[1].pro = 20.0;
    b[0].t = w->time - 500.0;
    CHECK(!ap_start_nodes(&ap, w, b, 2) && strcmp(ap.why, "NODE PASSED") == 0);
    b[0].t = w->time + 1000.0;
    b[0].pro = 0.0;
    CHECK(ap_start_nodes(&ap, w, b, 2) && ap.nNodes == 1);    // the empty one is left out
}
