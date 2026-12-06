// rocks_geom.c - where the loose rocks lie (no citro2d; host-tested). See rocks.h.
#include <math.h>
#include "rocks.h"
#include "../core/mathx.h"
#include "../core/vec.h"
#include "../sim/terrain.h"

double rock_chance(int body) {
    switch (body) {
    case BODY_MOON: case BODY_MERCURY: case BODY_CALLISTO: return 0.34;
    case BODY_MARS: return 0.42;
    case BODY_PHOBOS: case BODY_DEIMOS: case BODY_CERES: case BODY_VESTA: case BODY_EROS: return 0.36;
    case BODY_VENUS: return 0.32;
    case BODY_TITAN: return 0.38;     // water ice cobbles
    case BODY_IO: case BODY_GANYMEDE: return 0.26;
    case BODY_EUROPA: return 0.10;
    case BODY_EARTH: return 0.05;
    default: return 0.0;     // gas giants, the Sun
    }
}

long long rock_slots(double radius) {
    long long n = (long long)(SKY_TAU * radius / ROCK_SLOT);
    return n < 1 ? 1 : n;
}

double rock_sample(double ang, double ang0, double step, int n) {
    double f = fmod(ang - ang0, SKY_TAU);
    if (f < 0.0) f += SKY_TAU;
    f /= step;
    return f > (double)(n - 1) ? -1.0 : f;
}

int rock_slot(int body, long long k, Rock *out) {
    double R = g_bodies[body].radius, dA;
    long long N = rock_slots(R);
    uint32_t h;
    int n = 0, want;
    if (!g_bodies[body].hasSurface) return 0;
    k %= N;
    if (k < 0) k += N;
    dA = SKY_TAU / (double)N;
    h = hash32_2(g_bodies[body].seed ^ 0x70c5u, (uint32_t)k);
    if (hash_unit(h) >= rock_chance(body)) return 0;
    want = 1 + (int)(hash_unit(hash32(h ^ 11u)) * hash_unit(hash32(h ^ 12u)) * (double)ROCK_PER);
    for (int i = 0; i < want && i < ROCK_PER; i++) {
        uint32_t q = hash32_2(h, (uint32_t)i + 77u);
        Rock *r = &out[n];
        double u = hash_unit(hash32(q ^ 3u));
        r->ang = ((double)k + 0.1 + 0.8 * hash_unit(q)) * dA;
        // Near the launch pad the ground is kept clear; nothing lies under the sea.
        if (body == BODY_EARTH) {
            int near = 0;
            for (int pad = 0; pad < terrain_pads(); pad++)
                if (fabs(r->ang - terrain_pad_angle(pad)) * R < TERRAIN_PAD_HALFWIDTH + 60.0) near = 1;
            if ((terrain_pad_angle(0) - r->ang) * R > 0.0 && (terrain_pad_angle(0) - r->ang) * R < TERRAIN_STRIP_LEN + 60.0)
                near = 1;   // and off the runway
            if (near) continue;
        }
        if (terrain_sea_at(body, r->ang)) continue;
        // Mostly small stones; about one slot in eight has a boulder. The art is 32 px/m.
        if (u > 0.87 && i == 0) {
            r->pic = (int)(hash32(q ^ 5u) % ROCK_BIG);
            r->size = 2.0f * (0.8f + 0.5f * (float)hash_unit(hash32(q ^ 6u)));
        } else {
            r->pic = ROCK_BIG + (int)(hash32(q ^ 5u) % 8u);
            r->size = 0.5f + 1.0f * (float)u;
        }
        r->flip = (int)(hash32(q ^ 7u) & 1u);
        r->tone = 0.82f + 0.26f * (float)hash_unit(hash32(q ^ 8u));
        r->tilt = 0.22f * (float)hash_signed(hash32(q ^ 9u));
        n++;
    }
    return n;
}
