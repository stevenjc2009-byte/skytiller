// craftdraw_paint.c - rocket paint (NEW-9). A painted part is its own art tinted, so no new
// textures; a stripe is a band of the same art drawn once more, in the colour, over the part.
// A part that is heating up loses its paint colour (paint.h), so it glows like a bare one.
#include "craftdraw_int.h"
#include "../sim/paint.h"

#define STRIPE_SHARE 0.22f   // of the art's height
#define STRIPE_MIN_PX 3.0f   // small parts: still wide enough to see ...
#define STRIPE_MAX 0.4f      // ... without turning the stripe into a coat of paint

static uint8_t s_ghost;

void craftdraw_ghost_paint(uint8_t paint) { s_ghost = paint; }
uint8_t cd_ghost_paint(void) { return s_ghost; }

static uint32_t paint_colour(const CdCtx *x, const Part *p) {
    float max = g_parts[p->def].maxTemp;
    int c[3];
    paint_rgb(p->paint, (x->flags & CD_PLASMA) && max > 0.0f ? p->temp / max : 0.0f, c);
    return RGB((uint32_t)c[0], (uint32_t)c[1], (uint32_t)c[2]);
}

uint32_t cd_paint_tint(const CdCtx *x, const Part *p, uint32_t tint) {
    return p->paint && !paint_stripe(p->paint) ? cd_mul(tint, paint_colour(x, p)) : tint;
}

// The rows of the stripe around `mid` (0 = top of the art, 1 = bottom) on art `hpx` screen px high.
static void stripe_rows(float mid, float hpx, float *v0, float *v1) {
    float s = STRIPE_SHARE;
    if (s * hpx < STRIPE_MIN_PX) s = hpx > STRIPE_MIN_PX / STRIPE_MAX ? STRIPE_MIN_PX / hpx : STRIPE_MAX;
    *v0 = mid - s * 0.5f;
    *v1 = mid + s * 0.5f;
}

void cd_paint_band(const CdCtx *x, const Part *p, int spr, float mid, float lx, float ly, float w, float h,
                   float px, float py, int flip, uint32_t tint, float extraRot) {
    float v0, v1;
    if (!paint_stripe(p->paint) || spr < 0) return;
    stripe_rows(mid, h * x->scale, &v0, &v1);
    cd_box_rows(x, spr, v0, v1, lx, ly, w, h * (v1 - v0), px, (py - v0) / (v1 - v0), flip,
                cd_mul(tint, paint_colour(x, p)), extraRot);
}

void cd_paint_box(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                  float py, int flip, uint32_t tint, float extraRot) {
    cd_box(x, spr, lx, ly, w, h, px, py, flip, tint, extraRot);
    cd_paint_band(x, p, spr, 0.5f, lx, ly, w, h, px, py, flip, tint, extraRot);
}

void cd_paint_native(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                     float py, int flip, uint32_t tint) {
    float sw = 0.0f, sh = 0.0f;
    cd_native(x, spr, lx, ly, w, h, px, py, flip, tint);
    if (!paint_stripe(p->paint) || spr < 0) return;
    draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    cd_paint_band(x, p, spr, 0.5f, lx, ly, sw / PARTS_PX_PER_M, sh / PARTS_PX_PER_M + CD_SEAM_PX / x->scale,
                  px, py, flip, tint, 0.0f);
}

// A landing leg turns about its hinge on screen (cd_draw_legs), so its stripe does too.
void cd_paint_leg(const CdCtx *x, const Part *p, int spr, Vec2f hinge, float rot, float k, float ky,
                  uint32_t tint) {
    float sw = 0.0f, sh = 0.0f, v0, v1;
    if (!paint_stripe(p->paint)) return;
    draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    stripe_rows(0.5f, sh * ky, &v0, &v1);
    draw_sprite_rows(SHEET_PARTS, spr, v0, v1, hinge.x, hinge.y, 0.5f, (1.0f - LEG_HINGE - v0) / (v1 - v0),
                     rot, k, ky, cd_mul(tint, paint_colour(x, p)), p->flip != 0);
}
