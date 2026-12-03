// test_mnvplan.c - where each burn of a plan sits on the path the one before leads to
// (sim/mnvplan.h, MAP-2).
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/mnvplan.h"
#include "sim/transfer.h"

int nav_test_orbit(World *w, int body, double alt, double ang);   // test_transfer.c

static World s_w;
static const MnvFrame k_earth = { BODY_EARTH, { 0.0, 0.0 } };

static void around(World *w, int body, double alt, double ang, Orbit *o) {
    const Craft *c;
    CHECK(nav_test_orbit(w, body, alt, ang) >= 0);
    c = &w->crafts[w->active];
    CHECK(orbit_from_state(o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(w, w->active), tf_rel_vel(w, w->active), w->time) == 0);
}

// The Moon transfer with `more` m/s extra along the path.
static double moon_trip(double ang, double more, MnvPredict *p) {
    TransferPlan plan;
    Orbit o;
    Vec2d pro, rad;
    around(&s_w, BODY_EARTH, 100e3, ang, &o);
    CHECK(transfer_plan(&s_w, s_w.active, BODY_MOON, &plan));
    mnv_dirs(&o, plan.tBurn, &pro, &rad);
    CHECK(mnv_predict(&o, plan.tBurn, v2d_dot(plan.dvVec, pro) + more, v2d_dot(plan.dvVec, rad), p));
    CHECK(p->enc && p->child == BODY_MOON && p->innerOk);
    return plan.tBurn;
}

TEST(mnvplan_same_body) {
    Orbit o;
    MnvPredict p;
    MnvSeat s;
    double t, r;
    Vec2d a, v;
    around(&s_w, BODY_EARTH, 120e3, 0.7, &o);
    t = s_w.time + 600.0;
    CHECK(mnv_predict(&o, t, 80.0, 0.0, &p));
    CHECK(mnv_seat(&p, t, k_earth, BODY_EARTH, &s));
    CHECK(s.pass == 0 && s.fr.from == BODY_EARTH && s.base.body == BODY_EARTH);
    CHECK_NEAR(s.lo, t + 1.0, 1e-6);
    CHECK_NEAR(s.hi, t + 1.0 + 20.0 * p.after.period, 1.0);
    CHECK(!mnv_seat(&p, t, k_earth, BODY_MOON, &s));
    CHECK(!mnv_seat(&p, t, k_earth, BODY_SUN, &s));
    // down to the ground: the last place is above it, and close to it
    CHECK(mnv_predict(&o, t, -400.0, 0.0, &p) && p.impact);
    CHECK(mnv_seat(&p, t, k_earth, BODY_EARTH, &s));
    orbit_state_at(&s.base, s.hi, &a, &v);
    r = v2d_len(a) - g_bodies[BODY_EARTH].radius;
    CHECK_MSG(r > 0.0 && r < 8000.0, "%.0f m over the ground", r);
}

TEST(mnvplan_at_the_moon) {
    MnvPredict p;
    MnvSeat s;
    Vec2d a, v;
    double t = moon_trip(0.3, 0.0, &p), soi = g_bodies[BODY_MOON].soi, r;
    CHECK(mnv_seat(&p, t, k_earth, BODY_MOON, &s));
    CHECK(s.pass == 1 && s.base.body == BODY_MOON && s.fr.from == BODY_EARTH);
    CHECK_NEAR(s.fr.at.x, p.childRel.x, 1e-6);
    CHECK_NEAR(s.fr.at.y, p.childRel.y, 1e-6);
    CHECK_NEAR(s.lo, p.tEnd + 1.0, 1e-6);
    orbit_state_at(&s.base, s.hi, &a, &v);
    r = v2d_len(a) / soi;
    CHECK_MSG(r > 0.99 && r <= 1.0 && v2d_dot(a, v) > 0.0, "last place %.4f of the SOI", r);
    // before the Moon it is on the Earth orbit, and not after the entry
    CHECK(mnv_seat(&p, t, k_earth, BODY_EARTH, &s));
    CHECK(s.pass == 0 && s.hi <= p.tEnd && s.hi > p.tEnd - 2.0);
    CHECK(!mnv_seat(&p, t, k_earth, BODY_MARS, &s));
}

TEST(mnvplan_leaving) {
    Orbit o;
    MnvPredict p;
    MnvSeat s;
    MnvFrame fr = { BODY_MOON, { 5.0, 6.0 } };
    double t, k;
    int got = 0;
    around(&s_w, BODY_MOON, 60e3, 1.0, &o);
    for (k = 0.0; k < 1.0 && !got; k += 0.125) {   // some point of the orbit throws it back to Earth's
        t = s_w.time + 100.0 + k * o.period;
        CHECK(mnv_predict(&o, t, 0.45 * sqrt(o.gm / o.a), 0.0, &p));
        if (!p.exits || !p.outerOk) continue;
        got = 1;
        CHECK(mnv_seat(&p, t, fr, BODY_EARTH, &s));
        CHECK(s.pass == 0 && s.base.body == BODY_EARTH && s.fr.from == BODY_EARTH);
        CHECK(s.fr.at.x == 0.0 && s.fr.at.y == 0.0);
        CHECK_NEAR(s.lo, p.tEnd + 1.0, 1e-6);
        CHECK(mnv_seat(&p, t, fr, BODY_MOON, &s) && s.fr.at.x == 5.0);
    }
    CHECK(got);
}

// The first burn changes: the burn at the Moon stays the same time before / after the pass.
TEST(mnvplan_burn_keeps_its_place) {
    MnvPredict p, q;
    MnvSeat a, b;
    double t = moon_trip(2.1, 0.0, &p), pa, pb, x;
    CHECK(mnv_seat(&p, t, k_earth, BODY_MOON, &a));
    t = moon_trip(2.1, 0.6, &q);
    CHECK(mnv_seat(&q, t, k_earth, BODY_MOON, &b));
    pa = orbit_next_periapsis(&a.base, a.lo);
    pb = orbit_next_periapsis(&b.base, b.lo);
    CHECK_MSG(fabs(pb - pa) > 20.0, "the pass moved %.1f s", pb - pa);   // else this proves nothing
    CHECK_NEAR(mnv_seat_time(&b, &a, pa - 300.0), pb - 300.0, 0.01);
    CHECK_NEAR(mnv_seat_time(&b, &a, pa), pb, 0.01);
    CHECK_NEAR(mnv_seat_time(&b, &b, pb + 10.0), pb + 10.0, 1e-6);
    CHECK_NEAR(mnv_seat_time(&b, NULL, pb + 10.0), pb + 10.0, 1e-6);
    x = mnv_seat_time(&b, NULL, b.lo - 5000.0);
    CHECK(x == b.lo);
    x = mnv_seat_time(&b, NULL, b.hi + 5000.0);
    CHECK(x == b.hi);
    x = mnv_seat_time(&b, NULL, (double)INFINITY);
    CHECK(x == b.lo);
}
