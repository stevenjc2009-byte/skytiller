// craftdraw_paint.c - rocket paint (NEW-9, stage 3 2026-12-07). A painted part is drawn as built, and then
// its paint mask (gfx/pmask, tools/art/pmask.py: only the hull, in the hull's own shade) is drawn over it
// in the colour, so windows, engine bells, lights and dark details keep their colour. A pattern is the
// mask drawn in pieces (paint.h paint_pattern_rects), each in the colour, the pattern's dark, or white
// (= the hull as built). A part that is heating up loses its paint colour (paint.h), so it glows like a
// bare one. Without the mask sheets (romfs missing them): the old way, the whole sprite tinted.
#include "craftdraw_int.h"
#include "../gfx/draw_cut.h"
#include "../gfx/gfx.h"
#include "../sim/paint.h"

#define STRIPE_SHARE 0.22f   // of the art's height
#define STRIPE_MIN_PX 3.0f   // small parts: still wide enough to see ...
#define STRIPE_MAX 0.4f      // ... without turning the stripe into a coat of paint

static uint8_t s_ghost;
static const Part *s_cur;   // the painted part whose sprites are being drawn (cd_paint_begin)

void craftdraw_ghost_paint(uint8_t paint) { s_ghost = paint; }
uint8_t cd_ghost_paint(void) { return s_ghost; }

void cd_paint_begin(const Part *p) { s_cur = p && p->paint ? p : NULL; }
void cd_paint_end(void) { s_cur = NULL; }

static int mask_ready(void) { return gfx_sheet_count(SHEET_PMASK) == SPR_MASK_COUNT; }
static int mask_of(int spr) { return mask_ready() && spr >= 0 && spr < SPR_PARTS_COUNT ? g_spr_mask[spr] : -1; }

static float heat_of(const CdCtx *x, const Part *p) {
    float max = g_parts[p->def].maxTemp;
    return (x->flags & CD_PLASMA) && max > 0.0f ? p->temp / max : 0.0f;
}

static uint32_t paint_colour(const CdCtx *x, const Part *p) {
    int c[3];
    paint_rgb(p->paint, heat_of(x, p), c);
    return RGB((uint32_t)c[0], (uint32_t)c[1], (uint32_t)c[2]);
}

// What a pattern piece is drawn in: the colour, the dark, or the bare hull.
static uint32_t slot_colour(const CdCtx *x, const Part *p, int slot, uint32_t tint) {
    int c[3];
    if (slot == PAINT_SLOT_BARE) return tint;
    paint_rgb((uint8_t)(slot == PAINT_SLOT_DARK ? PAINT_COLORS : paint_color(p->paint)), heat_of(x, p), c);
    return cd_mul(tint, RGB((uint32_t)c[0], (uint32_t)c[1], (uint32_t)c[2]));
}

uint32_t cd_paint_tint(const CdCtx *x, const Part *p, uint32_t tint) {
    if (!p->paint || paint_stripe(p->paint) || mask_ready()) return tint;   // the mask draws the colour
    return cd_mul(tint, paint_colour(x, p));
}

// The rows of the stripe around `mid` (0 = top of the art, 1 = bottom) on art `hpx` screen px high.
static void stripe_rows(float mid, float hpx, float *v0, float *v1) {
    float s = STRIPE_SHARE;
    if (s * hpx < STRIPE_MIN_PX) s = hpx > STRIPE_MIN_PX / STRIPE_MAX ? STRIPE_MIN_PX / hpx : STRIPE_MAX;
    *v0 = mid - s * 0.5f;
    *v1 = mid + s * 0.5f;
}

// One piece u0..u1 x v0..v1 of sprite `spr`'s mask. The sprite is drawn the way cd_box draws it: w x h
// metres, pivot (px, py) of the whole sprite on local (lx, ly).
static void mask_piece(const CdCtx *x, int mi, float sw, float sh, float u0, float v0, float u1, float v1, float lx,
                       float ly, float w, float h, float px, float py, int flip, uint32_t col, float extraRot) {
    Vec2f s = cd_pt(x, lx, ly);
    float pxf = flip ? 1.0f - px : px;                  // the pivot as drawn (the art is mirrored about it)
    float du0 = flip ? 1.0f - u1 : u0, du1 = flip ? 1.0f - u0 : u1;   // the piece as drawn
    draw_sprite_cut(SHEET_PMASK, mi, u0, v0, u1, v1, s.x, s.y, (pxf - du0) / (du1 - du0), (py - v0) / (v1 - v0),
                    x->srot + extraRot, w * x->scale / sw, h * x->scale / sh, col, flip != 0);
}

static int sprite_dims(int spr, float *sw, float *sh) {
    draw_sprite_size(SHEET_PARTS, spr, sw, sh);
    return *sw > 0.0f && *sh > 0.0f;
}

// The stripe: a band of the mask around `mid`.
static void stripe_piece(const CdCtx *x, const Part *p, int spr, float mid, float lx, float ly, float w, float h,
                         float px, float py, int flip, uint32_t tint, float extraRot) {
    float sw, sh, v0, v1;
    int mi = mask_of(spr);
    if (!sprite_dims(spr, &sw, &sh)) return;
    stripe_rows(mid, h * x->scale, &v0, &v1);
    if (mi < 0 && !mask_ready()) {   // no masks: the band of the sprite itself, tinted
        cd_box_rows(x, spr, v0, v1, lx, ly, w, h * (v1 - v0), px, (py - v0) / (v1 - v0), flip,
                    cd_mul(tint, paint_colour(x, p)), extraRot);
        return;
    }
    if (mi < 0) return;
    mask_piece(x, mi, sw, sh, 0.0f, v0, 1.0f, v1, lx, ly, w, h, px, py, flip, slot_colour(x, p, PAINT_SLOT_COLOR, tint), extraRot);
}

void cd_paint_band(const CdCtx *x, const Part *p, int spr, float mid, float lx, float ly, float w, float h,
                   float px, float py, int flip, uint32_t tint, float extraRot) {
    if (!paint_stripe(p->paint) || spr < 0) return;
    stripe_piece(x, p, spr, mid, lx, ly, w, h, px, py, flip, tint, extraRot);
}

// The pieces of a pattern past the stripe, after the colour over the whole hull (cd_paint_over_*).
static void pattern_pieces(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                           float py, int flip, uint32_t tint, float extraRot) {
    PaintRect r[PAINT_RECTS_MAX];
    float sw, sh;
    int mi = mask_of(spr), n = paint_pattern_rects(paint_pattern(p->paint), r);
    if (mi < 0 || !sprite_dims(spr, &sw, &sh)) return;
    for (int i = 1; i < n; i++)   // piece 0 is the whole hull in the colour: cd_paint_over_box drew it
        mask_piece(x, mi, sw, sh, r[i].u0, r[i].v0, r[i].u1, r[i].v1, lx, ly, w, h, px, py, flip,
                   slot_colour(x, p, r[i].slot, tint), extraRot);
}

static void non_solid(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px, float py,
                      int flip, uint32_t tint, float extraRot) {
    int pat = paint_pattern(p->paint);
    if (pat == PAT_STRIPE) stripe_piece(x, p, spr, 0.5f, lx, ly, w, h, px, py, flip, tint, extraRot);
    else if (pat > PAT_STRIPE) pattern_pieces(x, p, spr, lx, ly, w, h, px, py, flip, tint, extraRot);
}

// ---- the colour, over any sprite of the painted part ---------------------------------------------------
// Every pattern but the stripe starts with the whole hull in the colour (its first piece), so a part's other
// sprites (a shell's cap, solar wings) wear that colour too.

static int solid_now(int spr) { return s_cur && paint_pattern(s_cur->paint) != PAT_STRIPE && mask_of(spr) >= 0; }

void cd_paint_over_box(const CdCtx *x, int spr, float lx, float ly, float w, float h, float px, float py, int flip,
                       uint32_t tint, float extraRot) {
    float sw, sh;
    if (!solid_now(spr) || !sprite_dims(spr, &sw, &sh)) return;
    mask_piece(x, mask_of(spr), sw, sh, 0.0f, 0.0f, 1.0f, 1.0f, lx, ly, w, h, px, py, flip,
               slot_colour(x, s_cur, PAINT_SLOT_COLOR, tint), extraRot);
}

void cd_paint_over_rows(const CdCtx *x, int spr, float v0, float v1, float lx, float ly, float w, float h, float px,
                        float py, int flip, uint32_t tint, float extraRot) {
    float sw, sh;
    Vec2f s;
    if (!solid_now(spr) || !sprite_dims(spr, &sw, &sh) || v1 - v0 < 0.001f) return;
    s = cd_pt(x, lx, ly);
    draw_sprite_cut(SHEET_PMASK, mask_of(spr), 0.0f, v0, 1.0f, v1, s.x, s.y, flip ? 1.0f - px : px, py,
                    x->srot + extraRot, w * x->scale / sw, h * x->scale / (sh * (v1 - v0)),
                    slot_colour(x, s_cur, PAINT_SLOT_COLOR, tint), flip != 0);
}

void cd_paint_box(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                  float py, int flip, uint32_t tint, float extraRot) {
    cd_box(x, spr, lx, ly, w, h, px, py, flip, tint, extraRot);
    if (spr >= 0 && paint_pattern(p->paint) != PAT_SOLID) non_solid(x, p, spr, lx, ly, w, h, px, py, flip, tint, extraRot);
}

void cd_paint_native(const CdCtx *x, const Part *p, int spr, float lx, float ly, float w, float h, float px,
                     float py, int flip, uint32_t tint) {
    float sw = 0.0f, sh = 0.0f;
    cd_native(x, spr, lx, ly, w, h, px, py, flip, tint);
    if (spr < 0 || paint_pattern(p->paint) == PAT_SOLID) return;
    draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    non_solid(x, p, spr, lx, ly, sw / PARTS_PX_PER_M, sh / PARTS_PX_PER_M + CD_SEAM_PX / x->scale, px, py, flip, tint, 0.0f);
}

// A landing leg turns about its hinge on screen (cd_draw_legs), so its mask does too: the solid colour
// stretches like the leg (ky = the base's, passed as kyBase), a stripe stays at the leg's own length (ky).
void cd_paint_leg(const CdCtx *x, const Part *p, int spr, Vec2f hinge, float rot, float k, float ky,
                  uint32_t tint) {
    float sw = 0.0f, sh = 0.0f, v0, v1;
    int mi = mask_of(spr);
    if (!p->paint) return;
    draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
    if (!paint_stripe(p->paint)) {
        if (mi >= 0)
            draw_sprite_cut(SHEET_PMASK, mi, 0.0f, 0.0f, 1.0f, 1.0f, hinge.x, hinge.y, 0.5f, 1.0f - LEG_HINGE, rot, k,
                            k * part_leg_stretch(p), slot_colour(x, p, PAINT_SLOT_COLOR, tint), p->flip != 0);
        return;
    }
    stripe_rows(0.5f, sh * ky, &v0, &v1);
    if (mi >= 0)
        draw_sprite_cut(SHEET_PMASK, mi, 0.0f, v0, 1.0f, v1, hinge.x, hinge.y, 0.5f, (1.0f - LEG_HINGE - v0) / (v1 - v0), rot, k,
                        ky, slot_colour(x, p, PAINT_SLOT_COLOR, tint), p->flip != 0);
    else if (!mask_ready())
        draw_sprite_rows(SHEET_PARTS, spr, v0, v1, hinge.x, hinge.y, 0.5f, (1.0f - LEG_HINGE - v0) / (v1 - v0),
                         rot, k, ky, cd_mul(tint, paint_colour(x, p)), p->flip != 0);
}
