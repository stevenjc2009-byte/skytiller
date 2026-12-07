// test_body_cache.c - body_pos keeps a small per-body cache keyed on the bit pattern of t (perf: the
// renderer asks for all 18 positions at one t several times a frame). Every answer must be bit-for-bit
// what the plain uncached walk up the parent chain gives, whatever order the calls come in.
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "sim/bodies.h"

// The uncached original, restated: same operations in the same order (child offset first, parents after).
static Vec2d ref_pos(int id, double t) {
    Vec2d p = v2d(0.0, 0.0);
    while (id > 0 && id < BODY_COUNT) {
        const Body *b = &g_bodies[id];
        double n = (b->parent < 0 || b->orbitRadius <= 0.0)
            ? 0.0
            : sqrt(g_bodies[b->parent].gm / (b->orbitRadius * b->orbitRadius * b->orbitRadius));
        double ang = b->phase0 + n * t;
        p.x += b->orbitRadius * cos(ang);
        p.y += b->orbitRadius * sin(ang);
        id = b->parent;
    }
    return p;
}

static uint64_t bits(double d) { uint64_t u; memcpy(&u, &d, sizeof u); return u; }

static int same(Vec2d a, Vec2d b) { return bits(a.x) == bits(b.x) && bits(a.y) == bits(b.y); }

static uint32_t s_rng = 12345u;
static double rnd(void) {   // 0..1, deterministic
    s_rng = s_rng * 1664525u + 1013904223u;
    return (double)(s_rng >> 8) / 16777216.0;
}

TEST(body_pos_cache_matches_plain_walk_random_t) {
    int i, k, bad = 0;
    for (i = 0; i < 300; i++) {
        double t = (rnd() - 0.2) * 5e8;
        for (k = 0; k < BODY_COUNT; k++) {
            Vec2d a = body_pos(k, t), b = body_pos(k, t), r = ref_pos(k, t);   // miss, then hit
            if (!same(a, r) || !same(b, r)) bad++;
        }
    }
    CHECK_MSG(bad == 0, "%d positions differ from the uncached walk", bad);
}

TEST(body_pos_cache_is_keyed_on_exact_t_bits) {
    // t and its neighbours one ulp up / down, and the sign of zero: each must give its own answer.
    static const double base[] = { 0.0, 1.0, 123456.0, 1.5e7, -3.25e6, 4.4e8 };
    int i, k, bad = 0;
    for (i = 0; i < (int)(sizeof base / sizeof base[0]); i++) {
        double ts[4];
        int j;
        ts[0] = base[i];
        ts[1] = nextafter(base[i], 1e300);
        ts[2] = nextafter(base[i], -1e300);
        ts[3] = -base[i];
        for (j = 0; j < 4; j++) {
            for (k = 0; k < BODY_COUNT; k++) {
                // Interleave: ask for t[j], then a different t, then t[j] again (a one-slot cache would lose it).
                Vec2d a = body_pos(k, ts[j]);
                Vec2d mid = body_pos(k, ts[(j + 1) % 4]);
                Vec2d b = body_pos(k, ts[j]);
                if (!same(a, ref_pos(k, ts[j])) || !same(b, ref_pos(k, ts[j])) ||
                    !same(mid, ref_pos(k, ts[(j + 1) % 4]))) bad++;
            }
        }
    }
    CHECK_MSG(bad == 0, "%d positions wrong when t changes by one bit", bad);
}

TEST(body_pos_cache_keeps_bodies_apart_at_one_t) {
    // One t, bodies asked in a scrambled order and repeatedly: a cache that ignored the body id would
    // hand the last body's answer to the next.
    int i, k, bad = 0;
    for (i = 0; i < 50; i++) {
        double t = rnd() * 3e8;
        for (k = 0; k < 3 * BODY_COUNT; k++) {
            int id = (k * 7 + i) % BODY_COUNT;
            if (!same(body_pos(id, t), ref_pos(id, t))) bad++;
        }
    }
    CHECK_MSG(bad == 0, "%d positions answered for the wrong body", bad);
}

TEST(body_pos_cache_edges) {
    // Out-of-range ids and the Sun stay at the origin, before and after a cached call.
    Vec2d z = v2d(0.0, 0.0);
    (void)body_pos(BODY_MOON, 99.0);
    CHECK(same(body_pos(BODY_SUN, 99.0), z));
    CHECK(same(body_pos(-1, 99.0), z));
    CHECK(same(body_pos(BODY_COUNT, 99.0), z));
    CHECK(same(body_pos(BODY_COUNT + 5, 99.0), z));
    // A cached value is not changed by the caller changing its copy.
    {
        Vec2d a = body_pos(BODY_EARTH, 777.0), c;
        a.x += 1.0;
        c = body_pos(BODY_EARTH, 777.0);
        CHECK(same(c, ref_pos(BODY_EARTH, 777.0)));
    }
}
