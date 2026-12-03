// rocks.h - loose rocks lying on rocky bodies: decoration only, fixed to the ground.
#ifndef SKY_ROCKS_H
#define SKY_ROCKS_H

#include "planetdraw_int.h"

#define ROCK_IMG 5           // image number in gfx/ground.t3s (after the ground textures)
#define ROCK_SLOT 9.0        // m of ground per slot (each holds up to ROCK_PER rocks)
#define ROCK_PER 3
#define ROCK_BIG 2           // pictures 0..1 are big (64 px cells), 2..9 small (32 px)

typedef struct {
    double ang;              // where (rad, 0 .. 2 pi)
    float size;              // m across its sheet cell
    int pic, flip;
    float tone;              // brightness 0.8..1.1
    float tilt;              // extra lean (rad)
} Rock;

// ---- pure (rocks_geom.c, host-tested by tests/test_rocks.c) ----
double rock_chance(int body);                           // 0..1 that a slot holds rocks
long long rock_slots(double radius);                    // slots around a body
// Rocks of slot k (any k, wraps round). Returns how many (0..ROCK_PER).
int rock_slot(int body, long long k, Rock *out);
// Sample number (0..n-1, fraction between samples) of angle ang on a grid starting at ang0,
// whatever whole turns apart they are; negative when it is off the grid.
double rock_sample(double ang, double ang0, double step, int n);

// ---- drawing (rocks.c, 3DS only): same arguments as groundtex_draw() ----
void rocks_draw(const PdView *v, int body, Vec2d rel, double ang0, double step, const float *gr, int n,
                const float *lit);

#endif
