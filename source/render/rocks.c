// rocks.c - draws the loose rocks of the visible ground. See rocks.h.
#include "rocks.h"

#include <3ds.h>
#include <citro2d.h>

#include "groundtex.h"
#include "../core/mathx.h"
#include "../gfx/draw.h"

static void one(C2D_Image img, const Rock *r, Vec2f at, float px, float rot, uint32_t tint) {
    Tex3DS_SubTexture cut = *img.subtex;
    float l = cut.left, rr = cut.right, t = cut.top, b = cut.bottom, u0, v0, cell = r->pic < ROCK_BIG ? 64.0f : 32.0f;
    if (!draw_reserve(1)) return;
    if (r->pic < ROCK_BIG) {
        u0 = 64.0f * (float)r->pic;
        v0 = 0.0f;
    } else {
        u0 = 32.0f * (float)((r->pic - ROCK_BIG) % 4);
        v0 = 64.0f + 32.0f * (float)((r->pic - ROCK_BIG) / 4);
    }
    cut.width = cut.height = (u16)cell;
    cut.left = l + (rr - l) * u0 / 128.0f;
    cut.right = l + (rr - l) * (u0 + cell) / 128.0f;
    cut.top = t + (b - t) * v0 / 128.0f;
    cut.bottom = t + (b - t) * (v0 + cell) / 128.0f;
    if (r->flip) { float x = cut.left; cut.left = cut.right; cut.right = x; }
    img.subtex = &cut;
    C2D_DrawParams p = { .pos = { at.x, at.y, px, px }, .center = { px * 0.5f, px }, .depth = 0.5f, .angle = rot };
    C2D_ImageTint ti;
    C2D_PlainImageTint(&ti, tint, 1.0f);
    C2D_DrawImage(img, &p, &ti);
}

void rocks_draw(const PdView *v, int body, Vec2d rel, double ang0, double step, const float *gr, int n,
                const float *lit) {
    const Body *b = &g_bodies[body];
    double R = b->radius, scale = (double)v->cam->scale, dA;
    C2D_Image img;
    PdCol col;
    long long k0, k1;
    // Gone before a boulder is under a pixel and a half.
    float all = (float)smoothstepd(0.5, 1.2, scale);
    if (all < 0.01f || n < 2 || rock_chance(body) <= 0.0 || !groundtex_image(ROCK_IMG, &img)) return;
    dA = SKY_TAU / (double)rock_slots(R);
    k0 = (long long)floor(ang0 / dA) - 1;
    k1 = (long long)ceil((ang0 + step * (double)(n - 1)) / dA) + 1;
    if (k1 - k0 > 160) return;      // never at the zooms that get here (a screen is under 100 slots)
    // The art is grey (average about 0.75), so lift the colour: stones are brighter than the soil.
    col = pd_mul(pd_mix(pd_col(b->surface), pd_col(b->rock), 0.35f), 1.75f);
    if (body == BODY_EARTH) col = (PdCol){ 168.0f, 160.0f, 150.0f };
    for (long long k = k0; k <= k1; k++) {
        Rock r[ROCK_PER];
        int m = rock_slot(body, k, r);
        for (int i = 0; i < m; i++) {
            // A stone fills only part of its cell in the art: scale the cell so the stone is r.size tall.
            float px = r[i].size * (float)scale * (r[i].pic < ROCK_BIG ? 1.3f : 1.7f), a = all * (px < 4.0f ? (px - 1.2f) / 2.8f : 1.0f), rot;
            double f, ca, sa, h, slope;
            int j;
            Vec2f p, q;
            if (a < 0.02f) continue;
            f = rock_sample(r[i].ang, ang0, step, n);
            if (f < 0.0) continue;
            j = (int)f;
            if (j > n - 2) j = n - 2;
            h = (double)gr[j] + ((double)gr[j + 1] - (double)gr[j]) * (f - (double)j);
            slope = ((double)gr[j + 1] - (double)gr[j]) / (step * (R + h));
            ca = cos(r[i].ang); sa = sin(r[i].ang);
            p = pd_proj(v, v2d(rel.x + (R + h) * ca, rel.y + (R + h) * sa));
            if (p.x < -px || p.x > v->sw + px || p.y < -px || p.y > v->sh + px * 2.0f) continue;
            q = v2f((float)(ca * v->cs - sa * v->sn), -(float)(ca * v->sn + sa * v->cs));   // "up" on screen
            // Ground that rises with the angle (to the left) tips the stone to the right.
            rot = atan2f(q.x, -q.y) + atanf((float)slope) + r[i].tilt;
            // Sunk a little so its flat base is in the soil.
            p.x -= q.x * px * 0.07f;
            p.y -= q.y * px * 0.07f;
            one(img, &r[i], p, px, rot, pd_u32(pd_mul(col, lit[j] * r[i].tone), a > 1.0f ? 1.0f : a));
        }
    }
}
