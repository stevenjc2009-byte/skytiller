// groundtex.h - pixel texture over a body's ground close up (and over its limb from orbit).
// The texture is fixed to the world: columns of GT_COL texels along the surface, rows of one
// texel along the radius. A texel is a power of two metres, 2 to 4 px on screen; zooming
// cross-fades to the next size.
#ifndef SKY_GROUNDTEX_H
#define SKY_GROUNDTEX_H

#include "planetdraw_int.h"

#define GT_N 128      // texels across a tile
#define GT_COL 4      // texels across one drawn column

// ---- pure (groundtex_geom.c, host-tested by tests/test_groundtex.c) ----

// Texel size for a zoom (px per m): *texel (m) is 2..4 px; *fine = its opacity, the next
// size up (2 x texel) has 1 - *fine.
void gt_level(float scale, double *texel, float *fine);
// Columns around a body of radius r (a multiple of GT_N / GT_COL, so the tile closes up).
int gt_columns(double radius, double texel);
// Which ground texture a body uses (index in gfx/ground.t3s).
int gt_kind(int body);
// Opacity on a body whose disc radius is rpx px on screen: 0 while the planet disc texture
// shows, 1 close up.
float gt_alpha(float rpx);
// Width (px) of a strip whose top is at radius r, columns dA apart: as wide as its top needs (it
// closes in going down) and GT_OVER more, so that neighbours whose corners are rounded to the
// GPU's 1/16 px grid never leave a gap. The depth test keeps the overlap from showing twice.
#define GT_OVER 0.25f
float gt_strip_w(double dA, double r, double scale);
// Lowest of n samples g (spacing 1) over the span f0..f1 (sample numbers, linear between).
double gt_low(const float *g, int n, double f0, double f1);

// ---- drawing (groundtex.c, 3DS only) ----

// rel = body centre - camera (m). n ground samples from angle ang0, `step` apart (rad): gr =
// ground height above the body radius (m), lit = ground brightness 0..1.
void groundtex_draw(const PdView *v, int body, Vec2d rel, double ang0, double step, const float *gr, int n,
                    const float *lit);

#ifdef __3DS__
#include <citro2d.h>
// Image i of gfx/ground.t3s (0 = missing).
int groundtex_image(int i, C2D_Image *img);
#endif

#endif
