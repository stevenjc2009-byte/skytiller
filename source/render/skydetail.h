// skydetail.h - extra sky: distant clouds you climb past (worlds with air) and the Milky Way.
// The cloud layer sits far behind the craft: it moves slowly with it (SK_PX px per metre at
// every zoom), so clouds drift down the screen on the way up and slide by in level flight.
#ifndef SKY_SKYDETAIL_H
#define SKY_SKYDETAIL_H

#include "planetdraw_int.h"

#define SK_PX 0.025f        // px on screen per metre climbed
#define SK_PXH 0.05f        // px per metre flown sideways
#define SK_SLOT 150.0f      // px between cloud slots
#define SK_PUFFS 7

typedef struct {
    float x, y, d;          // px from the cloud's middle (y up), puff size across (px)
    float a;                // 0..1
    float shade;            // 0 = lit top .. 1 = grey underside
} SkPuff;

typedef struct {
    float off;              // px from the start of its slot
    float alt;              // m
    int n;
    SkPuff p[SK_PUFFS];
} SkCloud;

// ---- pure (skydetail_geom.c, host-tested by tests/test_skydetail.c) ----
float sk_cover(int body);               // 0..1 that a slot has a cloud (0 = a world without clouds)
float sk_fade(int body, double alt);    // how strongly clouds show at a camera height (m)
long long sk_slots(int body);           // slots round a body
// Cloud of slot k in layer 0..1; 0 = none.
int sk_cloud(int body, long long k, int layer, SkCloud *out);
// Milky Way star i (unit disc like pd_star, along a band); bright 0..1.
#define SK_MILKY 150
void sk_milky(int i, float *ux, float *uy, float *bright);

// ---- drawing (skydetail.c, 3DS only) ----
// up = body centre -> camera (m, world axes); tilt = camera turn from "up" (rad).
void sk_draw_clouds(const PdView *v, int body, Vec2d up, float tilt, float night, double t);
// glow: the Sun's glow (pd_glow_fade); stars behind it fade out.
void sk_draw_milky(const PdView *v, float alpha, const float glow[4]);

#endif
