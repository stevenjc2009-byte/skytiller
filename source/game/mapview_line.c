// mapview_line.c - the map's lines: orbits and circles, smooth at every zoom (the geometry is
// in mapview_geom.h). Everything is worked out in doubles and clipped to the screen before
// it becomes floats.
#include <math.h>
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"

// ground: 0 = a plain circle (cut in mv_walk); 1 = the real ground of `body` (hills, sea), cut here.
typedef struct { MvWin v; uint32_t col; int dash; int ground, body; double R; } LineCtx;

#define MV_TERRAIN_PX 140.0   // from this body radius in px the map draws the real ground (mapview_body.c)

static const MvWin k_screen = { 0.0, 0.0, 1.0, (double)MV_W, (double)MV_H };

static void put(const MvWin *v, double x1, double y1, double x2, double y2, uint32_t col) {
    if (mvg_clip(v, 3.0, &x1, &y1, &x2, &y2))
        draw_line((float)x1, (float)y1, (float)x2, (float)y2, 1.0f, col);
}

static void emit_piece(void *user, double x1, double y1, double x2, double y2, double c1, double c2) {
    const LineCtx *k = (const LineCtx *)user;
    double r, unit, dx = x2 - x1, dy = y2 - y1, t, a;
    int i;
    if (!k->dash) { put(&k->v, x1, y1, x2, y2, k->col); return; }
    // dashes sit at fixed places of the orbit (multiples of a chi step 4..8 px long)
    r = hypot(dx, dy);
    if (r < 1e-9 || !(c2 > c1)) return;
    unit = exp2(floor(log2(8.0 * (c2 - c1) / r)));
    {   // only the part on screen is cut into dashes
        double xa = x1, ya = y1, xb = x2, yb = y2, l = hypot(dx, dy);
        if (!mvg_clip(&k->v, 3.0, &xa, &ya, &xb, &yb)) return;
        if (l > 1e-9) {
            double ta = hypot(xa - x1, ya - y1) / l, tb = hypot(xb - x1, yb - y1) / l, c = c1;
            c1 = c + (c2 - c) * ta;
            c2 = c + (c2 - c) * tb;
        }
        x1 = xa; y1 = ya;
        dx = xb - xa; dy = yb - ya;
    }
    a = c1;
    for (i = 0; i < 80 && a < c2; i++) {
        double q = floor(a / unit + 1e-9), b = (q + 1.0) * unit;
        if (b > c2) b = c2;
        if (fmod(fabs(q), 2.0) < 0.5) {
            t = (a - c1) / (c2 - c1);
            r = (b - c1) / (c2 - c1);
            put(&k->v, x1 + dx * t, y1 + dy * t, x1 + dx * r, y1 + dy * r, k->col);
        }
        a = b;
    }
}

static double ground_h(void *u, double ang) { return terrain_surface(*(const int *)u, ang); }

// Zoomed in far enough to see the ground's hills, the line stops where it meets the ground itself.
static void emit(void *user, double x1, double y1, double x2, double y2, double c1, double c2) {
    const LineCtx *k = (const LineCtx *)user;
    double t[2 * MVC_MAXP], band = 3.0 * g_bodies[k->body].terrainAmp + 3000.0;
    Vec2d a, b;
    int n, i, body = k->body;
    if (!k->ground) { emit_piece(user, x1, y1, x2, y2, c1, c2); return; }
    a = v2d((x1 - k->v.ox) / k->v.sc, (k->v.oy - y1) / k->v.sc);
    b = v2d((x2 - k->v.ox) / k->v.sc, (k->v.oy - y2) / k->v.sc);
    n = mvc_cut_surf(a, b, k->R, band, ground_h, &body, t);
    for (i = 0; i < n; i++) {
        double t0 = t[2 * i], t1 = t[2 * i + 1];
        emit_piece(user, x1 + (x2 - x1) * t0, y1 + (y2 - y1) * t0, x1 + (x2 - x1) * t1, y1 + (y2 - y1) * t1,
                   c1 + (c2 - c1) * t0, c1 + (c2 - c1) * t1);
    }
}

void mv_win(const MvFrame *f, Vec2d centre, MvWin *v) {
    double sc = (double)f->sc;
    v->ox = (double)f->cam.cx + (centre.x - f->cam.pos.x) * sc;
    v->oy = (double)f->cam.cy - (centre.y - f->cam.pos.y) * sc;
    v->sc = sc;
    v->w = (double)MV_W;
    v->h = (double)MV_H;
}

void mv_conic(const MvFrame *f, Vec2d centre, const MvPath *p, const Orbit *cur, double slack, double minR,
              int dash, uint32_t col) {
    LineCtx k;
    MvPath q = *p;
    if (p->n < 2) return;
    mv_win(f, centre, &k.v);
    k.col = col;
    k.dash = dash;
    k.body = cur->body;
    k.R = minR;
    k.ground = minR * k.v.sc > MV_TERRAIN_PX && cur->body >= 0 && cur->body < BODY_COUNT && g_bodies[cur->body].hasSurface;
    if (slack > 0.0 && mvg_bound(cur) && mvg_bound(&p->o) && isfinite(p->o.ra) &&
        (p->c1 - p->c0) * sqrt(orbit__alpha(&p->o)) > SKY_TAU - 1e-9) {   // closed: the whole of cur
        q.c1 = SKY_PI / sqrt(orbit__alpha(cur));
        q.c0 = -q.c1;
    }
    mv_walk(&q, cur, slack, &k.v, k.ground ? 0.0 : minR, emit, &k);
}

void mv_ring(double cx, double cy, double r, uint32_t col) {
    double a0, a1, x = 0.0, y = 0.0;
    int n, i;
    if (r < 3.0) return;
    n = mvg_ring(&k_screen, cx, cy, r, &a0, &a1);
    for (i = 0; n > 0 && i <= n; i++) {
        double a = a0 + (a1 - a0) * (double)i / (double)n, nx = cx + cos(a) * r, ny = cy + sin(a) * r;
        if (i > 0) put(&k_screen, x, y, nx, ny, col);
        x = nx;
        y = ny;
    }
}
