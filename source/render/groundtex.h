// groundtex.h - texture over a body's ground close up (and over its limb from orbit).
// The ground is dressed by two layers of one tiling picture (gfx/gt_<kind>.t3s, 128 x 128, la8,
// smooth sampling, repeat). A layer is fixed to the world: its tile is 2^m metres tall and 2 pi R
// round / Nm (a whole number of tiles close up round the body). Zooming never swaps pictures:
// the two layers whose tiles bracket the zoom fade into each other linearly in the zoom's log, so
// the picture is a continuous function of position and zoom.
// Each terrain span carries one upright rectangle per layer, hung below the span's lower end and
// textured with its own world coordinates (no per-zoom snapping, no pieces).
#ifndef SKY_GROUNDTEX_H
#define SKY_GROUNDTEX_H

#include "planetdraw_int.h"

#define GT_TILE 128            // texels across a tile (square)
#define GT_KINDS 5             // soil, regolith, strata, ice, blotch
#define GT_TEX_BYTES (GT_TILE * GT_TILE * 2)   // la8, no mip levels
#define GT_TEX_BUDGET (256 * 1024)             // linear memory all ground tiles may take together
#define GT_CENTER 0.75f        // log2 of screen px per texel at which a layer is strongest
#define GT_OVER 0.25f          // px a rectangle reaches past its span (the GPU rounds to 1/16 px)
#define GT_SEAM_PX 2.0f        // largest shift between neighbours' pictures, px (see gt_plan)
#define GT_MAX_RECTS (PD_MAX_FINE + 2)

// ---- pure (groundtex_geom.c, host-tested by tests/test_groundtex.c) ----

typedef struct { int m; float w; } GtLayer;   // tile = 2^m metres, opacity weight 0..1

// The two layers bracketing a zoom (px per m): out[0] has the smaller tile (m), out[1] the next
// one up (m + 1); w0 + w1 = 1, each moving linearly with log2(scale). Returns how many have
// w >= 0.01 (those are first in out[]).
int gt_layers(float scale, GtLayer out[2]);
// Screen px per texel of layer m at this zoom.
double gt_texel_px(int m, double scale);
// Whole tiles round a body of radius r at layer m (>= 1).
int gt_tiles(double radius, int m);

// Which ground picture a body uses: one row per body, the table covers every BodyId.
typedef struct { int body; int kind; const char *file; } GtKindRow;
extern const GtKindRow g_gt_kinds[];
extern const int g_gt_kind_rows;
int gt_kind(int body);
// Opacity on a body whose disc radius is rpx px on screen: 0 while the planet disc texture
// shows, 1 close up.
float gt_alpha(float rpx);

// One drawn rectangle: hangs from its top middle (x, y), turned by rot, w x h px. u0..u1 / v0..v1
// are tile units (u grows to the right, v downwards; the tile repeats, so values past 1 are fine);
// ua/ub are the same u in whole-body units (not rebased), for seam checks. al / ar: opacity at the
// left / right edge (the Sun's light there). fade: 1 = cut short, fades out towards the bottom.
typedef struct {
    float x, y, w, h, rot;
    float u0, v0, u1, v1;
    double ua, ub;
    float al, ar;
    int fade;
    int span;   // the terrain span (sample number) it hangs below
} GtRect;

// Rectangles of layer m for the n ground samples (gr = height above radius m, lit 0..1) from
// angle ang0, `step` apart, seen in v; rel = body centre - camera. Only those on screen. A
// rectangle is cut where the pictures of neighbouring ones would be GT_SEAM_PX apart.
int gt_plan(const PdView *v, double radius, Vec2d rel, int m, double ang0, double step, const float *gr, int n,
            const float *lit, GtRect *out, int max);

// ---- drawing (groundtex.c, 3DS only) ----

void groundtex_draw(const PdView *v, int body, Vec2d rel, double ang0, double step, const float *gr, int n,
                    const float *lit);

#ifdef __3DS__
#include <citro2d.h>
// Image i of gfx/ground.t3s (0 = missing). The rocks' pictures (ROCK_IMG) live there.
int groundtex_image(int i, C2D_Image *img);
#endif

#endif
