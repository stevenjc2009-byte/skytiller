// test_mapclip.c - the map's orbit lines never go into the planet (game/mapview_clip.h and the cut in
// mapview_geom.h's mv_walk). Also writes before/after pictures of a low suborbital arc to build/.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "../source/game/mapview_clip.h"
#include "../source/game/mapview_geom.h"
#include "../source/sim/bodies.h"

#define EPS 1e-6

static Vec2d lerp2(Vec2d a, Vec2d b, double t) { return v2d(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

TEST(mapclip_clamp_point) {
    Vec2d p = mvc_clamp_point(v2d(3.0, 4.0), 10.0);   // inside: onto the radius, same ray
    CHECK_NEAR(v2d_len(p), 10.0, 1e-12);
    CHECK_NEAR(p.x / p.y, 3.0 / 4.0, 1e-12);
    p = mvc_clamp_point(v2d(-30.0, 40.0), 10.0);      // outside: unchanged
    CHECK(p.x == -30.0 && p.y == 40.0);
    p = mvc_clamp_point(v2d(0.0, -10.0), 10.0);       // exactly on it: unchanged
    CHECK(p.x == 0.0 && p.y == -10.0);
    p = mvc_clamp_point(v2d(0.0, 0.0), 10.0);         // the centre has no ray: still on the radius
    CHECK_NEAR(v2d_len(p), 10.0, 1e-12);
    p = mvc_clamp_point(v2d(1.0, 2.0), 0.0);          // no ground: unchanged
    CHECK(p.x == 1.0 && p.y == 2.0);
}

TEST(mapclip_cut_segment) {
    double t[4], R = 100.0;
    Vec2d a, b;
    int n;
    a = v2d(60.0, 0.0); b = v2d(300.0, 0.0);   // starts under the ground: cut where it comes out
    n = mvc_cut_segment(a, b, R, t);
    CHECK(n == 1);
    CHECK_NEAR(v2d_len(lerp2(a, b, t[0])), R, EPS);
    CHECK(t[1] == 1.0);
    n = mvc_cut_segment(b, a, R, t);           // the other way: cut where it goes in
    CHECK(n == 1);
    CHECK(t[0] == 0.0);
    CHECK_NEAR(v2d_len(lerp2(b, a, t[1])), R, EPS);
    n = mvc_cut_segment(v2d(10.0, 0.0), v2d(0.0, 50.0), R, t);   // all of it under
    CHECK(n == 0);
    n = mvc_cut_segment(v2d(-300.0, 20.0), v2d(300.0, 20.0), R, t);   // both ends out, through the planet
    CHECK(n == 2);
    CHECK_NEAR(v2d_len(lerp2(v2d(-300.0, 20.0), v2d(300.0, 20.0), t[1])), R, EPS);
    CHECK_NEAR(v2d_len(lerp2(v2d(-300.0, 20.0), v2d(300.0, 20.0), t[2])), R, EPS);
    CHECK(t[0] == 0.0 && t[3] == 1.0 && t[1] < t[2]);
    n = mvc_cut_segment(v2d(-300.0, 150.0), v2d(300.0, 150.0), R, t);   // passes above: all kept
    CHECK(n == 1 && t[0] == 0.0 && t[1] == 1.0);
    n = mvc_cut_segment(v2d(-300.0, 100.0), v2d(300.0, 100.0), R, t);   // only touches: kept
    CHECK(n == 1 && t[0] == 0.0 && t[1] == 1.0);
}

// A bumpy test ground: 1000 m hills.
static double hills(void *u, double ang) { (void)u; return 1000.0 * sin(7.0 * ang); }
static double ground_g(Vec2d p, double R) { return v2d_len(p) - R - hills(NULL, atan2(p.y, p.x)); }

TEST(mapclip_cut_surf) {
    double t[2 * MVC_MAXP], R = 100000.0;
    Vec2d a = v2d(0.0, 90000.0), b = v2d(80000.0, 120000.0);
    int n, i;
    n = mvc_cut_surf(a, b, R, 5000.0, hills, NULL, t);   // out of the ground, kept ends sit on it
    CHECK(n >= 1);
    for (i = 0; i < n; i++) {
        Vec2d p = lerp2(a, b, t[2 * i]), q = lerp2(a, b, t[2 * i + 1]);
        if (t[2 * i] > 0.0) CHECK_NEAR(ground_g(p, R), 0.0, 1e-3);
        if (t[2 * i + 1] < 1.0) CHECK_NEAR(ground_g(q, R), 0.0, 1e-3);
        CHECK(ground_g(lerp2(p, q, 0.5), R) > -2000.0);
    }
    CHECK(t[0] > 0.0);                                      // the start was under the ground
    n = mvc_cut_surf(v2d(-20000.0, 20000.0), v2d(20000.0, -20000.0), R, 5000.0, hills, NULL, t);
    CHECK(n == 0);                                          // deep inside the planet
    n = mvc_cut_surf(v2d(-200000.0, 150000.0), v2d(200000.0, 150000.0), R, 5000.0, hills, NULL, t);
    CHECK(n == 1 && t[0] == 0.0 && t[1] == 1.0);            // far above
    // between the hills and the plain circle: a piece the circle at R keeps may still be under a hill top
    {
        double ang = SKY_PI / 14.0;   // sin(7 ang) = 1: hill top 1000 m
        Vec2d c = v2d(cos(ang), sin(ang));
        Vec2d p0 = v2d_scale(c, R - 300.0), p1 = v2d_scale(c, R + 500.0);   // radial up through the top
        n = mvc_cut_surf(p0, p1, R, 5000.0, hills, NULL, t);
        CHECK(n == 0);   // still under the 1000 m hill: nothing drawn
        p1 = v2d_scale(c, R + 2500.0);
        n = mvc_cut_surf(p0, p1, R, 5000.0, hills, NULL, t);
        CHECK(n == 1);
        CHECK_NEAR(v2d_len(lerp2(p0, p1, t[0])), R + 1000.0, 1e-2);   // starts on the hill top
    }
}

// ---------- the walker ----------

typedef struct { double ox, oy, sc, minR, lo; int n, under, straddle; } Cap;

static void cap_emit(void *u, double x1, double y1, double x2, double y2, double c1, double c2) {
    Cap *k = (Cap *)u;
    double r1 = hypot((x1 - k->ox) / k->sc, (k->oy - y1) / k->sc), r2 = hypot((x2 - k->ox) / k->sc, (k->oy - y2) / k->sc);
    (void)c1; (void)c2;
    k->n++;
    if (r1 < k->lo) k->lo = r1;
    if (r2 < k->lo) k->lo = r2;
    if (r1 < k->minR * (1.0 - 1e-9) || r2 < k->minR * (1.0 - 1e-9)) k->under++;
}

static int low_orbit(Orbit *o, double rpFrac, double speedFrac) {
    double gm = g_bodies[BODY_EARTH].gm, R = g_bodies[BODY_EARTH].radius, r = 1.02 * R;
    // fired along the ground at speedFrac of circular speed: the periapsis is under the ground
    return orbit_from_state(o, BODY_EARTH, gm, v2d(r * rpFrac, r * sqrt(1.0 - rpFrac * rpFrac)),
                            v2d(-sqrt(gm / r) * speedFrac * sqrt(1.0 - rpFrac * rpFrac), sqrt(gm / r) * speedFrac * rpFrac), 0.0) == 0;
}

// Every piece the map draws for a suborbital arc ends on or above the surface, at every zoom.
TEST(mapclip_walk_never_under_ground) {
    static Vec2d buf[129];
    Orbit o;
    MvPath p;
    double R, zs[4] = { 0.4, 3.0, 40.0, 900.0 };
    int z;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    CHECK(low_orbit(&o, 0.8, 0.7) && o.rp < R);
    CHECK(mvg_path_full(&p, &o, g_bodies[BODY_EARTH].soi, buf, 129) == 129);
    for (z = 0; z < 4; z++) {
        MvWin v;
        Cap c;
        v.sc = zs[z] * 100.0 / R;      // planet radius = 100 * zs px
        {   // the ground crossing in the middle of the screen
            double lo = 3.14159265358979, hi = 0.0;   // the arc only clears the ground around the apoapsis
            Vec2d q;
            int it;
            for (it = 0; it < 60; it++) {
                double mid = 0.5 * (lo + hi);
                if (v2d_len(orbit_pos_at_true(&o, mid)) >= R) lo = mid; else hi = mid;
            }
            q = orbit_pos_at_true(&o, lo);
            v.ox = 160.0 - q.x * v.sc; v.oy = 120.0 + q.y * v.sc; v.w = 320.0; v.h = 240.0;
        }
        memset(&c, 0, sizeof c);
        c.ox = v.ox; c.oy = v.oy; c.sc = v.sc; c.minR = R; c.lo = 1e300;
        mv_walk(&p, &o, 0.0, &v, R, cap_emit, &c);
        CHECK_MSG(c.n > 0, "zoom %d: nothing drawn", z);
        CHECK_MSG(c.under == 0, "zoom %d: %d pieces end under the ground (lowest %.6f R)", z, c.under, c.lo / R);
    }
}

// A piece whose two ends are both above ground but goes through the planet is cut in two.
static int s_pieces;
static void count_emit(void *u, double x1, double y1, double x2, double y2, double c1, double c2) {
    (void)u; (void)x1; (void)y1; (void)x2; (void)y2; (void)c1; (void)c2;
    s_pieces++;
}

TEST(mapclip_emit_cut_through) {
    MvWin v = { 160.0, 120.0, 1.0, 320.0, 240.0 };
    s_pieces = 0;
    mvg_emit_cut(&v, 50.0, count_emit, NULL, v2d(-100.0, 10.0), v2d(100.0, 10.0), 0.0, 1.0);
    CHECK(s_pieces == 2);
    s_pieces = 0;
    mvg_emit_cut(&v, 0.0, count_emit, NULL, v2d(-100.0, 10.0), v2d(100.0, 10.0), 0.0, 1.0);
    CHECK(s_pieces == 1);
}

// ---------- before / after pictures (build/laned_orbit_*.ppm) ----------

#define PW 320
#define PH 240
static unsigned char s_img[PH][PW][3];

static void pset(int x, int y, int r, int g, int b) {
    if (x < 0 || y < 0 || x >= PW || y >= PH) return;
    s_img[y][x][0] = (unsigned char)r; s_img[y][x][1] = (unsigned char)g; s_img[y][x][2] = (unsigned char)b;
}

static void pline(double x1, double y1, double x2, double y2) {
    double l = hypot(x2 - x1, y2 - y1);
    int i, n = (int)(l * 2.0) + 1;
    for (i = 0; i <= n; i++) pset((int)floor(x1 + (x2 - x1) * i / n), (int)floor(y1 + (y2 - y1) * i / n), 255, 255, 255);
}

typedef struct { double ox, oy, sc, R; int mode; } Pic;   // mode 0 = the old rule, 1 = cut at the circle, 2 = at the hills

static double pic_hills(void *u, double ang) { (void)u; return 0.004 * g_bodies[BODY_EARTH].radius * sin(60.0 * ang); }

static void pic_emit(void *u, double x1, double y1, double x2, double y2, double c1, double c2) {
    const Pic *k = (const Pic *)u;
    (void)c1; (void)c2;
    if (k->mode == 0) {   // the old rule: only pieces with BOTH ends under the circle were left out
        double r1 = hypot(x1 - k->ox, y1 - k->oy), r2 = hypot(x2 - k->ox, y2 - k->oy), R = k->R * k->sc;
        if (r1 < R && r2 < R) return;
    }
    if (k->mode == 2) {
        double t[2 * MVC_MAXP];
        Vec2d a = v2d((x1 - k->ox) / k->sc, (k->oy - y1) / k->sc), b = v2d((x2 - k->ox) / k->sc, (k->oy - y2) / k->sc);
        int n = mvc_cut_surf(a, b, k->R, 0.02 * k->R, pic_hills, NULL, t), i;
        for (i = 0; i < n; i++)
            pline(x1 + (x2 - x1) * t[2 * i], y1 + (y2 - y1) * t[2 * i], x1 + (x2 - x1) * t[2 * i + 1], y1 + (y2 - y1) * t[2 * i + 1]);
        return;
    }
    pline(x1, y1, x2, y2);
}

static void pic_draw(const char *name, int mode, int hills, const Orbit *o, const MvPath *p, double R, double sc) {
    Pic k;
    MvWin v;
    FILE *f;
    int x, y;
    memset(s_img, 0, sizeof s_img);
    {   // where the orbit comes up out of the ground in the middle of the picture
        Vec2d q = mvg_at(o, mvg_chi_radius(o, R));
        v.sc = sc; v.w = PW; v.h = PH;
        v.ox = 160.0 - q.x * sc;
        v.oy = 120.0 + q.y * sc;
    }
    for (y = 0; y < PH; y++)
        for (x = 0; x < PW; x++) {
            double rx = ((double)x + 0.5 - v.ox) / sc, ry = (v.oy - (double)y - 0.5) / sc;
            double g = hills ? pic_hills(NULL, atan2(ry, rx)) : 0.0;
            if (hypot(rx, ry) < R + g) pset(x, y, 40, 90, 40);
        }
    k.ox = v.ox; k.oy = v.oy; k.sc = sc; k.R = R; k.mode = mode;
    mv_walk(p, o, 0.0, &v, mode == 1 ? R : 0.0, pic_emit, &k);
    f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", PW, PH);
    fwrite(s_img, 1, sizeof s_img, f);
    fclose(f);
}

TEST(mapclip_pictures) {
    static Vec2d buf[129];
    Orbit o;
    MvPath p;
    double R;
    bodies_init();
    R = g_bodies[BODY_EARTH].radius;
    CHECK(low_orbit(&o, 0.85, 0.75) && o.rp < R);
    CHECK(mvg_path_full(&p, &o, g_bodies[BODY_EARTH].soi, buf, 129) == 129);
    pic_draw("build/laned_orbit_before.ppm", 0, 0, &o, &p, R, 2500.0 / R);   // old rule, plain ground
    pic_draw("build/laned_orbit_after.ppm", 1, 0, &o, &p, R, 2500.0 / R);    // cut at the circle
    pic_draw("build/laned_orbit_hills_before.ppm", 1, 1, &o, &p, R, 2500.0 / R);   // circle cut over hilly ground
    pic_draw("build/laned_orbit_hills_after.ppm", 2, 1, &o, &p, R, 2500.0 / R);
}
