// planetdraw.c - the world behind the crafts: sky gradient by altitude, stars
// fading in as the sky darkens, Sun glow, every visible body (near: terrain
// silhouette, far: lit disc) far to near, and the Earth launch pad.
#include "planetdraw.h"
#include "planetdraw_int.h"
#include "planettex.h"
#include "rings.h"
#include "skydetail.h"
#include "fx_int.h"
#include "../gfx/draw.h"
#include "../gfx/sprites.h"
#include "../sim/atmo.h"
#include "../core/mathx.h"

static float s_star[PD_STARS][4];   // ux, uy, bright, warm
static int s_ready;

void planetdraw_init(void) {
    for (int i = 0; i < PD_STARS; i++)
        pd_star(i, &s_star[i][0], &s_star[i][1], &s_star[i][2], &s_star[i][3]);
    s_ready = 1;
}

// Sky colour for blend t: 0 = ground sky, ~0.55 = high sky, 1 = black space.
static PdCol sky_col(const Body *b, float t) {
    PdCol lo = pd_col(b->skyLow), hi = pd_col(b->skyHigh), k = { 0.0f, 0.0f, 0.0f };
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    if (t < 0.55f) return pd_mix(lo, hi, t / 0.55f);
    return pd_mix(hi, k, (t - 0.55f) / 0.45f);
}

static void draw_sky(const PdView *v, const Body *b, float skyT, float upCos, float night) {
    PdCol top = sky_col(b, skyT + 0.16f), bot = sky_col(b, skyT - 0.14f);
    // Night side: dark navy, the horizon end keeps a faint glow (dusk afterglow).
    PdCol navT = { 3.0f, 5.0f, 16.0f }, navB = { 9.0f, 14.0f, 34.0f };
    top = pd_mix(top, navT, night);
    bot = pd_mix(bot, navB, night);
    PdCol mid = pd_mix(top, bot, 0.5f);
    // When the view is turned away from "up" the gradient flattens / flips.
    top = pd_mix(mid, top, upCos);
    bot = pd_mix(mid, bot, upCos);
    draw_gradient_v(0.0f, 0.0f, v->sw, v->sh, pd_u32(top, 1.0f), pd_u32(bot, 1.0f));
}

// glow: the Sun's glow (pd_glow_fade); stars behind it fade out.
static void draw_stars(const PdView *v, float alpha, const float glow[4]) {
    float rad = 0.5f * sqrtf(v->sw * v->sw + v->sh * v->sh) + 4.0f;
    float cs = (float)v->cs, sn = (float)v->sn;
    float cx = v->sw * 0.5f, cy = v->sh * 0.5f;
    for (int i = 0; i < PD_STARS; i++) {
        float ux = s_star[i][0], uy = s_star[i][1];
        float x = cx + rad * (ux * cs - uy * sn), y = cy - rad * (ux * sn + uy * cs);
        if (x < -2.0f || y < -2.0f || x > v->sw + 2.0f || y > v->sh + 2.0f) continue;
        float br = s_star[i][2], w = s_star[i][3];
        float a = alpha * br;
        a *= pd_glow_fade(glow, x, y);
        if (a < 0.004f) continue;
        uint32_t r = (uint32_t)(225.0f + 30.0f * (w > 0.0f ? w : 0.0f));
        uint32_t bl = (uint32_t)(225.0f + 30.0f * (w < 0.0f ? -w : 0.0f));
        float s = 0.35f + 0.45f * br;
        draw_sprite(SHEET_FX, SPR_FX_STAR, x, y, 0.5f, 0.5f, 0.0f, s, s,
                    RGBA(r, 235, bl, (uint32_t)(a * 255.0f)), false);
    }
}

// Sun glow as Gouraud rings (the 128 px glow sprite magnified ~5x drew visible square
// texels: the FX sheet samples nearest). Profile:
// a = core + 0.75 * (1 - smoothstep(r))^2.2, core = exp(-(r / 0.16)^2), colour from
// warm orange to near white with the core. Rings are denser where the core falls off.
#define GLOW_SEG 24
#define GLOW_RING 11
static const float k_glowR[GLOW_RING] = { 0.0f, 0.05f, 0.10f, 0.16f, 0.23f, 0.31f, 0.41f, 0.53f, 0.67f, 0.83f, 1.0f };
static float s_glowA[GLOW_RING], s_glowC[GLOW_RING][3], s_glowCos[GLOW_SEG + 1], s_glowSin[GLOW_SEG + 1];
static int s_glowReady;

static void glow_init(void) {
    for (int k = 0; k < GLOW_RING; k++) {
        float r = k_glowR[k], core = expf(-(r / 0.16f) * (r / 0.16f));
        float t = r < 1.0f ? r : 1.0f, ss = t * t * (3.0f - 2.0f * t);
        float a = core + 0.75f * powf(1.0f - ss, 2.2f), w = core * 1.2f;
        s_glowA[k] = a > 1.0f ? 1.0f : a;
        if (w > 1.0f) w = 1.0f;
        s_glowC[k][0] = 1.0f;
        s_glowC[k][1] = (190.0f + 60.0f * w) / 255.0f;
        s_glowC[k][2] = (90.0f + 135.0f * w) / 255.0f;
    }
    for (int j = 0; j <= GLOW_SEG; j++) {
        float ang = 6.2831853f * (float)j / (float)GLOW_SEG;
        s_glowCos[j] = cosf(ang);
        s_glowSin[j] = sinf(ang);
    }
    s_glowReady = 1;
}

static float glow_alpha(float r) {
    if (!s_glowReady) glow_init();
    if (r >= 1.0f) return 0.0f;
    int k = 1;
    while (k < GLOW_RING - 1 && r > k_glowR[k]) k++;
    float t = (r - k_glowR[k - 1]) / (k_glowR[k] - k_glowR[k - 1]);
    return s_glowA[k - 1] + (s_glowA[k] - s_glowA[k - 1]) * t;
}

float pd_glow_fade(const float glow[4], float x, float y) {
    if (glow[3] <= 0.0f) return 1.0f;
    float g = 1.6f * glow[3] * glow_alpha(hypotf(x - glow[0], y - glow[1]) / glow[2]);
    return g < 1.0f ? 1.0f - g : 0.0f;
}

// Ring colour at radius fraction r, linear between rings (what the Gouraud rings show).
static uint32_t glow_col_at(float r, PdCol tint, float alpha) {
    int k = 1;
    while (k < GLOW_RING - 1 && r > k_glowR[k]) k++;
    float t = (r - k_glowR[k - 1]) / (k_glowR[k] - k_glowR[k - 1]);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    PdCol c = { tint.r * (s_glowC[k - 1][0] + (s_glowC[k][0] - s_glowC[k - 1][0]) * t),
                tint.g * (s_glowC[k - 1][1] + (s_glowC[k][1] - s_glowC[k - 1][1]) * t),
                tint.b * (s_glowC[k - 1][2] + (s_glowC[k][2] - s_glowC[k - 1][2]) * t) };
    return pd_u32(c, (s_glowA[k - 1] + (s_glowA[k] - s_glowA[k - 1]) * t) * alpha);
}

// Glow of outer radius R px at (cx, cy), tinted (0..255) with alpha 0..1. Pieces wholly
// off screen are skipped (the edge glare is mostly off screen). A glow far bigger than
// the screen (near the Sun R reaches ~1e9 px) is drawn as a screen grid instead: ring
// triangles with vertices ~1e8 px off screen crashed the GPU in Azahar.
#define GLOW_BIG 2048.0f
#define GLOW_GX 8
#define GLOW_GY 6
static void draw_glow(const PdView *v, float cx, float cy, float R, PdCol tint, float alpha) {
    if (!s_glowReady) glow_init();
    if (R < 1.0f || alpha <= 0.0f || cx + R < 0.0f || cx - R > v->sw || cy + R < 0.0f || cy - R > v->sh) return;
    if (R > GLOW_BIG) {
        Vec2f p[GLOW_GY + 1][GLOW_GX + 1];
        uint32_t gc[GLOW_GY + 1][GLOW_GX + 1];
        for (int y = 0; y <= GLOW_GY; y++)
            for (int x = 0; x <= GLOW_GX; x++) {
                p[y][x] = v2f(v->sw * (float)x / GLOW_GX, v->sh * (float)y / GLOW_GY);
                gc[y][x] = glow_col_at(hypotf(p[y][x].x - cx, p[y][x].y - cy) / R, tint, alpha);
            }
        for (int y = 0; y < GLOW_GY; y++)
            for (int x = 0; x < GLOW_GX; x++)
                pd_quad(p[y][x], gc[y][x], p[y][x + 1], gc[y][x + 1],
                        p[y + 1][x + 1], gc[y + 1][x + 1], p[y + 1][x], gc[y + 1][x]);
        return;
    }
    uint32_t col[GLOW_RING];
    for (int k = 0; k < GLOW_RING; k++) {
        PdCol c = { tint.r * s_glowC[k][0], tint.g * s_glowC[k][1], tint.b * s_glowC[k][2] };
        col[k] = pd_u32(c, s_glowA[k] * alpha);
    }
    Vec2f o = v2f(cx, cy);
    for (int k = 1; k < GLOW_RING; k++) {
        float r0 = R * k_glowR[k - 1], r1 = R * k_glowR[k];
        if (cx + r1 < 0.0f || cx - r1 > v->sw || cy + r1 < 0.0f || cy - r1 > v->sh) continue;
        for (int j = 0; j < GLOW_SEG; j++) {
            float c0 = s_glowCos[j], s0 = s_glowSin[j], c1 = s_glowCos[j + 1], s1 = s_glowSin[j + 1];
            Vec2f b0 = v2f(cx + c0 * r1, cy + s0 * r1), b1 = v2f(cx + c1 * r1, cy + s1 * r1);
            float x0 = fminf(fminf(b0.x, b1.x), cx + fminf(c0, c1) * r0), x1 = fmaxf(fmaxf(b0.x, b1.x), cx + fmaxf(c0, c1) * r0);
            float y0 = fminf(fminf(b0.y, b1.y), cy + fminf(s0, s1) * r0), y1 = fmaxf(fmaxf(b0.y, b1.y), cy + fmaxf(s0, s1) * r0);
            if (x1 < 0.0f || x0 > v->sw || y1 < 0.0f || y0 > v->sh) continue;
            if (k == 1) {
                pd_tri(o, col[0], b0, col[1], b1, col[1]);
            } else {
                Vec2f a0 = v2f(cx + c0 * r0, cy + s0 * r0), a1 = v2f(cx + c1 * r0, cy + s1 * r0);
                pd_quad(a0, col[k - 1], a1, col[k - 1], b1, col[k], b0, col[k]);
            }
        }
    }
}

// Sun: real disc + glow when it is on screen, else a soft glare at the screen
// edge in its direction. Both cross-fade, and the glow fades out as the focus
// body's limb covers the Sun (over the Sun's apparent size + some air).
static void draw_sun(const PdView *v, Vec2d sunRel, int focus, Vec2d focusRel, float skyT) {
    const Camera *cam = v->cam;
    double dist = fmax(v2d_len(sunRel), 1.0), vis = 1.0;
    Vec2d dir = v2d_scale(sunRel, 1.0 / dist);
    if (focus != BODY_SUN) {
        double p = v2d_dot(focusRel, dir), R = g_bodies[focus].radius;
        if (p > 0.0) {
            double perp = sqrt(fmax(v2d_len2(focusRel) - p * p, 0.0));
            double w = g_bodies[BODY_SUN].radius / dist * p + 0.25 * g_bodies[focus].atmoHeight;
            vis = smoothstepd(R - w, R + w, perp);
            if (vis < 0.004) return;  // behind the planet
        }
    }
    float sx = (float)(dir.x * v->cs - dir.y * v->sn), sy = -(float)(dir.x * v->sn + dir.y * v->cs);
    double pxDist = dist * (double)cam->scale;
    float rpx = (float)g_bodies[BODY_SUN].radius * cam->scale;
    float hx = v->sw * 0.5f, hy = v->sh * 0.5f;
    double lim = (double)(hx + hy) + (double)rpx * 3.0;
    float edge = (float)smoothstepd(lim, lim * 2.0, pxDist);   // 0 = glow on the Sun, 1 = edge glare
    fx_blend_add(1);
    if (edge < 1.0f) {
        Vec2f c = pd_proj(v, sunRel);
        float g = (rpx * 6.0f + 40.0f) / 128.0f, a = 230.0f * (float)vis * (1.0f - edge);
        PdCol tint = { 255.0f, 240.0f, 210.0f };
        draw_glow(v, c.x, c.y, 64.0f * g, tint, a / 255.0f);
    }
    if (edge > 0.0f) {
        // Ray from the screen centre to the screen border, pushed a bit outside.
        float tx = fabsf(sx) > 1e-4f ? hx / fabsf(sx) : 1e9f, ty = fabsf(sy) > 1e-4f ? hy / fabsf(sy) : 1e9f;
        float tt = (tx < ty ? tx : ty) + 50.0f;
        float a = (0.30f + 0.35f * skyT) * (float)vis * edge, g = 2.6f;
        PdCol tint = { 255.0f, 236.0f, 200.0f };
        draw_glow(v, hx + sx * tt, hy + sy * tt, 64.0f * g, tint, a);
    }
    fx_blend_add(0);
}

void planetdraw_world(const Camera *cam, double t, int focus, float sw, float sh) {
    PdView v;
    Vec2d rel[BODY_COUNT];
    double dist[BODY_COUNT];
    int order[BODY_COUNT], n = 0, i;
    if (!s_ready) planetdraw_init();
    if (focus < 0 || focus >= BODY_COUNT) focus = BODY_EARTH;
    pd_view(&v, cam, sw, sh);
    pd_sea_begin();
    const Body *fb = &g_bodies[focus];
    double reach = 0.5 * sqrt((double)(sw * sw + sh * sh)) / (double)cam->scale;
    for (i = 0; i < BODY_COUNT; i++) {
        rel[i] = v2d_sub(body_pos(i, t), cam->pos);
        dist[i] = v2d_len(rel[i]);
    }
    double alt = dist[focus] - fb->radius;
    float skyT = atmo_sky_t(focus, alt);
    // How "up" (away from the focus body) the screen top is.
    float upRot = camera_up_rot(v2d(0.0, 0.0), v2d_scale(rel[focus], -1.0));
    float upCos = cosf(cam->rot - upRot);
    // Night factor of the sky: Sun vs the "up" direction at the camera (focus body -> camera).
    float night = 0.0f;
    if (fb->atmoHeight > 0.0 && focus != BODY_SUN) {
        double dl = v2d_len(rel[focus]), dsl = v2d_len(rel[BODY_SUN]);
        if (dl > 1e-6 && dsl > 1e-6) {
            Vec2d sd = v2d_sub(rel[BODY_SUN], rel[focus]);
            double sl = v2d_len(sd);
            if (sl > 1e-6) night = pd_sky_night(-v2d_dot(rel[focus], sd) / (dl * sl), skyT);
        }
    }
    draw_sky(&v, fb, skyT, upCos, night);
    float starA = (float)smoothstepd(0.55, 0.92, (double)skyT);
    // Stars come out only once the sky is mostly dark, not in a low-Sun blue sky.
    float starN = 0.95f * (float)smoothstepd(0.5, 0.9, (double)night);
    if (starN > starA) starA = starN;
    if (starA > 0.03f) {
        double sunPx = dist[BODY_SUN] * (double)cam->scale;
        float srad = (float)g_bodies[BODY_SUN].radius * cam->scale;
        double slim = 0.5 * (double)(sw + sh) + (double)srad * 3.0;
        Vec2f sc = pd_proj(&v, rel[BODY_SUN]);
        float glow[4] = { sc.x, sc.y, srad * 3.0f + 20.0f, 0.9f * (1.0f - (float)smoothstepd(slim, slim * 2.0, sunPx)) };
        sk_draw_milky(&v, starA * starA * (0.25f + 0.75f * skyT), glow);
        draw_stars(&v, starA, glow);
    }
    draw_sun(&v, rel[BODY_SUN], focus, rel[focus], skyT);
    sk_draw_clouds(&v, focus, v2d_scale(rel[focus], -1.0), cam->rot - upRot, night, t);
    // Visible bodies, farthest first.
    for (i = 1; i < BODY_COUNT; i++) {
        double margin = fmax(g_bodies[i].terrainAmp + g_bodies[i].atmoHeight, rings_margin(i));
        if (dist[i] - g_bodies[i].radius - margin > reach) continue;
        int k = n++;
        while (k > 0 && dist[order[k - 1]] < dist[i]) { order[k] = order[k - 1]; k--; }
        order[k] = i;
    }
    for (int j = 0; j < n; j++) {
        int b = order[j];
        const Body *bd = &g_bodies[b];
        Vec2d sunDir = v2d_norm(v2d_sub(rel[BODY_SUN], rel[b]));
        double mid, half;
        float rpx = (float)bd->radius * cam->scale;
        int vis = pd_visible_arc(rel[b], bd->radius, reach + bd->terrainAmp + bd->atmoHeight * 0.7,
                                 &mid, &half);
        rings_draw(&v, b, rel[b], sunDir, 0);   // the half behind the planet
        if (vis == 0) { rings_draw(&v, b, rel[b], sunDir, 1); continue; }
        // Lit disc -> terrain arc: cross-fade (disc drawn over the arc) instead of a pop.
        float arcT = vis == 2 ? 0.0f : (float)smoothstepd(140.0, 180.0, (double)rpx);
        if (arcT > 0.0f) pd_draw_body_arc(&v, b, rel[b], sunDir, skyT);
        if (arcT > 0.0f && rpx < PT_TEX_FADE1) {   // the planet's own texture until the ground one shows
            Vec2f pc = pd_proj(&v, rel[b]);
            planettex_over(b, pc.x, pc.y, rpx, atan2f(-(float)v.sn, (float)v.cs), arcT);
        }
        if (arcT < 1.0f) {
            pd_draw_body_disc(&v, b, rel[b], sunDir, 1.0f - arcT);
            if (b == BODY_EARTH) pd_sea_begin();   // disc over the arc: no sea over the crafts
        }
        if (b == BODY_EARTH) pd_draw_pad(&v, rel[b]);
        rings_draw(&v, b, rel[b], sunDir, 1);
    }
}
