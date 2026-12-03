// planettex.h - how a planet disc (map view, far flight views) is dressed: a small
// pixel-art texture (every body has its own) that fades to the
// flat map colour as the disc grows, and a soft rim shadow on the side away from the
// Sun. The face itself is fully lit: no terminator line through the middle.
// Textures: romfs:/gfx/planets.t3x (gfx/planets.t3s, made by tools/art/planet_earth.py and
// tools/art/planet_bodies.py: 15 x 64 x 64 RGBA8),
// loaded here, sampled nearest-neighbour (chunky pixels).
#ifndef SKY_PLANETTEX_H
#define SKY_PLANETTEX_H

// ---- pure (planettex_geom.c, host-tested by tests/test_planettex.c) ----

// Width of the rim shadow band as a fraction of the disc radius, and its darkest alpha.
#define PT_RIM_W 0.22f
#define PT_RIM_MAX 0.62f
// How much larger the texture is drawn underneath itself to fill the disc up to its round edge.
#define PT_FILL 1.03f
// Darkness (alpha 0..PT_RIM_MAX of a black overlay) at the rim point whose outward unit
// normal is (nx, ny), with (sx, sy) the unit direction toward the Sun (same frame).
// 0 on the Sun side; rises smoothly to PT_RIM_MAX on the side facing away from the Sun.
float pt_rim_dark(float nx, float ny, float sx, float sy);
// Opacity of a planet texture on a disc of radius rpx screen px: fades in from 3 to 6 px
// (sub-pixel discs stay a plain dot) and out from PT_TEX_FADE0 to PT_TEX_FADE1 px, where the
// ground texture (groundtex.h) takes over: a body is never plain.
#define PT_TEX_FADE0 300.0f
#define PT_TEX_FADE1 460.0f
float pt_tex_alpha(float rpx);
// Atlas index of the body's texture, -1 = none (not a body).
int pt_tex_index(int body);

// ---- drawing (planettex.c, 3DS only) ----

// Dress a disc already filled in the body's flat colour: texture (if the body has one)
// then the rim shadow (none for the Sun). (cx, cy) centre px, r radius px, (sx, sy) unit
// Sun direction on screen (y down), rot = screen rotation of the world's +x axis
// (citro2d angle, + = clockwise), alpha 0..1 for cross-fades.
void planettex_draw(int body, float cx, float cy, float r, float sx, float sy, float rot, float alpha);
// The texture alone (no rim shadow), over ground seen from far off.
void planettex_over(int body, float cx, float cy, float r, float rot, float alpha);

#endif
