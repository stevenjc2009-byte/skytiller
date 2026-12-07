// test_mappick.c - tapping an orbit line on the map: 10 px off still hits, 30 px does not, the nearest line
// wins, the craft's own orbit wins a near tie (game/mapview_pick.h, mvg_nearest in mapview_geom.h).
#include "t.h"
#include "../source/game/mapview_geom.h"
#include "../source/game/mapview_pick.h"
#include "../source/sim/bodies.h"

#define PN 129

// A round orbit 1.5 body radii out, drawn at 40 px per 1e6 m: a ring of about 12 px... scaled so the ring is ~100 px.
static int ring(Orbit *o, MvPath *p, Vec2d *buf, double r) {
    double gm = g_bodies[BODY_EARTH].gm, v = sqrt(gm / r);
    if (orbit_from_state(o, BODY_EARTH, gm, v2d(r, 0.0), v2d(0.0, v), 0.0) != 0) return 0;
    return mvg_path_full(p, o, g_bodies[BODY_EARTH].soi, buf, PN) == PN;
}

// Pixel distance from a finger `off` px from the ring (outside along +x, `ang` rad round) to it.
static double finger(const Orbit *o, const MvPath *p, double R, double r, double sc, double off, double ang) {
    MvWin v = { 160.0, 120.0, sc, 320.0, 240.0 };
    double chi, rr = r * sc + off;
    return mvg_nearest(p, o, &v, 160.0 + rr * cos(ang), 120.0 - rr * sin(ang), R, &chi);
}

TEST(mappick_distance_to_line) {
    static Vec2d buf[PN];
    Orbit o;
    MvPath p;
    double R, r, sc, a;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    r = 1.5 * R;
    sc = 90.0 / r;   // the ring is 90 px in radius
    CHECK(ring(&o, &p, buf, r));
    for (a = 0.3; a < 6.2; a += 1.1) {
        double in10 = finger(&o, &p, R, r, sc, -10.0, a), out10 = finger(&o, &p, R, r, sc, 10.0, a);
        double out30 = finger(&o, &p, R, r, sc, 30.0, a);
        CHECK_NEAR(in10, 10.0, 0.05);
        CHECK_NEAR(out10, 10.0, 0.05);
        CHECK_NEAR(out30, 30.0, 0.05);
        CHECK(mvp_pick(&out10, 1, MVP_REACH) == 0);    // 10 px off: still a tap on the line
        CHECK(mvp_pick(&in10, 1, MVP_REACH) == 0);
        CHECK(mvp_pick(&out30, 1, MVP_REACH) == -1);   // 30 px off: a tap on the map
    }
}

TEST(mappick_reach_is_generous) {
    CHECK(MVP_REACH >= 12.0 && MVP_REACH <= 24.0);
    {
        double d[1];
        d[0] = 12.0; CHECK(mvp_pick(d, 1, MVP_REACH) == 0);
        d[0] = 14.0; CHECK(mvp_pick(d, 1, MVP_REACH) == 0);
        d[0] = MVP_REACH; CHECK(mvp_pick(d, 1, MVP_REACH) == 0);
        d[0] = MVP_REACH + 0.5; CHECK(mvp_pick(d, 1, MVP_REACH) == -1);
        d[0] = INFINITY; CHECK(mvp_pick(d, 1, MVP_REACH) == -1);   // under the ground
    }
}

TEST(mappick_nearest_wins) {
    double d[3];
    d[0] = 14.0; d[1] = 5.0; d[2] = INFINITY;
    CHECK(mvp_pick(d, 3, MVP_REACH) == 1);          // the closer line, not the first one
    d[0] = INFINITY; d[1] = 16.0; d[2] = 9.0;
    CHECK(mvp_pick(d, 3, MVP_REACH) == 2);
    d[0] = 25.0; d[1] = 20.0; d[2] = 17.0;          // nearest is within reach, others are not
    CHECK(mvp_pick(d, 3, MVP_REACH) == 2);
    d[0] = 25.0; d[1] = 20.0; d[2] = 19.0;
    CHECK(mvp_pick(d, 3, MVP_REACH) == -1);
}

TEST(mappick_own_orbit_wins_a_near_tie) {
    double d[3];
    d[0] = 8.0; d[1] = 5.0; d[2] = 6.0;             // within MVP_TIE of the nearest: the own orbit (first)
    CHECK(mvp_pick(d, 3, MVP_REACH) == 0);
    d[0] = 12.0; d[1] = 5.0; d[2] = 6.0;            // clearly farther: no
    CHECK(mvp_pick(d, 3, MVP_REACH) == 1);
    d[0] = 5.0; d[1] = 5.0; d[2] = 5.0;             // equal: the first
    CHECK(mvp_pick(d, 3, MVP_REACH) == 0);
    d[0] = INFINITY; d[1] = 7.0; d[2] = 5.0;        // the own orbit is not there at all
    CHECK(mvp_pick(d, 3, MVP_REACH) == 1);
}

// Two rings 20 px apart: a finger between them takes the nearer one.
TEST(mappick_two_rings) {
    static Vec2d b1[PN], b2[PN];
    Orbit o1, o2;
    MvPath p1, p2;
    double R, r1, r2, sc, d[2], chi;
    MvWin v;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    r1 = 1.5 * R;
    r2 = 1.6 * R;
    sc = 100.0 / r1;
    CHECK(ring(&o1, &p1, b1, r1) && ring(&o2, &p2, b2, r2));
    v.ox = 160.0; v.oy = 120.0; v.sc = sc; v.w = 320.0; v.h = 240.0;
    // r2 - r1 = 0.1 R: with sc this is 0.1 * R * 100 / (1.5 R) = 6.7 px apart; a finger 3 px out from ring 1 is nearer ring 1
    d[0] = mvg_nearest(&p1, &o1, &v, 160.0 + 103.0, 120.0, R, &chi);
    d[1] = mvg_nearest(&p2, &o2, &v, 160.0 + 103.0, 120.0, R, &chi);
    CHECK(d[0] < d[1]);
    CHECK_NEAR(d[0], 3.0, 0.05);
    d[0] = mvg_nearest(&p1, &o1, &v, 160.0 + 105.5, 120.0, R, &chi);
    d[1] = mvg_nearest(&p2, &o2, &v, 160.0 + 105.5, 120.0, R, &chi);
    CHECK(d[1] < d[0]);
}
