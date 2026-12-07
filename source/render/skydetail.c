// skydetail.c - draws the distant clouds and the Milky Way. See skydetail.h.
#include "skydetail.h"

#include "fx_int.h"
#include "../core/mathx.h"
#include "../core/vec.h"
#include "../gfx/draw.h"
#include "../gfx/sprites.h"
#include "../sim/terrain.h"

// Lit top colour and shaded underside of a world's clouds.
static void cloud_cols(int body, PdCol *top, PdCol *under) {
    *top = (PdCol){ 250.0f, 252.0f, 255.0f };
    *under = (PdCol){ 168.0f, 184.0f, 206.0f };
    if (body == BODY_VENUS) { *top = (PdCol){ 250.0f, 226.0f, 160.0f }; *under = (PdCol){ 196.0f, 152.0f, 84.0f }; }
    if (body == BODY_MARS) { *top = (PdCol){ 244.0f, 214.0f, 186.0f }; *under = (PdCol){ 206.0f, 150.0f, 112.0f }; }
    if (body == BODY_JUPITER) { *top = (PdCol){ 248.0f, 228.0f, 200.0f }; *under = (PdCol){ 176.0f, 124.0f, 88.0f }; }
    if (body == BODY_SATURN) { *top = (PdCol){ 250.0f, 236.0f, 198.0f }; *under = (PdCol){ 186.0f, 152.0f, 104.0f }; }
    if (body == BODY_TITAN) { *top = (PdCol){ 240.0f, 178.0f, 92.0f }; *under = (PdCol){ 176.0f, 112.0f, 48.0f }; }
}

void sk_draw_clouds(const PdView *v, int body, Vec2d up, float tilt, float night, double t) {
    double R = g_bodies[body].radius, alt = v2d_len(up) - R;
    float f = sk_fade(body, alt), cs = cosf(tilt), sn = sinf(tilt), half = 0.5f * hypotf(v->sw, v->sh) + 120.0f;
    float cx = v->sw * 0.5f, cy = v->sh * 0.5f, x0;
    long long N, k0, k1;
    double ang, at;
    PdCol top, under;
    if (f < 0.01f) return;
    cloud_cols(body, &top, &under);
    f *= 1.0f - 0.75f * night;
    top = pd_mul(top, 1.0f - 0.72f * night);
    under = pd_mul(under, 1.0f - 0.72f * night);
    N = sk_slots(body);
    // Where the camera is along the layer, in slots. Clouds drift with a 4 m/s wind.
    ang = atan2(up.y, up.x) + fmod(t, 1.0e6) * 4.0 / R;
    ang -= SKY_TAU * floor(ang / SKY_TAU);
    at = ang / SKY_TAU;
    for (int layer = 1; layer >= 0; layer--) {   // high thin ones first, further away
        float px = layer ? 0.6f : 1.0f;          // ... and they move less
        long long Nl = (long long)((double)N * (double)px);
        double here = at * (double)Nl;
        k0 = (long long)floor(here - (double)(half / SK_SLOT));
        k1 = (long long)ceil(here + (double)(half / SK_SLOT));
        for (long long k = k0; k <= k1; k++) {
            SkCloud c;
            if (!sk_cloud(body, ((k % Nl) + Nl) % Nl, layer, &c)) continue;
            // Angle grows to the left when "up" is up, so later slots sit further left.
            x0 = -((float)((double)k - here) * SK_SLOT + c.off);
            float y0 = (c.alt - (float)alt) * SK_PX;
            if (y0 > half || y0 < -half) continue;
            for (int i = 0; i < c.n; i++) {
                const SkPuff *p = &c.p[i];
                float x = x0 + p->x, y = y0 + p->y, sx = cx + x * cs + y * sn, sy = cy + x * sn - y * cs;
                if (sx + p->d < 0.0f || sx - p->d > v->sw || sy + p->d < 0.0f || sy - p->d > v->sh) continue;
                draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, sx, sy, 0.5f, 0.5f, tilt, p->d / 64.0f, 0.62f * p->d / 64.0f,
                            pd_u32(pd_mix(top, under, p->shade), p->a * f), (i & 1) != 0);
            }
        }
    }
}

static float s_milky[SK_MILKY][3];   // ux, uy, bright of each Milky Way star, filled on the first draw
static int s_milkyReady;

void sk_draw_milky(const PdView *v, float alpha, const float glow[4]) {
    float rad = 0.5f * hypotf(v->sw, v->sh) + 4.0f, cs = (float)v->cs, sn = (float)v->sn;
    float cx = v->sw * 0.5f, cy = v->sh * 0.5f;
    fx_blend_add(1);
    for (int i = 0; i < 9; i++) {   // the soft glow of the band
        float s = ((float)i - 4.0f) * 0.23f, w = 0.05f * sinf(s * 4.0f), ux = s * 0.848f - w * 0.530f;
        float uy = s * 0.530f + w * 0.848f, mid = 1.0f - 0.5f * fabsf(s);
        float x = cx + rad * (ux * cs - uy * sn), y = cy - rad * (ux * sn + uy * cs);
        uint32_t col = i == 4 || i == 5 ? RGBA(150, 120, 110, 255) : RGBA(84, 92, 140, 255);
        draw_sprite(SHEET_FX, SPR_FX_SOFT_CIRCLE, x, y, 0.5f, 0.5f, 0.0f, 2.1f, 2.1f,
                    (col & 0x00FFFFFFu) | ((uint32_t)(alpha * mid * 34.0f) << 24), false);
    }
    fx_blend_add(0);
    if (!s_milkyReady) {   // sk_milky is a pure function of i: work it out once (as planetdraw.c does for pd_star)
        for (int i = 0; i < SK_MILKY; i++) sk_milky(i, &s_milky[i][0], &s_milky[i][1], &s_milky[i][2]);
        s_milkyReady = 1;
    }
    for (int i = 0; i < SK_MILKY; i++) {
        float ux = s_milky[i][0], uy = s_milky[i][1], br = s_milky[i][2], x, y;
        x = cx + rad * (ux * cs - uy * sn);
        y = cy - rad * (ux * sn + uy * cs);
        if (x < 0.0f || y < 0.0f || x > v->sw || y > v->sh) continue;
        br *= pd_glow_fade(glow, x, y);
        if (br < 0.004f) continue;
        draw_rect(floorf(x), floorf(y), 1.0f, 1.0f, RGBA(206, 214, 240, (uint32_t)(alpha * br * 255.0f)));
    }
}
