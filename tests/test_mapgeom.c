// test_mapgeom.c - orbital map: smooth lines, tap-to-orbit, node handles, zoom limits,
// TIME WARP HERE, ship lock (game/mapview_geom.h, mapview_touch.h).
#include <string.h>
#include "t.h"
#include "../source/core/mathx.h"
#include "../source/game/mapview_geom.h"
#include "../source/game/mapview_touch.h"
#include "../source/sim/bodies.h"
#include "../source/sim/world.h"

#define N 129
#define W 320.0
#define H 240.0

static Vec2d s_buf[N];

// Test orbits: round, long ellipse, retrograde, hyperbola, hyperbola retrograde.
static int mk(int k, Orbit *o) {
    static const double vk[5] = { 1.0, 1.32, -1.2, 1.6, -1.5 };
    double gm = g_bodies[BODY_EARTH].gm, r = 1.2 * g_bodies[BODY_EARTH].radius, v = sqrt(gm / r) * vk[k];
    return orbit_from_state(o, BODY_EARTH, gm, v2d(r * 0.6, r * 0.8), v2d(-v * 0.8 + 0.03 * v, v * 0.6), 100.0) == 0;
}

static double soi(void) { return g_bodies[BODY_EARTH].soi; }

// View with the orbit's point q on pixel (px, py).
static MvWin win_on(Vec2d q, double px, double py, double sc) {
    MvWin v;
    v.sc = sc;
    v.ox = px - q.x * sc;
    v.oy = py + q.y * sc;
    v.w = W;
    v.h = H;
    return v;
}

typedef struct { const Orbit *o; MvWin v; double bad, close, px, py; int n; double lastX, lastY, gap; } Chk;

static void chk_emit(void *u, double x1, double y1, double x2, double y2, double c1, double c2) {
    Chk *k = (Chk *)u;
    double dx = x2 - x1, dy = y2 - y1, l = hypot(dx, dy), t;
    int i;
    for (i = 1; i < 4; i++) {   // the curve between the ends is this close to the straight piece
        Vec2d q = mvg_at(k->o, c1 + (c2 - c1) * 0.25 * (double)i);
        double mx = k->v.ox + q.x * k->v.sc - x1, my = k->v.oy - q.y * k->v.sc - y1;
        double d = l > 1e-9 ? fabs(dx * my - dy * mx) / l : hypot(mx, my);
        if (d > k->bad) k->bad = d;
    }
    t = l > 1e-9 ? clampd(((k->px - x1) * dx + (k->py - y1) * dy) / (l * l), 0.0, 1.0) : 0.0;
    t = hypot(x1 + t * dx - k->px, y1 + t * dy - k->py);
    if (t < k->close) k->close = t;
    if (k->n && hypot(x1 - k->lastX, y1 - k->lastY) > k->gap && x1 > 0 && x1 < W && y1 > 0 && y1 < H)
        k->gap = hypot(x1 - k->lastX, y1 - k->lastY);
    k->lastX = x2;
    k->lastY = y2;
    k->n++;
}

TEST(maptouch_gizmo_over) {   // box (4,194)-(110,216): the ORBIT buttons
    CHECK(mvg_gizmo_over(v2f(60.0f, 160.0f), 0.0f, 4, 194, 110, 216));     // 34 px above
    CHECK(!mvg_gizmo_over(v2f(60.0f, 140.0f), 0.0f, 4, 194, 110, 216));    // 54 px above
    CHECK(mvg_gizmo_over(v2f(60.0f, 140.0f), 20.0f, 4, 194, 110, 216));    // a handle pulled out
    CHECK(!mvg_gizmo_over(v2f(60.0f, 140.0f), -20.0f, 4, 194, 110, 216));  // pushed in: no smaller
    CHECK(mvg_gizmo_over(v2f(60.0f, 148.0f), -20.0f, 4, 194, 110, 216));
    CHECK(mvg_gizmo_over(v2f(150.0f, 200.0f), 0.0f, 4, 194, 110, 216));    // beside it
    CHECK(!mvg_gizmo_over(v2f(165.0f, 200.0f), 0.0f, 4, 194, 110, 216));
}

// Every zoom, every kind of orbit: no chord further than 0.6 px off the curve, the line runs
// through the craft (no float jitter), and the piece count stays small.
TEST(mapgeom_line_smooth) {
    int k, z, i;
    bodies_init();
    for (k = 0; k < 5; k++) {
        Orbit o;
        MvPath p;
        CHECK(mk(k, &o));
        CHECK(mvg_path_full(&p, &o, soi(), s_buf, N) == N);
        for (z = 0; z < 9; z++) {
            double sc = pow(10.0, -5.5 + 0.85 * (double)z);
            if (z == 8) sc = MV_SCALE_TOP;
            for (i = 0; i < 12; i++) {
                double chi = p.c0 + (p.c1 - p.c0) * (0.03 + 0.08 * (double)i);
                Vec2d q = mvg_at(&o, chi);
                Chk c = { 0 };
                c.o = &o;
                c.v = win_on(q, 160.0, 109.0, sc);
                c.px = 160.0;
                c.py = 109.0;
                c.close = 1e9;
                mv_walk(&p, &o, 0.0, &c.v, 0.0, chk_emit, &c);
                CHECK_MSG(c.bad < 0.6, "orbit %d zoom %g chord off %.2f px", k, sc, c.bad);
                CHECK_MSG(c.close < 0.6, "orbit %d zoom %g line misses the craft by %.3f px", k, sc, c.close);
                CHECK_MSG(c.n > 0 && c.n < 260, "orbit %d zoom %g %d pieces", k, sc, c.n);
                CHECK_MSG(sc * o.rp > 60.0 || k != 0 || c.n <= 68, "small orbit: %d pieces", c.n);
            }
        }
    }
}

// The line through the craft at full zoom does not shake: for craft positions 1/60 s apart its
// distance from the craft stays under the allowed bend and changes smoothly.
TEST(mapgeom_line_no_jitter) {
    Orbit o;
    MvPath p;
    double was = 0.0;
    int i;
    bodies_init();
    CHECK(mk(1, &o));
    mvg_path_full(&p, &o, soi(), s_buf, N);
    for (i = 0; i < 60; i++) {
        Vec2d r, v;
        Chk c = { 0 };
        orbit_state_at(&o, 5000.0 + (double)i / 60.0, &r, &v);
        c.o = &o;
        c.v = win_on(r, 160.0, 109.0, 16.0);
        c.px = 160.0; c.py = 109.0; c.close = 1e9;
        mv_walk(&p, &o, 0.0, &c.v, 0.0, chk_emit, &c);
        CHECK_MSG(c.close < 0.4, "off %.4f px", c.close);
        if (i > 0) CHECK_MSG(fabs(c.close - was) < 0.06, "jumps %.4f px", c.close - was);
        was = c.close;
    }
}

// Old samples with the orbit drifted by up to `slack`: drawn from the new orbit.
TEST(mapgeom_line_slack) {
    Orbit o, o2;
    MvPath p;
    Vec2d r, v;
    Chk c = { 0 };
    bodies_init();
    CHECK(mk(0, &o));
    mvg_path_full(&p, &o, soi(), s_buf, N);
    orbit_state_at(&o, 900.0, &r, &v);
    CHECK(orbit_from_state(&o2, o.body, o.gm, r, v2d_scale(v, 1.0 + 1e-6), 900.0) == 0);
    c.o = &o2;
    c.v = win_on(r, 160.0, 109.0, 16.0);
    c.px = 160.0; c.py = 109.0; c.close = 1e9;
    mv_walk(&p, &o2, 2e-5, &c.v, 0.0, chk_emit, &c);
    CHECK_MSG(c.close < 0.4, "off %.4f px", c.close);
    // zoomed out so far that the pieces look straight enough: the drift alone must redraw them
    CHECK(orbit_from_state(&o2, o.body, o.gm, r, v2d_scale(v, 1.0 + 5e-4), 900.0) == 0);
    memset(&c, 0, sizeof c);
    c.o = &o2;
    c.v = win_on(v2d_scale(r, -1.0), 160.0, 109.0, 700.0 / v2d_len(r));
    c.close = 1e9;
    mv_walk(&p, &o2, 2e-3, &c.v, 0.0, chk_emit, &c);
    CHECK_MSG(c.n > 0 && c.bad < 0.6, "drifted orbit off %.2f px (%d pieces)", c.bad, c.n);
}

// The part under the ground is not drawn, the rest is.
TEST(mapgeom_line_ground) {
    Orbit o;
    MvPath p;
    MvWin v = { 160.0, 109.0, 0.0, W, H };
    Chk c = { 0 }, all = { 0 };
    double R;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    CHECK(orbit_from_state(&o, BODY_EARTH, g_bodies[BODY_EARTH].gm, v2d(1.1 * R, 0.0), v2d(0.0, 0.6 * sqrt(g_bodies[BODY_EARTH].gm / R)), 0.0) == 0);
    v.sc = 80.0 / R;
    mvg_path_full(&p, &o, soi(), s_buf, N);
    c.o = all.o = &o;
    c.v = all.v = v;
    c.close = all.close = 1e9;
    mv_walk(&p, &o, 0.0, &v, 0.0, chk_emit, &all);
    mv_walk(&p, &o, 0.0, &v, R, chk_emit, &c);
    CHECK(c.n > 0 && c.n < all.n);
}

// ---------- tap ----------

// A finger up to 10 px off the line finds the point under it, at every zoom and orbit, and
// the time found really has the craft there.
TEST(mapgeom_tap_point_and_time) {
    int k, z, i;
    bodies_init();
    for (k = 0; k < 5; k++) {
        Orbit o;
        MvPath p;
        mk(k, &o);
        mvg_path_full(&p, &o, soi(), s_buf, N);
        for (z = 0; z < 9; z++) {
            double sc = pow(10.0, -4.4 + 0.7 * (double)z);
            for (i = 0; i < 12; i++) {
                double chi = p.c0 + (p.c1 - p.c0) * (0.05 + 0.078 * (double)i), got, d, t, off = -10.0 + 1.8 * (double)i;
                Vec2d q = mvg_at(&o, chi), q2 = mvg_at(&o, chi + 1e-4 * (p.c1 - p.c0)), n = v2d_norm(v2d_sub(q2, q)), g, r, v;
                MvWin w = win_on(q, 150.0, 90.0, sc);
                double now = 100.0 + 37.0 * (double)i;
                if (v2d_len(q) * sc < 60.0) continue;       // too small to tell points apart
                d = mvg_nearest(&p, &o, &w, 150.0 - n.y * off, 90.0 - n.x * off, 0.0, &got);
                g = mvg_at(&o, got);
                CHECK_MSG(hypot(g.x - q.x, g.y - q.y) * sc < 4.0, "orbit %d zoom %g off %.2f", k, sc, hypot(g.x - q.x, g.y - q.y) * sc);
                CHECK_NEAR(d, fabs(off), 0.6);
                t = mvg_time_at(&o, got, now);
                if (mvg_bound(&o)) CHECK_MSG(t >= now && t < now + o.period * (1.0 + 1e-9), "t-now %.1f of %.1f", t - now, o.period);
                orbit_state_at(&o, t, &r, &v);
                CHECK_MSG(hypot(r.x - g.x, r.y - g.y) < 1e-6 * v2d_len(g) + 1e-3, "orbit %d time is %.3f m off", k, hypot(r.x - g.x, r.y - g.y));
            }
        }
    }
}

// A finger far off finds a point far away; under the ground does not count.
TEST(mapgeom_tap_far_and_ground) {
    Orbit o;
    MvPath p;
    MvWin v;
    double chi, R;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    mk(0, &o);
    mvg_path_full(&p, &o, soi(), s_buf, N);
    v = win_on(v2d(0.0, 0.0), 160.0, 109.0, 80.0 / o.ra);
    CHECK(mvg_nearest(&p, &o, &v, 160.0, 109.0, R, &chi) > 60.0);
    CHECK(mvg_nearest(&p, &o, &v, 240.0, 109.0, R, &chi) < 6.0);
    CHECK(orbit_from_state(&o, BODY_EARTH, g_bodies[BODY_EARTH].gm, v2d(1.1 * R, 0.0), v2d(0.0, 0.6 * sqrt(g_bodies[BODY_EARTH].gm / R)), 0.0) == 0);
    mvg_path_full(&p, &o, soi(), s_buf, N);
    v = win_on(v2d(0.0, 0.0), 160.0, 109.0, 80.0 / R);
    CHECK(mvg_nearest(&p, &o, &v, 160.0 - 5.0, 109.0, R, &chi) == (double)INFINITY);
    CHECK(mvg_nearest(&p, &o, &v, 160.0 + 88.0, 109.0, R, &chi) < 2.0);
}

TEST(mapgeom_time_near) {
    Orbit o;
    double chi, t;
    bodies_init();
    mk(1, &o);
    chi = orbit__chi_from_tau(&o, orbit__tau(&o, 3000.0));
    t = mvg_time_near(&o, chi, 3010.0);             // a little back, not a whole turn on
    CHECK_NEAR(t, 3000.0, 1e-3);
    t = mvg_time_near(&o, chi, 2990.0 + o.period);  // second turn stays the second turn
    CHECK_NEAR(t, 3000.0 + o.period, 1e-3);
}

TEST(mapgeom_reach) {
    Orbit o;
    double R, t, x;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    mk(0, &o);
    CHECK(mvg_reach(&o, 100.0, 500.0, soi(), R, INFINITY) == MVG_OK);
    CHECK(mvg_reach(&o, 100.0, 50.0, soi(), R, INFINITY) == MVG_PASSED);
    CHECK(mvg_reach(&o, 100.0, 500.0, soi(), R, 400.0) == MVG_ENCOUNTER);
    CHECK(mvg_reach(&o, 100.0, 500.0, soi(), R, 600.0) == MVG_OK);
    mk(3, &o);                                      // hyperbola: leaves the SOI
    x = orbit_time_to_radius(&o, 100.0, soi(), 1);
    CHECK(x > 100.0);
    CHECK(mvg_reach(&o, 100.0, x - 5.0, soi(), R, INFINITY) == MVG_OK);
    CHECK(mvg_reach(&o, 100.0, x + 5.0, soi(), R, INFINITY) == MVG_LEAVES);
    CHECK(mvg_time_at(&o, orbit__chi_from_tau(&o, orbit__tau(&o, -900.0)), 100.0) < 100.0);
    CHECK(orbit_from_state(&o, BODY_EARTH, g_bodies[BODY_EARTH].gm, v2d(1.1 * R, 0.0), v2d(0.0, 0.6 * sqrt(g_bodies[BODY_EARTH].gm / R)), 0.0) == 0);
    t = orbit_time_to_radius(&o, 0.0, R, 0);
    CHECK(t > 0.0);
    CHECK(mvg_reach(&o, 0.0, t - 2.0, soi(), R, INFINITY) == MVG_OK);
    CHECK(mvg_reach(&o, 0.0, t + 2.0, soi(), R, INFINITY) == MVG_IMPACT);
}

// Path pieces between two times (encounter path, after the burn).
TEST(mapgeom_path_time) {
    Orbit o;
    MvPath p;
    Vec2d r, v, e;
    bodies_init();
    mk(1, &o);
    CHECK(mvg_path_time(&p, &o, 500.0, 900.0, soi(), s_buf, N) == N);
    orbit_state_at(&o, 500.0, &r, &v);
    CHECK(v2d_len(v2d_sub(r, s_buf[0])) < 1.0);
    orbit_state_at(&o, 900.0, &r, &v);
    CHECK(v2d_len(v2d_sub(r, s_buf[N - 1])) < 1.0);
    CHECK(mvg_path_time(&p, &o, 500.0, INFINITY, soi(), s_buf, N) == N);   // whole turn
    e = v2d_sub(s_buf[N - 1], s_buf[0]);
    CHECK(v2d_len(e) < 10.0);
    mk(3, &o);
    CHECK(mvg_path_time(&p, &o, 500.0, INFINITY, soi(), s_buf, N) == N);   // out to the SOI
    CHECK_NEAR(v2d_len(s_buf[N - 1]) / soi(), 1.0, 1e-6);
}

TEST(mapgeom_ring_on_screen) {
    MvWin v = { 0.0, 0.0, 1.0, W, H };
    double a0, a1;
    int n = mvg_ring(&v, 160.0, 120.0, 50.0, &a0, &a1);
    CHECK(n >= 16 && n < 60);
    CHECK_NEAR(a1 - a0, SKY_TAU, 1e-9);
    CHECK(mvg_ring(&v, 160.0, 120.0, 900.0, &a0, &a1) == 0);          // all round the screen
    CHECK(mvg_ring(&v, 160.0 - 1e7, 120.0, 1e7, &a0, &a1) > 0);       // a huge circle's edge
    CHECK(a0 < 0.0 && a1 > 0.0 && (a1 - a0) * 1e7 > 400.0 && (a1 - a0) * 1e7 < 2000.0);
}

// ---------- touch ----------

TEST(maptouch_handle_hit) {
    Vec2f pro = v2f(0.6f, -0.8f), rad = v2f(0.8f, 0.6f);
    int i;
    for (i = MVG_PRO; i <= MVG_DEL; i++) {
        Vec2f d = mvg_dir(i, pro, rad);
        CHECK(mvg_handle_hit(d.x * MVG_REST + 5.0f, d.y * MVG_REST - 5.0f, pro, rad) == i);
    }
    CHECK(mvg_handle_hit(3.0f, -4.0f, pro, rad) == MVG_CENTRE);
    CHECK(mvg_handle_hit(-70.0f, 60.0f, pro, rad) == MVG_NONE);
    CHECK(mvg_dir(MVG_RETRO, pro, rad).x == -pro.x && mvg_dir(MVG_RIN, pro, rad).y == -rad.y);
}

TEST(maptouch_pull) {
    Vec2f pro = v2f(1.0f, 0.0f), rad = v2f(0.0f, -1.0f);
    double p = 0.0, r = 0.0;
    CHECK(mvg_pull(MVG_PRO, 20.0f, 0.0f, pro, rad) == 20.0f);
    CHECK(mvg_pull(MVG_RETRO, 20.0f, 0.0f, pro, rad) == -20.0f);
    CHECK(mvg_pull(MVG_ROUT, 0.0f, -30.0f, pro, rad) == 30.0f);
    CHECK(mvg_pull(MVG_PRO, 900.0f, 0.0f, pro, rad) == MVG_PULL_MAX);
    CHECK(mvg_pull(MVG_PRO, -900.0f, 0.0f, pro, rad) == -MVG_PUSH_MAX);
    CHECK(mvg_rate(0.0f) == 0.0 && mvg_rate(3.0f) == 0.0);      // a resting finger does nothing
    CHECK(mvg_rate(10.0f) > 0.0 && mvg_rate(10.0f) < 1.0);      // fine near the handle
    CHECK(mvg_rate(30.0f) > 3.0 * mvg_rate(15.0f));             // grows with the pull
    CHECK(mvg_rate(MVG_PULL_MAX) > 200.0 && mvg_rate(MVG_PULL_MAX) < 2000.0);
    CHECK(mvg_rate(-15.0f) == -mvg_rate(15.0f));
    mvg_add(MVG_PRO, 5.0, &p, &r);   CHECK(p == 5.0 && r == 0.0);
    mvg_add(MVG_RETRO, 2.0, &p, &r); CHECK(p == 3.0 && r == 0.0);
    mvg_add(MVG_ROUT, 4.0, &p, &r);  CHECK(p == 3.0 && r == 4.0);
    mvg_add(MVG_RIN, 6.0, &p, &r);   CHECK(p == 3.0 && r == -2.0);
    mvg_add(MVG_DEL, 6.0, &p, &r);   CHECK(p == 3.0 && r == -2.0);
}

TEST(maptouch_popup_on_screen) {
    int x, y;
    for (x = -20; x < 350; x += 10)
        for (y = -20; y < 260; y += 10) {
            Vec2f b = mvg_popup_at((float)x, (float)y, 108.0f, 60.0f, 320.0f, 215.0f);
            CHECK(b.x >= 2.0f && b.x + 108.0f <= 318.0f && b.y >= 2.0f && b.y + 60.0f <= 215.0f);
            if (x >= 0 && x < 320)     // never over the point itself
                CHECK(!((float)x >= b.x && (float)x < b.x + 108.0f && (float)y >= b.y && (float)y < b.y + 60.0f));
        }
}

TEST(maptouch_zoom_limits) {
    CHECK(mv_scale_clamp(1e-12) == MV_SCALE_MIN);
    CHECK(mv_scale_clamp(1e9) == MV_SCALE_TOP);
    CHECK(mv_scale_clamp(0.25) == 0.25);
    CHECK(MV_SCALE_TOP >= 8.0);            // right up to the craft: a 10 m rocket is 80 px
    CHECK(MV_SCALE_TOP * 6.4e6 < 2e9);     // ... and still exact in doubles
}

// Zoomed in on a planet's middle the view slides out to its ground, never into plain rock.
TEST(maptouch_keep_ground) {
    double R = 6.0e5, s;
    for (s = 1e-5; s < MV_SCALE_TOP; s *= 1.7) {
        Vec2d c = mvg_keep_ground(v2d(0.0, 0.0), R, s, v2d(3.0, 4.0));
        double up = (R - v2d_len(c)) * s;
        CHECK_MSG(up <= MV_GROUND_PX + 0.01, "scale %g surface %.1f px up", s, up);
        if (v2d_len(c) > 0.0) CHECK_NEAR(c.x / v2d_len(c), 0.6, 1e-9);
        c = mvg_keep_ground(v2d(-R * 0.5, 0.0), R, s, v2d(3.0, 4.0));   // straight out
        CHECK(c.x < 0.0 && c.y == 0.0);
        c = mvg_keep_ground(v2d(0.0, R + 50.0), R, s, v2d(3.0, 4.0));   // above it: left alone
        CHECK(c.x == 0.0 && c.y == R + 50.0);
    }
}

// TIME WARP HERE: any distance, 1/60 s steps: ends within a step at normal speed of the
// target, never past it while warping, and gets there quickly.
TEST(maptouch_warp_stops_at_point) {
    static const double far_[] = { 0.3, 2.0, 37.0, 900.0, 12345.0, 4.0e5, 6.0e6, 3.0e8 };
    int k;
    for (k = 0; k < 8; k++) {
        double t = 0.0, to = far_[k];
        int steps = 0, last = 0;
        while (t < to && steps < 2000000) {
            last = mvg_warp_level(to - t, world_warp_levels, world_warp_count);
            t += (double)world_warp_levels[last] / 60.0;
            steps++;
            if (last > 0) CHECK(t < to);
        }
        CHECK(last == 0);
        CHECK_MSG(t - to < 0.02, "%g s: overshoot %.3f", to, t - to);
        CHECK_MSG(steps < 60 + 60 * 12 + (int)(to / 100000.0 * 60.0 * 1.1), "%g s: %d steps", to, steps);
    }
}

TEST(maptouch_ship_lock) {
    int lock = 0;
    CHECK(mvg_ship_keys(1, 0xffffu, 0u) == 0u);              // map open: nothing
    CHECK(mvg_ship_keys(0, 0x0fu, 0x03u) == 0x0cu);          // held since the map: ignored
    CHECK(mvg_ship_keys(0, 0x0fu, 0u) == 0x0fu);
    CHECK(mvg_ship_pad(1, 0.9f, 0.0f, &lock, 0.9f) == 0.0f);
    CHECK(mvg_ship_pad(0, 0.9f, 0.0f, &lock, 0.9f) == 0.0f); // closed with the pad still pushed
    CHECK(mvg_ship_pad(0, 0.1f, 0.5f, &lock, 0.5f) == 0.0f);
    CHECK(mvg_ship_pad(0, 0.0f, 0.1f, &lock, 0.0f) == 0.0f); // let go
    CHECK(mvg_ship_pad(0, 0.8f, 0.0f, &lock, 0.8f) == 0.8f); // works again
}
