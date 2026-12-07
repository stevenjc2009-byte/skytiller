// craftdraw_int.h - internals shared by craftdraw*.c (render agent only).
#ifndef SKY_CRAFTDRAW_INT_H
#define SKY_CRAFTDRAW_INT_H

#include <stdint.h>
#include "craftdraw.h"
#include "../gfx/draw.h"
#include "../gfx/sprites.h"

// Part sprites draw at cam.scale / PARTS_PX_PER_M (sprites.h, 32 px per metre).

// Local craft metres -> screen, precomputed once per craft.
typedef struct {
    const Camera *cam;
    const Craft *c;
    float bx, by;     // craft origin (local com, or local 0,0 in CD_LOCAL) in screen-rotated metres
    float ox, oy;     // local point that maps to (bx, by)
    float ca, sa;     // cos/sin of (craft rot - camera rot)
    float srot;       // draw_sprite rotation (clockwise)
    float scale;      // px per m
    float alpha;      // 0..1 overall (always 1 now; the fx read it)
    Vec2d airVel;     // craft velocity relative to its SOI body (world frame)
    Vec2f airDir;     // unit air-relative velocity in LOCAL craft axes (0,0 if slow)
    float speed;      // |airVel|
    double t;
    int flags;
    float day;        // 0 night .. 1 day where the craft is: one value per drawn craft (cd_ctx_day); 1 until set
} CdCtx;

// Stacked parts overlap by half of this many screen pixels at each end: without it a joint can fall
// between two pixels and a line of sky shows through.
#define CD_SEAM_PX 0.6f

static inline Vec2f cd_pt(const CdCtx *x, float lx, float ly) {
    float dx = lx - x->ox, dy = ly - x->oy;
    float rx = x->bx + dx * x->ca - dy * x->sa, ry = x->by + dx * x->sa + dy * x->ca;
    return v2f(x->cam->cx + rx * x->scale, x->cam->cy - ry * x->scale);
}
// Local direction -> screen direction (unit stays unit, y down).
static inline Vec2f cd_dir(const CdCtx *x, float lx, float ly) {
    return v2f(lx * x->ca - ly * x->sa, -(lx * x->sa + ly * x->ca));
}

void cd_ctx_init(CdCtx *x, const Camera *cam, const Craft *c, double t, int flags);
// Fills x->day for the craft (craftdraw_day.c). Once per drawn craft per frame: every part and the lamp read it.
void cd_ctx_day(CdCtx *x);

// Sprite index in SHEET_PARTS by name (cached), -1 if the atlas lacks it.
int cd_sprite(const char *name);
int cd_part_sprite(int def);

// Sprite (or a shaded grey box when spr < 0) fitted to w x h metres; pivot
// (px, py) in 0..1 of the box lands on local point (lx, ly). extraRot is
// added clockwise on screen (for struts).
void cd_box(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py,
            int flip, uint32_t tint, float extraRot);
// Sprite at its native resolution (uniform cam.scale / PARTS_PX_PER_M), pivot
// (px, py) on local (lx, ly); grey box of w x h metres when spr < 0.
void cd_native(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py,
               int flip, uint32_t tint);
// cd_box showing only the rows v0..v1 of the sprite (w x h = size of that slice).
void cd_box_rows(const CdCtx *x, int spr, float v0, float v1, float lx, float ly, float w, float h,
                 float px, float py, int flip, uint32_t tint, float extraRot);

// Per-channel multiply of two colours (tints).
static inline uint32_t cd_mul(uint32_t a, uint32_t b) {
    uint32_t r = ((a & 255) * (b & 255)) / 255, g = (((a >> 8) & 255) * ((b >> 8) & 255)) / 255;
    uint32_t bl = (((a >> 16) & 255) * ((b >> 16) & 255)) / 255, al = ((a >> 24) * (b >> 24)) / 255;
    return r | (g << 8) | (bl << 16) | (al << 24);
}

// Colour with alpha scaled.
static inline uint32_t cd_rgba(uint32_t r, uint32_t g, uint32_t b, float a) {
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    return RGBA(r, g, b, (uint32_t)(a * 255.0f));
}

// craftdraw_dev.c - chutes, legs, fairing shells.
void cd_draw_canopy(const CdCtx *x, const Part *p);
// Once per drawn craft after its canopies: spots torn-off chutes, draws their ghosts.
void cd_chute_frame(const CdCtx *x);
void cd_draw_legs(const CdCtx *x, const Part *p, uint32_t tint);
void cd_draw_shell(const CdCtx *x, const Part *p, uint32_t tint);
// craftdraw_fx.c - flames, plasma, hot glow, jetpack puff.
void cd_draw_flames(const CdCtx *x);
// craftdraw_flame.c - one bell's exhaust. (lx, ly) = bell mouth, sg = +1 blowing to local -y, -1
// the other way; wn = mouth width (m), press = air pressure fraction, pass 0 = normal, 1 = additive.
void cd_flame(const CdCtx *x, int pass, int share, float lx, float ly, float sg, float wn, float thr, float press, int srb,
              uint32_t seed);
// One triangle with a colour at each corner.
void cd_tri(Vec2f a, uint32_t ca, Vec2f b, uint32_t cb, Vec2f c, uint32_t cc);
void cd_draw_plasma(const CdCtx *x);
void cd_draw_jetpack(const CdCtx *x);
// Multiplicative hot tint for a part from its temperature (white when cool).
uint32_t cd_heat_tint(const Part *p);
// Atmospheric pressure at the craft as a fraction of sea level (1 in CD_LOCAL).
float cd_pressure_frac(const CdCtx *x);
// craftdraw_dep.c - deployed looks: solar wings, drill shaft, lamp light, RCS puffs, flag.
void cd_draw_solar(const CdCtx *x, const Part *p, uint32_t tint);   // before the body
void cd_draw_drill(const CdCtx *x, const Part *p, uint32_t tint);   // before the body
int cd_draw_antenna(const CdCtx *x, const Part *p, uint32_t tint);   // 1 = drew the whole part (open)
// 0 = night .. 1 = day where the craft is (shadowed in orbit counts as night); 1 in the builder. Reads x->day.
float cd_day(const CdCtx *x);
void cd_draw_lamp(const CdCtx *x, const Part *p);                   // after the body (additive)
void cd_draw_flag(const CdCtx *x, const Part *p, uint32_t tint);    // after the body
void cd_draw_rcs(const CdCtx *x);                                    // once per craft
// craftdraw_paint.c - rocket paint. cd_paint_box / _native: cd_box / cd_native and then the part's stripe.
uint32_t cd_paint_tint(const CdCtx *x, const Part *p, uint32_t tint);   // tint with a solid paint in it
uint8_t cd_ghost_paint(void);
void cd_paint_band(const CdCtx *x, const Part *p, int spr, float mid, float lx, float ly, float w, float h,
                   float px, float py, int flip, uint32_t tint, float extraRot);
void cd_paint_box(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                  float py, int flip, uint32_t tint, float extraRot);
void cd_paint_native(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                     float py, int flip, uint32_t tint);
void cd_paint_leg(const CdCtx *x, const Part *p, int spr, Vec2f hinge, float rot, float k, float ky,
                  uint32_t tint);
// The painted part whose sprites are being drawn (NULL = none / unpainted): cd_box, cd_box_rows and cd_native
// draw its solid colour over every sprite that has a paint mask (the hull only).
void cd_paint_begin(const Part *p);
void cd_paint_end(void);
void cd_paint_over_box(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py, int flip,
                       uint32_t tint, float extraRot);
void cd_paint_over_rows(const CdCtx *x, int spr, float v0, float v1, float lx, float ly, float w, float h, float px,
                        float py, int flip, uint32_t tint, float extraRot);

#endif
