// test_rings.c - Saturn's rings: shape, what is on screen at every zoom, far / near half,
// the planet's shadow, and that the mesh stays small.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "core/mathx.h"
#include "core/vec.h"
#include "render/rings_geom.c"

static RingMesh s_mesh;

static Camera cam_at(Vec2d pos, float scale, float rot) {
    Camera c;
    c.pos = pos; c.scale = scale; c.rot = rot; c.cx = 200.0f; c.cy = 120.0f;
    return c;
}

TEST(rings_only_saturn) {
    int b;
    for (b = 0; b < BODY_COUNT; b++) {
        CHECK((rings_outer(b) > 0.0) == (b == BODY_SATURN));
        CHECK(rings_margin(b) >= 0.0 && (rings_margin(b) > 0.0) == (b == BODY_SATURN));
    }
    CHECK_NEAR(rings_margin(BODY_SATURN) + g_bodies[BODY_SATURN].radius, rings_outer(BODY_SATURN), 1e-6);
    // the rings end well inside Titan's orbit and above Saturn's air
    CHECK(rings_outer(BODY_SATURN) < 0.2 * g_bodies[BODY_TITAN].orbitRadius);
    CHECK(X_IN * g_bodies[BODY_SATURN].radius > g_bodies[BODY_SATURN].radius + g_bodies[BODY_SATURN].atmoHeight);
}

// Bright ring, dark gap, outer ring; clear outside.
TEST(rings_profile) {
    CHECK(ring_alpha(1.0) == 0.0f && ring_alpha(1.27) == 0.0f && ring_alpha(2.36) == 0.0f && ring_alpha(5.0) == 0.0f);
    CHECK(ring_alpha(1.4) > 0.1f && ring_alpha(1.4) < 0.35f);
    CHECK(ring_alpha(1.75) > 0.8f);
    CHECK(ring_alpha(2.05) < 0.12f);
    CHECK(ring_alpha(2.15) > 0.6f);
    for (double x = 1.2; x < 2.4; x += 0.0001) {
        CHECK_MSG(ring_alpha(x) >= 0.0f && ring_alpha(x) <= 1.0f, "alpha %.4f at %.4f", (double)ring_alpha(x), x);
        CHECK_MSG(fabs((double)(ring_alpha(x + 0.0001) - ring_alpha(x))) < 0.02, "jump at %.4f", x);
    }
}

// Is ring point (a, r) inside a cell of the mesh?
static int covered(const RingMesh *m, double a, double r) {
    int i;
    if (m->na == 0 || r < m->rr[0] || r > m->rr[m->nr - 1]) return 0;
    for (i = 0; i < m->na; i++) {
        double d = a - (m->a0 + m->da * m->seg[i]);
        d -= SKY_TAU * floor(d / SKY_TAU);
        if (d <= m->da + 1e-12 || d > SKY_TAU - 1e-12) return 1;
    }
    return 0;
}

// Does rings.c draw this cell (its box touches the screen)?
static int on_screen(const PdView *v, Vec2d rel, const RingMesh *m, int i, int j) {
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    int k;
    for (k = 0; k < 4; k++) {
        Vec2f p = pd_proj(v, ring_point(rel, m->a0 + m->da * (m->seg[i] + (k & 1)), m->rr[j - (k >> 1)]));
        x0 = fminf(x0, p.x); x1 = fmaxf(x1, p.x);
        y0 = fminf(y0, p.y); y1 = fmaxf(y1, p.y);
    }
    return x1 >= 0.0f && x0 <= v->sw && y1 >= 0.0f && y0 <= v->sh;
}

// Every ring point on the screen is covered by exactly its own half, at every zoom, camera place
// and roll; no corner of the mesh is far off the screen; the lists never run out.
TEST(rings_cover_screen_any_zoom) {
    double R = g_bodies[BODY_SATURN].radius;
    unsigned k, seen = 0, tries = 0;
    int maxA = 0, maxR = 0, maxCells = 0;
    double farPx = 0.0, sag = 0.0;
    for (k = 0; k < 6000; k++) {
        uint32_t h = hash32_2(99u, k);
        double rpx = exp(lerpd(log(2.5), log(1.0e8), hash_unit(h)));
        float sc = (float)(rpx / R), rot = (float)(SKY_TAU * hash_unit(hash32_2(h, 1)));
        // look at a random ring point (or the planet), a little off centre
        double a = SKY_TAU * hash_unit(hash32_2(h, 2)), r = R * lerpd(1.0, 2.5, hash_unit(hash32_2(h, 3)));
        Vec2d at = ring_point(v2d(0.0, 0.0), a, r);
        Camera c;
        PdView v;
        RingMesh f, n;
        Vec2d rel;
        int i, j, s, cells = 0;
        if (k % 5 == 0) at = v2d(0.0, 0.0);
        c = cam_at(at, sc, rot);
        pd_view(&v, &c, 400.0f, 240.0f);
        rel = v2d_scale(at, -1.0);
        ring_mesh(&v, BODY_SATURN, rel, 0, &f);
        ring_mesh(&v, BODY_SATURN, rel, 1, &n);
        for (s = 0; s < 2; s++) {
            RingMesh *m = s ? &n : &f;
            CHECK_MSG(m->na < RING_MAX_A, "rpx %.0f: %d steps", rpx, m->na);
            CHECK_MSG(m->nr < RING_MAX_R, "rpx %.0f: %d stops", rpx, m->nr);
            if (m->na > maxA) maxA = m->na;
            if (m->nr > maxR) maxR = m->nr;
            for (i = 0; i < m->na; i++) {
                double mid = m->a0 + m->da * (m->seg[i] + 0.5);
                // far half: world y > 0, near half: y < 0
                CHECK_MSG(s ? sin(mid) < 0.0 : sin(mid) > 0.0, "half %d at angle %.4f", s, mid);
                if (m->nr) {   // how far the straight outer edge is from the round one
                    double e = m->rr[m->nr - 1], a1 = m->a0 + m->da * m->seg[i];
                    Vec2d q0 = ring_point(rel, a1, e), q1 = ring_point(rel, a1 + m->da, e), q = ring_point(rel, mid, e);
                    Vec2f p = pd_proj(&v, q);
                    double off = (double)sc * v2d_len(v2d_sub(q, v2d_scale(v2d_add(q0, q1), 0.5)));
                    if (p.x > 0.0f && p.x < 400.0f && p.y > 0.0f && p.y < 240.0f && off > sag) sag = off;
                }
                for (j = 0; j < m->nr; j++) {
                    Vec2f p = pd_proj(&v, ring_point(rel, m->a0 + m->da * m->seg[i], m->rr[j]));
                    double d = hypot((double)p.x - 200.0, (double)p.y - 120.0);
                    if (d > farPx) farPx = d;
                    if (j > 0) cells += on_screen(&v, rel, m, i, j);
                }
            }
            for (j = 1; j < m->nr; j++) CHECK(m->rr[j] > m->rr[j - 1]);
        }
        if (cells > maxCells) maxCells = cells;
        for (j = 0; j < 24; j++) {   // random ring points in view
            double wx = (hash_unit(hash32_2(h, (uint32_t)(10 + 2 * j))) - 0.5) * 400.0 / (double)sc;
            double wy = (hash_unit(hash32_2(h, (uint32_t)(11 + 2 * j))) - 0.5) * 240.0 / (double)sc;
            Vec2d w = v2d_add(at, v2d(wx * cos((double)rot) - wy * sin((double)rot), wx * sin((double)rot) + wy * cos((double)rot)));
            double ra = atan2(w.y / RING_TILT, w.x), rr = hypot(w.x, w.y / RING_TILT);
            tries++;
            if (rr < 1.281 * R || rr > 2.348 * R || fabs(w.y) < 1e-6 * R) continue;
            seen++;
            CHECK_MSG(covered(&f, ra, rr) == (w.y > 0.0) && covered(&n, ra, rr) == (w.y < 0.0),
                      "rpx %.0f angle %.4f r %.4f: far %d near %d", rpx, ra, rr / R, covered(&f, ra, rr), covered(&n, ra, rr));
        }
    }
    printf("  [rings] %u of %u points on the rings; most steps %d, stops %d, cells %d; farthest corner %.0f px; edge %.2f px off round\n",
           seen, tries, maxA, maxR, maxCells, farPx, sag);
    CHECK(sag < 2.0);
    CHECK(seen > 10000);
    CHECK(farPx < 4000.0);
    CHECK(maxCells < 900);   // both halves, what rings.c really draws
}

// Not drawn when nothing of them is on screen, or far too small.
TEST(rings_culled) {
    double R = g_bodies[BODY_SATURN].radius;
    Camera c = cam_at(v2d(0.0, 0.0), (float)(50.0 / R), 0.0f);
    PdView v;
    pd_view(&v, &c, 400.0f, 240.0f);
    ring_mesh(&v, BODY_SATURN, v2d(20.0 * R, 0.0), 0, &s_mesh);
    CHECK(s_mesh.na == 0);
    ring_mesh(&v, BODY_SATURN, v2d(0.0, 3.5 * R), 0, &s_mesh);   // the oval is flat: not in view above
    CHECK(s_mesh.na == 0);
    ring_mesh(&v, BODY_SATURN, v2d(0.0, 0.0), 0, &s_mesh);
    CHECK(s_mesh.na > 0);
    ring_mesh(&v, BODY_JUPITER, v2d(0.0, 0.0), 0, &s_mesh);
    CHECK(s_mesh.na == 0);
    c.scale = (float)(1.0 / R);
    pd_view(&v, &c, 400.0f, 240.0f);
    ring_mesh(&v, BODY_SATURN, v2d(0.0, 0.0), 0, &s_mesh);
    CHECK(s_mesh.na == 0);
}

// Looks: the same ring point keeps its brightness while zooming (nothing pops), and the rings
// are solid far off and see-through close up.
TEST(rings_zoom_smooth) {
    double R = g_bodies[BODY_SATURN].radius, rpx;
    float last = -1.0f, first = -1.0f, v = 0.0f;
    for (rpx = 30.0; rpx < 3.0e5; rpx *= 1.02) {
        Camera c = cam_at(v2d(1.75 * R, 0.0), (float)(rpx / R), 0.0f);
        PdView pv;
        int j;
        pd_view(&pv, &c, 400.0f, 240.0f);
        ring_mesh(&pv, BODY_SATURN, v2d(-1.75 * R, 0.0), 1, &s_mesh);
        CHECK(s_mesh.na > 0);
        for (j = 1; j < s_mesh.nr - 1 && s_mesh.rr[j] < 1.75 * R; j++) {}
        {
            float t = (float)((1.75 * R - s_mesh.rr[j - 1]) / (s_mesh.rr[j] - s_mesh.rr[j - 1]));
            v = s_mesh.al[j - 1] + (s_mesh.al[j] - s_mesh.al[j - 1]) * t;
        }
        if (last >= 0.0f) CHECK_MSG(fabs((double)(v - last)) < 0.03, "rpx %.0f: %.3f -> %.3f", rpx, (double)last, (double)v);
        if (first < 0.0f) first = v;
        last = v;
    }
    CHECK(first > 0.7f && last < 0.45f && last > 0.1f);
}

// The planet's shadow falls on the side away from the Sun, for every Sun angle, and only there.
TEST(rings_shadow_away_from_sun) {
    double R = g_bodies[BODY_SATURN].radius;
    int i, k;
    for (i = 0; i < 48; i++) {
        double sa = SKY_TAU * i / 48.0;
        Vec2d sun = v2d(cos(sa), sin(sa));
        int dark = 0;
        for (k = 0; k < 360; k++) {
            double a = SKY_TAU * k / 360.0;
            float l = ring_lit(BODY_SATURN, a, 1.75 * R, sun);
            Vec2d p = ring_point(v2d(0.0, 0.0), a, 1.75 * R);
            CHECK(l > 0.2f && l <= 1.0f);
            if (l < 0.5f) { dark++; CHECK_MSG(v2d_dot(p, sun) < 0.0, "sun %.2f: shadow on the lit side at %.2f", sa, a); }
            if (v2d_dot(p, sun) >= 0.0) CHECK(l == 1.0f);
        }
        if (fabs(sun.x) > 0.95) CHECK_MSG(dark > 15 && dark < 140, "sun %.2f: %d degrees in shadow", sa, dark);
    }
    CHECK(ring_lit(BODY_SATURN, SKY_PI, 1.75 * R, v2d(1.0, 0.0)) < 0.3f);
    CHECK(ring_lit(BODY_SATURN, 0.0, 1.75 * R, v2d(1.0, 0.0)) == 1.0f);
}

// The drawn rows land on the ring's own points (at every zoom, where it can be seen) and carry
// the shadow.
TEST(rings_row_places_and_shadow) {
    double R = g_bodies[BODY_SATURN].radius;
    unsigned k, pts = 0, dark = 0;
    for (k = 0; k < 2000; k++) {
        uint32_t h = hash32_2(7u, k), col[RING_MAX_R];
        double rpx = exp(lerpd(log(3.0), log(5.0e7), hash_unit(h))), a = SKY_TAU * hash_unit(hash32_2(h, 2));
        Vec2d at = ring_point(v2d(0.0, 0.0), a, R * lerpd(1.3, 2.3, hash_unit(hash32_2(h, 3)))), rel = v2d_scale(at, -1.0);
        Camera c = cam_at(at, (float)(rpx / R), (float)(SKY_TAU * hash_unit(hash32_2(h, 1))));
        double sa = SKY_TAU * hash_unit(hash32_2(h, 4));
        Vec2d sun = v2d(cos(sa), sin(sa));
        Vec2f p[RING_MAX_R];
        PdView v;
        int j;
        pd_view(&v, &c, 400.0f, 240.0f);
        ring_mesh(&v, BODY_SATURN, rel, sin(a) < 0.0, &s_mesh);
        ring_row(&v, BODY_SATURN, rel, sun, &s_mesh, a, p, col);
        for (j = 0; j < s_mesh.nr; j++) {
            Vec2f q = pd_proj(&v, ring_point(rel, a, s_mesh.rr[j]));
            float lit = ring_lit(BODY_SATURN, a, s_mesh.rr[j], sun);
            if (q.x < -50.0f || q.x > 450.0f || q.y < -50.0f || q.y > 290.0f) continue;
            pts++;
            dark += lit < 0.9f;
            CHECK_MSG(hypotf(p[j].x - q.x, p[j].y - q.y) < 0.1f, "rpx %.0f: %.2f px out", rpx, (double)hypotf(p[j].x - q.x, p[j].y - q.y));
            CHECK(col[j] == pd_u32(pd_mul(s_mesh.col[j], lit), s_mesh.al[j]));
        }
    }
    CHECK_MSG(pts > 5000 && dark > 100, "%u points, %u in the shadow", pts, dark);
}
