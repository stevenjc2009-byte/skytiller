// rings.h - a planet's rings (Saturn): a flat disc seen at a slant, so on screen they are a
// squashed oval lying along the world's x axis, like the bands of the planet's texture. The
// far half is drawn before the planet and the near half after it.
// The shape is pure (rings_geom.c, host-tested by tests/test_rings.c), rings.c draws it.
#ifndef SKY_RINGS_H
#define SKY_RINGS_H

#include "planetdraw_int.h"

#define RING_TILT 0.309          // how far the oval is squashed: sine of the 18 degree tip the planet
                                 // textures are drawn with (tools/art/planet_earth.py LAT0)
#define RING_MAX_A 72            // most steps around, per half
#define RING_MAX_R 90            // most stops from the inner to the outer edge

// Outer edge of the body's rings (m from its centre), 0 = no rings.
double rings_outer(int body);
// How far the rings reach past the body's surface (m), 0 = no rings. For "is it on screen" tests.
double rings_margin(int body);

// See-through-ness 0..1 and colour at x planet radii from the centre (x < 1 or beyond the edge: 0).
float ring_alpha(double x);
PdCol ring_col(double x);

// One half of the rings as the grid that covers the screen.
typedef struct {
    int na, nr;                  // steps around, stops outward (na = 0: nothing on screen)
    int seg[RING_MAX_A];         // which steps are in view; step k runs from k to k + 1 times da
    double a0, da;               // angle of step 0 and the step (rad)
    double rr[RING_MAX_R];       // radius of each stop, m
    PdCol col[RING_MAX_R];
    float al[RING_MAX_R];
} RingMesh;

// front = 0: far half (world y > 0), 1: near half (y < 0).
void ring_mesh(const PdView *v, int body, Vec2d rel, int front, RingMesh *m);
// Camera-relative place of a ring point (angle a, radius r) and how brightly it is lit: the
// planet's shadow falls across the side away from the Sun (sun = unit direction to it).
Vec2d ring_point(Vec2d rel, double a, double r);
float ring_lit(int body, double a, double r, Vec2d sun);

// One row of the mesh at angle a: each stop's place on the screen and its colour.
void ring_row(const PdView *v, int body, Vec2d rel, Vec2d sun, const RingMesh *m, double a, Vec2f *p, uint32_t *col);

// Draw the far (front = 0) or near (front = 1) half. rel = body centre - camera.
void rings_draw(const PdView *v, int body, Vec2d rel, Vec2d sun, int front);

#endif
