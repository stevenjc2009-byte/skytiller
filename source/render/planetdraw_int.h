// planetdraw_int.h - internal helpers shared by planetdraw*.c (render agent only).
// The geometry helpers are pure (host-tested by tests/test_render.c).
#ifndef SKY_PLANETDRAW_INT_H
#define SKY_PLANETDRAW_INT_H

#include <stdint.h>
#include "camera.h"
#include "../sim/bodies.h"

// Which part of a body circle (radius m, centre at `rel` = centre - camera pos)
// lies within `reach` metres of the camera. Returns 0 = nothing, 1 = an arc
// (centre angle *mid, half width *half, radians, angles CCW from +x), 2 = the
// whole body is within reach (draw it as a disc).
int pd_visible_arc(Vec2d rel, double radius, double reach, double *mid, double *half);


// Terrain band depths below the surface (m) for a zoom: d1 = soil band,
// d2 = bottom of the rock band. Always >= 8 / 40 px on screen.
void pd_band_depths(float scale, double *d1, double *d2);

// Star field in a unit disc (fixed, deterministic). i < PD_STARS.
#define PD_STARS 120
void pd_star(int i, float *ux, float *uy, float *bright, float *warm);

// Lighting (planetdraw_geom.c, pure). d = cos(surface normal, Sun direction).
float pd_day_factor(double d);          // 0 night .. 1 day, smooth terminator
float pd_lit(double d, float z);        // ground brightness, night floor 0.28 (far) .. 0.52 (z = 1)
float pd_sky_night(double d, float skyT);  // 1 = night sky (0 in space)
float pd_star_alpha(int body, float skyT, float night);  // star field 0..1 (none under Titan's haze)

// Colour helpers (citro2d RGBA layout, see draw.h).
typedef struct { float r, g, b; } PdCol;
static inline PdCol pd_col(Rgb8 c) { PdCol o = { (float)c.r, (float)c.g, (float)c.b }; return o; }
static inline PdCol pd_mix(PdCol a, PdCol b, float t) {
    PdCol o = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
    return o;
}
static inline PdCol pd_mul(PdCol a, float k) { PdCol o = { a.r * k, a.g * k, a.b * k }; return o; }
static inline uint32_t pd_u32(PdCol c, float alpha) {
    float v[4] = { c.r, c.g, c.b, alpha * 255.0f };
    uint32_t u[4];
    for (int i = 0; i < 4; i++) u[i] = (uint32_t)(v[i] < 0.0f ? 0.0f : (v[i] > 255.0f ? 255.0f : v[i]));
    return u[0] | (u[1] << 8) | (u[2] << 16) | (u[3] << 24);
}

// Camera with its rotation precomputed (cos/sin once per frame, not per point).
typedef struct { const Camera *cam; double cs, sn; float sw, sh; } PdView;
static inline void pd_view(PdView *v, const Camera *c, float sw, float sh) {
    v->cam = c; v->cs = cos(-(double)c->rot); v->sn = sin(-(double)c->rot); v->sw = sw; v->sh = sh;
}
// Camera-relative world vector (m) -> screen pixel.
static inline Vec2f pd_proj(const PdView *v, Vec2d rel) {
    double x = rel.x * v->cs - rel.y * v->sn, y = rel.x * v->sn + rel.y * v->cs;
    return v2f(v->cam->cx + (float)x * v->cam->scale, v->cam->cy - (float)y * v->cam->scale);
}

// Angular range [*lo, *hi] (rad, CCW from +x, around the body centre at `rel`
// = centre - camera) holding every on-screen point. Returns 0 (range = the
// full circle) when the body centre itself is on screen.
int pd_screen_arc(const PdView *v, Vec2d rel, double *lo, double *hi);

// World-anchored terrain sample grid over [lo, hi]: sample k sits at angle
// k * *step with *step = 2 pi / 2^m, so samples never slide as the camera
// moves and zoom octaves nest. Spacing is PD_STEP_PX..2*PD_STEP_PX screen px,
// doubled until the range fits PD_MAX_FINE intervals. Returns the interval
// count n (even, >= 2); the first sample is k = *k0 (even).
#define PD_STEP_PX 7.0
#define PD_MAX_FINE 64
int pd_fine_grid(double lo, double hi, int full, double radius, float scale, double *step, int *k0);

// planetdraw_terrain.c. rel = body centre - camera pos (m); sunDir = unit
// world direction from the body to the Sun (lighting of far views).
void pd_draw_body_arc(const PdView *v, int body, Vec2d rel, Vec2d sunDir, float skyT);
// Lit disc + halo; alpha < 1 while cross-fading into the terrain arc.
void pd_draw_body_disc(const PdView *v, int body, Vec2d rel, Vec2d sunDir, float alpha);
// planetdraw_sea.c: Earth's sea. pd_sea_begin() once per frame; pd_sea_span() draws the water
// of one terrain span a -> b (ground radius ra / rb m, sea radius Rs, ground screen points
// ga / gb, sea-level screen points sa / sb) and keeps it for planetdraw_sea_front().
void pd_sea_begin(void);
void pd_sea_span(const PdView *v, double ra, double rb, double Rs, Vec2f ga, Vec2f gb, Vec2f sa, Vec2f sb,
                 float lit);
// planetdraw_pad.c: Earth launch pad + tower (rel = body centre - camera).
void pd_draw_pad(const PdView *v, Vec2d rel);
// How much of a star at (x, y) is left (1 = all) in the Sun's glow: centre x, y, radius px, strength.
float pd_glow_fade(const float glow[4], float x, float y);
// Gouraud triangle / convex quad a-b-c-d with per-corner colours (budget aware).
void pd_tri(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc);
void pd_quad(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc, Vec2f d, uint32_t cd);

#endif
