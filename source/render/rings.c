// rings.c - draws a planet's rings (3DS only). See rings.h.
#include "rings.h"

static RingMesh s_m;

void rings_draw(const PdView *v, int body, Vec2d rel, Vec2d sun, int front) {
    static Vec2f s_p[2][RING_MAX_R];
    static uint32_t s_c[2][RING_MAX_R];
    Vec2f *p0 = s_p[0], *p1 = s_p[1], o = pd_proj(v, rel);
    uint32_t *c0 = s_c[0], *c1 = s_c[1];
    float hide = 0.97f * (float)(g_bodies[body].radius * (double)v->cam->scale);
    int i, j, e, last = -2;
    ring_mesh(v, body, rel, front, &s_m);
    hide *= hide;
    for (i = 0; i < s_m.na; i++) {
        double a = s_m.a0 + s_m.da * (double)s_m.seg[i];
        // the far corners of the step before are the near ones of this one
        if (s_m.seg[i] != last + 1) ring_row(v, body, rel, sun, &s_m, a, p0, c0);
        ring_row(v, body, rel, sun, &s_m, a + s_m.da, p1, c1);
        last = s_m.seg[i];
        for (j = 1; j < s_m.nr; j++) {
            Vec2f q[4] = { p0[j - 1], p0[j], p1[j], p1[j - 1] };
            float x0 = q[0].x, x1 = x0, y0 = q[0].y, y1 = y0, d = 0.0f;
            if (s_m.al[j - 1] + s_m.al[j] < 0.008f) continue;
            for (e = 0; e < 4; e++) {
                float dx = q[e].x - o.x, dy = q[e].y - o.y, d2 = dx * dx + dy * dy;
                if (q[e].x < x0) x0 = q[e].x;
                if (q[e].x > x1) x1 = q[e].x;
                if (q[e].y < y0) y0 = q[e].y;
                if (q[e].y > y1) y1 = q[e].y;
                if (d2 > d) d = d2;
            }
            if (x1 < 0.0f || x0 > v->sw || y1 < 0.0f || y0 > v->sh) continue;
            if (!front && d < hide) continue;   // the planet is drawn over it
            pd_quad(q[0], c0[j - 1], q[1], c0[j], q[2], c1[j], q[3], c1[j - 1]);
        }
        { Vec2f *t = p0; p0 = p1; p1 = t; }
        { uint32_t *t = c0; c0 = c1; c1 = t; }
    }
}
