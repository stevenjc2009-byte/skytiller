// test_maneuver.c - the map's maneuver node maths (sim/maneuver.h) and the autopilot flying a
// node in the real sim (ap_start_node).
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

// Orbit around Earth with periapsis rp at angle argp at time 0 (dir +1 CCW, -1 CW).
static Orbit mk_orbit(double rp, double ra, double argp, int dir) {
    double gm = g_bodies[BODY_EARTH].gm, a = 0.5 * (rp + ra), vp = sqrt(gm * (2.0 / rp - 1.0 / a));
    Vec2d u = v2d(cos(argp), sin(argp));
    Orbit o;
    orbit_from_state(&o, BODY_EARTH, gm, v2d_scale(u, rp), v2d_scale(v2d_perp(u), vp * (double)dir), 0.0);
    return o;
}

TEST(maneuver_dirs) {
    int dir;
    for (dir = -1; dir <= 1; dir += 2) {
        double R = g_bodies[BODY_EARTH].radius;
        Orbit o = mk_orbit(R + 2.0e5, R + 3.0e6, 0.7, dir);
        double t;
        for (t = 0.0; t < o.period; t += o.period / 7.0) {
            Vec2d r, v, u, n;
            orbit_state_at(&o, t, &r, &v);
            mnv_dirs(&o, t, &u, &n);
            CHECK_NEAR(v2d_len(u), 1.0, 1e-12);
            CHECK_NEAR(v2d_len(n), 1.0, 1e-12);
            CHECK_NEAR(v2d_dot(u, n), 0.0, 1e-12);
            CHECK(v2d_dot(u, v) > 0.0);            // prograde: with the motion
            CHECK(v2d_dot(n, r) > 0.0);            // radial out: away from the body
        }
    }
}

// A prograde burn at one apsis raises the other one exactly as vis-viva says.
TEST(maneuver_prograde_visviva) {
    double gm = g_bodies[BODY_EARTH].gm, R = g_bodies[BODY_EARTH].radius;
    double rp = R + 2.0e5, ra = R + 1.5e6, dvs[3] = { 120.0, 15.0, -60.0 };
    Orbit o = mk_orbit(rp, ra, 1.1, 1), o1;
    int i;
    for (i = 0; i < 3; i++) {
        double dv = dvs[i], vp = sqrt(gm * (2.0 / rp - 2.0 / (rp + ra))) + dv;
        double va = sqrt(gm * (2.0 / ra - 2.0 / (rp + ra))) + dv;
        double tp = orbit_next_periapsis(&o, 10.0), ta = orbit_next_apoapsis(&o, 10.0);
        double a1 = 1.0 / (2.0 / rp - vp * vp / gm), a2 = 1.0 / (2.0 / ra - va * va / gm);
        CHECK(mnv_after(&o, tp, dv, 0.0, &o1));
        // the burn point stays an apsis; the far one moves to 2a - r
        CHECK_NEAR(o1.ra, 2.0 * a1 - rp, 1e-6 * ra);
        CHECK_NEAR(o1.rp, rp, 1e-6 * rp);
        CHECK(mnv_after(&o, ta, dv, 0.0, &o1));
        CHECK_NEAR(fmin(o1.rp, o1.ra), fmin(2.0 * a2 - ra, ra), 1e-6 * ra);
        CHECK_NEAR(fmax(o1.rp, o1.ra), fmax(2.0 * a2 - ra, ra), 1e-6 * ra);
    }
}

// A radial burn at periapsis turns the line of apsides against the motion by
// atan2(dv h / mu, e) (h unchanged: the burn is along r there), and only adds dv^2 / 2 energy.
TEST(maneuver_radial_rotates_apsides) {
    double gm = g_bodies[BODY_EARTH].gm, R = g_bodies[BODY_EARTH].radius;
    double rp = R + 3.0e5, ra = R + 2.0e6;
    int dir, s;
    for (dir = -1; dir <= 1; dir += 2)
        for (s = -1; s <= 1; s += 2) {
            Orbit o = mk_orbit(rp, ra, 0.4, dir), o1;
            double dv = 40.0 * (double)s, tp = orbit_next_periapsis(&o, 5.0), h = sqrt(gm * o.p);
            double want = -(double)dir * atan2(dv * h / gm, o.e), e0, e1;
            Vec2d r, v;
            CHECK(mnv_after(&o, tp, 0.0, dv, &o1));
            CHECK_NEAR(wrap_angle(o1.argp - o.argp), want, 1e-7);
            CHECK(fabs(want) > 0.01);   // a real turn, not noise
            CHECK_NEAR(sqrt(gm * o1.p), h, 1e-9 * h);
            orbit_state_at(&o, tp, &r, &v);
            e0 = 0.5 * v2d_len2(v) - gm / v2d_len(r);
            orbit_state_at(&o1, tp, &r, &v);
            e1 = 0.5 * v2d_len2(v) - gm / v2d_len(r);
            CHECK_NEAR(e1 - e0, 0.5 * dv * dv, 1e-6 * fabs(e0));
        }
}

// Prediction: the orbit after matches a numerically propagated impulse, and the path
// samples lie on it starting at the node.
TEST(maneuver_predict_matches_propagation) {
    double gm = g_bodies[BODY_EARTH].gm, R = g_bodies[BODY_EARTH].radius;
    Orbit o = mk_orbit(R + 2.0e5, R + 9.0e5, 2.0, 1);
    MnvPredict p;
    Vec2d r, v, pts[64];
    double t = 400.0, T, dt = 0.01, s;
    int i, n;
    CHECK(mnv_predict(&o, t, 85.0, -30.0, &p));
    CHECK(p.ok && !p.enc && !p.exits && !p.impact);
    CHECK_NEAR(p.dv, sqrt(85.0 * 85.0 + 30.0 * 30.0), 1e-9);
    // RK4 two-body from the burn for half the new period
    r = p.r;
    v = v2d_add(p.v, p.dvVec);
    T = 0.5 * p.after.period;
    for (s = 0.0; s < T - 1e-9; s += dt) {
        Vec2d k1v, k2v, k3v, k4v, k1r, k2r, k3r, k4r, q;
#define ACC(x) v2d_scale((x), -gm / pow(v2d_len(x), 3.0))
        k1r = v; k1v = ACC(r);
        q = v2d_add(r, v2d_scale(k1r, 0.5 * dt)); k2r = v2d_add(v, v2d_scale(k1v, 0.5 * dt)); k2v = ACC(q);
        q = v2d_add(r, v2d_scale(k2r, 0.5 * dt)); k3r = v2d_add(v, v2d_scale(k2v, 0.5 * dt)); k3v = ACC(q);
        q = v2d_add(r, v2d_scale(k3r, dt)); k4r = v2d_add(v, v2d_scale(k3v, dt)); k4v = ACC(q);
#undef ACC
        r = v2d_add(r, v2d_scale(v2d_add(v2d_add(k1r, v2d_scale(k2r, 2.0)), v2d_add(v2d_scale(k3r, 2.0), k4r)), dt / 6.0));
        v = v2d_add(v, v2d_scale(v2d_add(v2d_add(k1v, v2d_scale(k2v, 2.0)), v2d_add(v2d_scale(k3v, 2.0), k4v)), dt / 6.0));
    }
    {
        Vec2d rp, vp;
        orbit_state_at(&p.after, t + T, &rp, &vp);
        CHECK_MSG(v2d_len(v2d_sub(rp, r)) < 5.0, "predicted vs propagated position off by %.2f m",
                  v2d_len(v2d_sub(rp, r)));
        CHECK(v2d_len(v2d_sub(vp, v)) < 0.01);
    }
    n = mnv_path(&p.after, t, INFINITY, g_bodies[BODY_EARTH].soi, pts, 64);
    CHECK(n == 64);
    CHECK(v2d_len(v2d_sub(pts[0], p.r)) < 1.0);
    for (i = 0; i < n; i++) {
        double d = v2d_len(pts[i]);
        CHECK(d > p.after.rp - 1.0 && d < p.after.ra + 1.0);
    }
    CHECK(v2d_len(v2d_sub(pts[n - 1], p.r)) < 1.0);   // a whole revolution closes
    // just after an instant burn nothing is left to burn
    CHECK(v2d_len(mnv_left(&o, p.dvVec, t, v2d_add(p.v, p.dvVec))) < 1e-6);
    CHECK_NEAR(v2d_len(mnv_left(&o, p.dvVec, t, p.v)), p.dv, 1e-9);
}

// SOI changes: the planner's Moon burn as a node finds the Moon encounter; a big burn
// leaves Earth for the Sun; a big retrograde burn hits the ground.
TEST(maneuver_predict_soi_changes) {
    World w;
    TransferPlan plan;
    MnvPredict p;
    Orbit o;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.3);
    double R = g_bodies[BODY_EARTH].radius;
    CHECK(orbit_from_state(&o, BODY_EARTH, g_bodies[BODY_EARTH].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci),
                           w.time) == 0);
    CHECK(transfer_plan(&w, ci, BODY_MOON, &plan));
    CHECK(mnv_predict(&o, plan.tBurn, (double)plan.prograde * plan.dv, 0.0, &p));
    CHECK(v2d_len(v2d_sub(p.dvVec, plan.dvVec)) < 1e-6 * plan.dv);
    CHECK(p.enc && p.child == BODY_MOON && p.innerOk);
    CHECK_MSG(fabs(p.tEnd - plan.tArrive) < 60.0, "entry %.0f vs planner %.0f", p.tEnd, plan.tArrive);
    CHECK_MSG(fabs(p.peAlt - plan.altArrive) < 0.05 * plan.altArrive + 2000.0, "Moon pe %.0f vs planner %.0f",
              p.peAlt, plan.altArrive);
    CHECK(mnv_predict(&o, plan.tBurn + 0.5 * o.period, 6000.0, 0.0, &p));   // away from the Moon
    CHECK_MSG(p.exits && !p.enc && p.outerOk && p.outer.body == BODY_SUN, "exit %d enc %d child %d imp %d outer %d", p.exits, p.enc, p.child, p.impact, p.outerOk);
    CHECK(p.tEnd > w.time + 100.0 && isfinite(p.tEnd));
    CHECK(mnv_predict(&o, w.time + 100.0, -600.0, 0.0, &p));
    CHECK(p.impact && !p.exits && !p.enc);
    {
        Vec2d r;
        orbit_state_at(&p.after, p.tEnd, &r, NULL);
        CHECK_NEAR(v2d_len(r), R, 1.0);
    }
}

// The autopilot flies a node in the real sim (finite burn, real engines) and ends on the
// orbit the node predicted.
TEST(maneuver_autopilot_flies_node) {
    World w;
    Autopilot ap;
    ApControl k;
    MnvPredict p;
    Orbit o, end;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.3), frames = 0;
    double tNode;
    CHECK(orbit_from_state(&o, BODY_EARTH, g_bodies[BODY_EARTH].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci),
                           w.time) == 0);
    tNode = w.time + 400.0;
    CHECK(mnv_predict(&o, tNode, 70.0, 20.0, &p));
    CHECK(ap_start_node(&ap, &w, tNode, p.dvVec));
    memset(&k, 0, sizeof k);
    while (frames < 200000 && !k.done && !k.failed) {
        ap_update(&ap, &w, TF_DT, &k);
        ap_apply(&w, &k);
        world_step(&w, TF_DT);
        w.nevents = 0;
        frames++;
    }
    CHECK_MSG(k.done, "node run ended '%s'", k.status);
    CHECK(strcmp(k.status, "NODE BURN DONE") == 0);
    ci = w.active;
    CHECK(orbit_from_state(&end, BODY_EARTH, g_bodies[BODY_EARTH].gm, tf_rel_pos(&w, ci), tf_rel_vel(&w, ci),
                           w.time) == 0);
    printf("  node: predicted pe %.0f ap %.0f argp %.4f / flown pe %.0f ap %.0f argp %.4f (dv %.1f, t %.0f)\n",
           p.after.rp, p.after.ra, p.after.argp, end.rp, end.ra, end.argp, p.dv, w.time - tNode);
    CHECK_MSG(fabs(end.ra - p.after.ra) < 0.004 * p.after.ra, "ap %.0f vs %.0f", end.ra, p.after.ra);
    CHECK_MSG(fabs(end.rp - p.after.rp) < 0.004 * p.after.rp, "pe %.0f vs %.0f", end.rp, p.after.rp);
    CHECK_MSG(fabs(wrap_angle(end.argp - p.after.argp)) < 0.03, "argp %.4f vs %.4f", end.argp, p.after.argp);
    // refusals
    CHECK(!ap_start_node(&ap, &w, w.time + 100.0, v2d(0.0, 0.0)));
    CHECK(!ap_start_node(&ap, &w, w.time - 500.0, v2d(10.0, 0.0)));
}
