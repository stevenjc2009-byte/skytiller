// rings_geom.c - where a planet's rings are and what they look like (no citro2d; host-tested).
// See rings.h.
#include <math.h>
#include "rings.h"
#include "../core/mathx.h"

#define SQ(a) ((a) * (a))

// Saturn's rings at the game's 1 / 20 scale, in planet radii: the faint C ring, the bright
// B ring, the dark Cassini gap, the A ring.
static const struct { float x, a; } k_stop[] = {
    { 1.28f, 0.0f }, { 1.30f, 0.14f }, { 1.565f, 0.30f }, { 1.585f, 0.78f }, { 1.70f, 0.94f },
    { 1.80f, 0.80f }, { 1.90f, 0.96f }, { 2.01f, 0.90f }, { 2.022f, 0.06f }, { 2.092f, 0.08f },
    { 2.104f, 0.68f }, { 2.20f, 0.76f }, { 2.33f, 0.60f }, { 2.349f, 0.0f },
};
#define NSTOP ((int)(sizeof k_stop / sizeof k_stop[0]))
#define X_IN 1.28
#define X_OUT 2.349
#define CELL0 24.0               // ringlets: cells per planet radius, first level; each level halves them
#define CELL_LV 6
#define CELL_PX 20.0             // smallest cell worth showing
#define FADE_MIN 0.22f           // close up the rings thin out so the planet and the stars show through

double rings_outer(int body) { return body == BODY_SATURN ? X_OUT * g_bodies[body].radius : 0.0; }

double rings_margin(int body) {
    double o = rings_outer(body);
    return o > 0.0 ? o - g_bodies[body].radius : 0.0;
}

float ring_alpha(double x) {
    int i;
    if (x <= X_IN || x >= X_OUT) return 0.0f;
    for (i = 1; i < NSTOP - 1 && x > (double)k_stop[i].x; i++) {}
    return k_stop[i - 1].a + (k_stop[i].a - k_stop[i - 1].a) *
           (float)((x - (double)k_stop[i - 1].x) / (double)(k_stop[i].x - k_stop[i - 1].x));
}

PdCol ring_col(double x) {
    static const PdCol c = { 138.0f, 118.0f, 92.0f }, b = { 236.0f, 216.0f, 172.0f }, a = { 206.0f, 190.0f, 158.0f };
    if (x < 1.60) return pd_mix(c, b, (float)smoothstepd(1.555, 1.60, x));
    return pd_mix(b, a, (float)smoothstepd(2.01, 2.10, x));
}

// Brightness change of the ringlets at x: each level shows only once its cells are big enough.
static float ringlets(int body, double x, double rpx) {
    float sum = 0.0f;
    for (int l = 0; l < CELL_LV; l++) {
        double cells = CELL0 * ldexp(1.0, l), u = x * cells, f;
        float w = 0.0f, amp = l < 3 ? 0.16f : 0.11f;
        if (rpx / cells > CELL_PX) w = (float)smoothstepd(CELL_PX, 1.8 * CELL_PX, rpx / cells);
        int i = (int)floor(u);
        if (w <= 0.0f) break;
        f = u - (double)i;
        sum += w * amp * (float)lerpd(hash_signed(hash32_2(g_bodies[body].seed, (uint32_t)(i * 8 + l))),
                                       hash_signed(hash32_2(g_bodies[body].seed, (uint32_t)((i + 1) * 8 + l))), f);
    }
    return sum;
}

// Nearest point of the segment p-q to the origin.
static double seg_dist(Vec2d p, Vec2d q) {
    Vec2d d = v2d_sub(q, p);
    double l2 = v2d_len2(d), t = l2 > 0.0 ? clampd(-v2d_dot(p, d) / l2, 0.0, 1.0) : 0.0;
    return v2d_len(v2d_add(p, v2d_scale(d, t)));
}

// The stops: the profile's own, plus the ringlet cells that are big enough to see.
static void add_stops(int body, double R, double rpx, double r0, double r1, RingMesh *m) {
    double x[RING_MAX_R];
    int n = 0, i, l, k;
    x[n++] = r0 / R;
    for (i = 1; i < NSTOP - 1; i++) {
        double s = (double)k_stop[i].x;
        if (rpx < 24.0 && (i == 4 || i == 5 || i == 6 || i == 11)) continue;   // tiny: the plain rings
        if (s * R > r0 && s * R < r1) x[n++] = s;
    }
    for (l = CELL_LV - 1; l >= 0; l--) {
        double cells = CELL0 * ldexp(1.0, l);
        if (rpx / cells <= CELL_PX) continue;
        for (k = (int)ceil(r0 / R * cells); (double)k < r1 / R * cells && n < RING_MAX_R - 1; k++)
            x[n++] = (double)k / cells;   // the finest level in view holds the coarser ones' places too
        break;
    }
    x[n++] = r1 / R;
    for (i = 1; i < n; i++) {             // in order, no twins
        double t = x[i];
        for (k = i; k > 0 && x[k - 1] > t; k--) x[k] = x[k - 1];
        x[k] = t;
    }
    m->nr = 0;
    for (i = 0; i < n; i++) {
        float fade = 1.0f - (1.0f - FADE_MIN) * (float)smoothstepd(1500.0, 40000.0, rpx), g;
        if (m->nr > 0 && (x[i] - m->rr[m->nr - 1] / R) < 1e-9) continue;
        g = 1.0f + ringlets(body, x[i], rpx);
        m->rr[m->nr] = x[i] * R;
        m->al[m->nr] = clampf(ring_alpha(x[i]) * (0.5f + 0.5f * g) * fade, 0.0f, 1.0f);
        m->col[m->nr] = pd_mul(ring_col(x[i]), g);
        m->nr++;
    }
}

void ring_mesh(const PdView *v, int body, Vec2d rel, int front, RingMesh *m) {
    const Camera *cam = v->cam;
    double R = g_bodies[body].radius, rpx = R * (double)cam->scale, inv = 1.0 / (double)cam->scale;
    double r0 = X_IN * R, r1 = X_OUT * R, far = 0.0, near, lo = 0.0, hi = 0.0, mid = 0.0, h0 = front ? -SKY_PI : 0.0;
    Vec2f o = pd_proj(v, rel);
    Vec2d c[4];
    int i, n, s, full;
    m->na = m->nr = 0;
    if (rings_outer(body) <= 0.0 || rpx < 2.0) return;
    // The screen's corners in the rings' own plane (un-squashed, planet at the middle).
    for (i = 0; i < 4; i++) {
        double x = (double)(((i == 1 || i == 2) ? v->sw + 2.0f : -2.0f) - cam->cx) * inv;
        double y = (double)(cam->cy - (i >= 2 ? v->sh + 2.0f : -2.0f)) * inv, d;
        c[i] = v2d(x * v->cs + y * v->sn - rel.x, (-x * v->sn + y * v->cs - rel.y) / RING_TILT);
        d = v2d_len(c[i]);
        if (d > far) far = d;
    }
    full = o.x > -2.0f && o.x < v->sw + 2.0f && o.y > -2.0f && o.y < v->sh + 2.0f;
    near = full ? 0.0 : 1e300;
    if (!full) {
        mid = atan2(c[0].y + c[1].y + c[2].y + c[3].y, c[0].x + c[1].x + c[2].x + c[3].x);
        for (i = 0; i < 4; i++) {
            double d = seg_dist(c[i], c[(i + 1) & 3]), a = atan2(c[i].y, c[i].x) - mid;
            if (d < near) near = d;
            a -= SKY_TAU * floor(a / SKY_TAU + 0.5);
            if (a < lo) lo = a;
            if (a > hi) hi = a;
        }
    } else { lo = -SKY_PI; hi = SKY_PI; }
    if (near > r0) r0 = near;
    if (far < r1) r1 = far;
    if (r0 >= r1) return;
    // Steps around: the chords stay within a pixel of the round edge, and none is longer
    // than 2000 px (the GPU's numbers get coarse far off the screen).
    n = (int)ceil(SKY_PI * fmax(sqrt(fmax(r1 / inv, 6.0) / 6.0), fmin(r1 / inv / 2000.0, 1e8)));
    n += n & 1;
    if (n < 8) n = 8;
    if (n > 1 << 20) n = 1 << 20;
    m->da = SKY_PI / n;
    m->a0 = h0;
    for (s = -1; s <= 1; s++) {
        double a = fmax(mid + lo, h0 + SKY_TAU * s), b = fmin(mid + hi, h0 + SKY_PI + SKY_TAU * s);
        int k0, k1, k, j;
        if (a >= b) continue;
        k0 = (int)floor((a - h0 - SKY_TAU * s) / m->da);
        k1 = (int)ceil((b - h0 - SKY_TAU * s) / m->da);
        if (k0 < 0) k0 = 0;
        if (k1 > n) k1 = n;
        for (k = k0; k < k1 && m->na < RING_MAX_A; k++) {
            for (j = 0; j < m->na && m->seg[j] != k; j++) {}
            if (j == m->na) m->seg[m->na++] = k;
        }
    }
    if (m->na) add_stops(body, R, rpx, r0, r1, m);
}

void ring_row(const PdView *v, int body, Vec2d rel, Vec2d sun, const RingMesh *m, double a, Vec2f *p, uint32_t *col) {
    // A row is a straight line outward on the screen; in doubles, as the planet may be 1e8 px away.
    double s = (double)v->cam->scale, ca = cos(a), sa = sin(a) * RING_TILT;
    double ox = (double)v->cam->cx + (rel.x * v->cs - rel.y * v->sn) * s, dx = (ca * v->cs - sa * v->sn) * s;
    double oy = (double)v->cam->cy - (rel.x * v->sn + rel.y * v->cs) * s, dy = -(ca * v->sn + sa * v->cs) * s;
    double along = ca * sun.x + sa * sun.y, clear = 1.07 * g_bodies[body].radius;
    int j;
    for (j = 0; j < m->nr; j++) {
        double r = m->rr[j];
        p[j] = v2f((float)(ox + r * dx), (float)(oy + r * dy));
        if (along >= 0.0 || SQ(r) * (1.0 - SQ(along)) >= SQ(clear)) col[j] = pd_u32(m->col[j], m->al[j]);
        else col[j] = pd_u32(pd_mul(m->col[j], ring_lit(body, a, r, sun)), m->al[j]);
    }
}

Vec2d ring_point(Vec2d rel, double a, double r) {
    return v2d(rel.x + r * cos(a), rel.y + r * sin(a) * RING_TILT);
}

float ring_lit(int body, double a, double r, Vec2d sun) {
    double R = g_bodies[body].radius, along = r * (cos(a) * sun.x + sin(a) * RING_TILT * sun.y);
    double off = sqrt(fmax(SQ(r) - SQ(along), 0.0));   // distance from the line to the Sun
    if (along >= 0.0) return 1.0f;
    return 0.22f + 0.78f * (float)smoothstepd(0.93 * R, 1.07 * R, off);
}
