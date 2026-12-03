// terrain_hash.h - FNV-1a over the terrain height and slope sampled around the whole Earth circle
// (uniform, plus dense around the launch pad and around the spot 600 m of arc beside it). Used by
// test_terrain_pads.c; the stored value was taken from the code BEFORE the second pad existed.
#ifndef SKY_TERRAIN_HASH_H
#define SKY_TERRAIN_HASH_H

#include <stdint.h>
#include <string.h>
#include "sim/bodies.h"
#include "sim/terrain.h"

static inline void th_mix(uint64_t *h, double v) {
    uint64_t u;
    memcpy(&u, &v, 8);
    for (int i = 0; i < 8; i++) { *h ^= (u >> (8 * i)) & 0xFFu; *h *= 1099511628211ull; }
}

static inline uint64_t terrain_pad_hash(void) {
    uint64_t h = 14695981039346656037ull;
    double R = g_bodies[BODY_EARTH].radius, sl, c0 = TERRAIN_PAD_ANGLE, c1 = TERRAIN_PAD_ANGLE + 600.0 / R;
    for (int i = 0; i < 200000; i++) {
        double a = (double)i * (6.283185307179586 / 200000.0);
        th_mix(&h, terrain_height_slope(BODY_EARTH, a, &sl));
        th_mix(&h, sl);
    }
    for (int i = -2000; i <= 2000; i++) {
        double d = (double)i * 0.25 / R;
        th_mix(&h, terrain_height_slope(BODY_EARTH, c0 + d, &sl));
        th_mix(&h, sl);
        th_mix(&h, terrain_height_slope(BODY_EARTH, c1 + d, &sl));
        th_mix(&h, sl);
    }
    return h;
}

#endif
