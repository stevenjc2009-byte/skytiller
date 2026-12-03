// mapview_body.c - the map's sky, planets and flags. Far away a planet is a lit disc; close
// up it is the same textured ground the flight view draws (render/planetdraw), cross-faded.
#include <math.h>
#include "mapview_int.h"
#include "../core/mathx.h"
#include "../gfx/draw.h"
#include "../render/planetdraw_int.h"
#include "../render/planettex.h"
#include "../render/rings.h"
#include "../sim/atmo.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"

uint32_t mv_shade(Rgb8 c, float k, int a) {
    float r = (float)c.r * k, g = (float)c.g * k, b = (float)c.b * k;
    return RGBA((int)clampf(r, 0.0f, 255.0f), (int)clampf(g, 0.0f, 255.0f),
                (int)clampf(b, 0.0f, 255.0f), a);
}

// The view as the air sees it: *skyT 0 = on the ground, 1 = space or zoomed far out; the
// return value is how much of the sky is bright daylight (0..1).
static float daylight(const MvFrame *f, float *skyT) {
    const Body *b = &g_bodies[g_map.focus];
    Vec2d up = v2d_sub(f->cam.pos, f->body[g_map.focus]), sun = v2d_sub(f->body[BODY_SUN], f->body[g_map.focus]);
    double reach = 0.5 * (double)MV_W / (double)f->sc, d = v2d_len(up);
    float near;
    *skyT = 1.0f;
    if (b->atmoHeight <= 0.0 || g_map.focus == BODY_SUN || d < 1.0) return 0.0f;
    near = 1.0f - (float)smoothstepd(0.05 * b->atmoHeight, 0.6 * b->atmoHeight, reach);
    *skyT = 1.0f - near * (1.0f - atmo_sky_t(g_map.focus, d - b->radius));
    return (1.0f - *skyT) * (1.0f - pd_sky_night(v2d_dot(up, sun) / (d * v2d_len(sun)), *skyT));
}

// The map's sky: stars, or the day sky when the view is down in the air.
void mv_draw_view_sky(const MvFrame *f) {
    const Body *b = &g_bodies[g_map.focus];
    float skyT, day = daylight(f, &skyT);
    if (day < 0.9f) mv_draw_sky(MV_W, MV_H);
    if (day > 0.01f)
        draw_rect(0.0f, 0.0f, MV_W, MV_H, mv_shade(b->skyLow, 1.0f, (int)(255.0 * smoothstepd(0.0, 0.9, (double)day))));
}

// Night-sky background with a fixed pseudo-random star field (no parallax), w x h screen.
void mv_draw_sky(float w, float h) {
    uint32_t s = 0x9e3779b1u;
    int i;
    draw_gradient_v(0.0f, 0.0f, w, h, RGB(4, 6, 12), RGB(10, 13, 24));
    for (i = 0; i < 80; i++) {
        float x, y;
        int a, b;
        s = s * 1664525u + 1013904223u; x = (float)(s >> 16) * (w / 65536.0f);
        s = s * 1664525u + 1013904223u; y = (float)(s >> 16) * (h / 65536.0f);
        s = s * 1664525u + 1013904223u; a = 40 + (int)((s >> 16) % 90u); b = (int)((s >> 8) & 3u);
        draw_rect(x, y, 1.0f, 1.0f, RGBA(200 + b * 18, 210 + b * 12, 255, a));
        if ((i & 15) == 0) draw_rect(x - 1.0f, y, 3.0f, 1.0f, RGBA(180, 200, 255, 28));
    }
}

// Shaded disc: darker limb, soft highlight toward the Sun, atmosphere halo.
// (sx, sy) = unit vector toward the Sun in screen space; alpha 0..1.
static void draw_disc(int id, Vec2f p, float r, float sx, float sy, float alpha) {
    const Body *b = &g_bodies[id];
    float rr = r < 2.0f ? 2.0f : r;
    if (id == BODY_SUN) {
        if (rr < 3.0f) rr = 3.0f;
        draw_circle(p.x, p.y, rr * 1.35f, RGBA(255, 190, 90, 40));
        draw_circle(p.x, p.y, rr * 1.12f, RGBA(255, 210, 120, 70));
        draw_circle(p.x, p.y, rr, mv_shade(b->mapColor, 1.0f, 255));
        planettex_draw(id, p.x, p.y, rr, sx, sy, 0.0f, 1.0f);   // granulation + spots, no rim
        return;
    }
    if (b->atmoHeight > 0.0 && r > 4.0f) {
        float ah = (float)(b->atmoHeight / b->radius) * r;
        if (ah < 1.5f) ah = 1.5f;
        draw_circle(p.x, p.y, r + ah, mv_shade(b->skyLow, 1.0f, (int)(46.0f * alpha)));
        draw_circle(p.x, p.y, r + ah * 0.55f, mv_shade(b->skyLow, 1.0f, (int)(56.0f * alpha)));
    }
    // Face fully lit in one flat colour, then the body's texture fading out as the disc grows
    // and the soft rim shadow on the side away from the Sun. The map camera never rotates.
    draw_circle(p.x, p.y, rr, mv_shade(b->mapColor, 1.0f, (int)(255.0f * alpha)));
    planettex_draw(id, p.x, p.y, rr, sx, sy, 0.0f, alpha);
}

// Which bodies the map shows: the focus, the Sun and the planets, and every moon that is not
// squeezed onto its planet (< 5 px away).
int mv_body_shown(int id, const MvFrame *f) {
    const Body *b = &g_bodies[id];
    int focus = g_map.focus;
    if (id == focus || id == BODY_SUN) return 1;
    // the focus body's parent: hidden when the focus sits on it (the focus's distance)
    if (id == g_bodies[focus].parent) return g_bodies[focus].orbitRadius * (double)f->sc >= 5.0;
    return b->parent == BODY_SUN || b->orbitRadius * (double)f->sc >= 5.0;
}

static void draw_body(const MvFrame *f, const PdView *v, int id, float skyT) {
    const Body *b = &g_bodies[id];
    Vec2d rel = v2d_sub(f->body[id], f->cam.pos), sunDir = v2d_norm(v2d_sub(f->body[BODY_SUN], f->body[id]));
    double mid, half, reach = 0.5 * hypot((double)MV_W, (double)MV_H) / (double)f->sc;
    float rpx = (float)(b->radius * (double)f->sc), arcT = 0.0f;
    rings_draw(v, id, rel, sunDir, 0);   // the half behind the planet
    if (id != BODY_SUN && rpx > 140.0f) {   // close up: the ground itself, like in flight
        int vis = pd_visible_arc(rel, b->radius, reach + b->terrainAmp + b->atmoHeight * 0.7, &mid, &half);
        if (vis == 0) { rings_draw(v, id, rel, sunDir, 1); return; }
        arcT = vis == 2 ? 0.0f : (float)smoothstepd(140.0, 180.0, (double)rpx);
    }
    if (arcT > 0.0f) {
        pd_draw_body_arc(v, id, rel, sunDir, skyT);
        if (rpx < PT_TEX_FADE1) {
            planettex_over(id, f->bp[id].x, f->bp[id].y, rpx, 0.0f, arcT);
            pd_sea_begin();   // no waterline over it
        }
    }
    if (arcT < 1.0f) {
        draw_disc(id, f->bp[id], rpx, (float)sunDir.x, (float)-sunDir.y, 1.0f - arcT);
        if (id == BODY_EARTH) pd_sea_begin();   // disc over the ground: no sea over the crafts
    }
    if (id == BODY_EARTH && arcT > 0.0f) pd_draw_pad(v, rel);
    rings_draw(v, id, rel, sunDir, 1);
}

// Far to near (seen from the view centre), so nothing far covers the ground in view.
void mv_draw_bodies(const MvFrame *f) {
    PdView v;
    int order[BODY_COUNT], n = 0, i, k;
    double d[BODY_COUNT];
    float skyT;
    daylight(f, &skyT);
    pd_view(&v, &f->cam, MV_W, MV_H);
    pd_sea_begin();
    for (i = 0; i < BODY_COUNT; i++) {
        double r = 1.4 * (g_bodies[i].radius + g_bodies[i].atmoHeight) * (double)f->sc, m = fmax(0.4 * r, rings_margin(i) * (double)f->sc);
        d[i] = v2d_len(v2d_sub(f->body[i], f->cam.pos)) - g_bodies[i].radius;
        if (!mv_body_shown(i, f) || d[i] * (double)f->sc > m + 300.0) continue;
        for (k = n++; k > 0 && d[order[k - 1]] < d[i]; k--) order[k] = order[k - 1];
        order[k] = i;
    }
    for (i = 0; i < n; i++) draw_body(f, &v, order[i], order[i] == g_map.focus ? skyT : 1.0f);
}

// Planted flags: a dot from afar, pole and cloth close up (as the flight view draws them).
void mv_draw_flags(const MvFrame *f) {
    const World *w = f->w;
    float s = f->sc;
    int i;
    for (i = 0; i < w->nflags; i++) {
        const Flag *g = &w->flags[i];
        Vec2d up, tg, base, top, cl;
        Vec2f a, b, c, d;
        if (g->body < 0 || g->body >= BODY_COUNT || g_bodies[g->body].radius * (double)s < 6.0) continue;
        up = v2d(cos(g->ang), sin(g->ang));
        tg = v2d(-up.y, up.x);
        base = v2d_add(f->body[g->body], v2d_scale(up, g_bodies[g->body].radius + terrain_height(g->body, g->ang)));
        a = camera_to_screen(&f->cam, base);
        if (!mv_on_screen(a, 2.4f * s + 4.0f)) continue;
        if (s < 2.0f) { draw_rect(a.x - 1.0f, a.y - 1.0f, 3.0f, 3.0f, RGB(255, 236, 140)); continue; }
        top = v2d_add(base, v2d_scale(up, 2.4));
        b = camera_to_screen(&f->cam, top);
        draw_line(a.x, a.y, b.x, b.y, s > 8.0f ? 2.0f : 1.0f, RGB(196, 200, 206));
        cl = v2d_add(top, v2d_scale(tg, -1.3));
        c = camera_to_screen(&f->cam, cl);
        d = camera_to_screen(&f->cam, v2d_add(cl, v2d_scale(up, -0.8)));
        a = camera_to_screen(&f->cam, v2d_add(top, v2d_scale(up, -0.8)));
        draw_tri(b.x, b.y, c.x, c.y, d.x, d.y, RGB(236, 238, 240));
        draw_tri(b.x, b.y, d.x, d.y, a.x, a.y, RGB(236, 238, 240));
    }
}
