// test_rocks.c - loose rocks: fixed to the ground, only where they belong, a sensible amount.
#include <math.h>
#include <string.h>
#include "t.h"
#include "core/mathx.h"
#include "core/vec.h"
#include "sim/terrain.h"
#include "render/rocks_geom.c"

TEST(rocks_fixed_and_in_slot) {
    for (int b = 1; b < BODY_COUNT; b++) {
        long long N = rock_slots(g_bodies[b].radius);
        double dA = SKY_TAU / (double)N;
        for (long long k = 0; k < 4000; k++) {
            Rock a[ROCK_PER], c[ROCK_PER], d[ROCK_PER];
            int n = rock_slot(b, k, a), m = rock_slot(b, k, c), w = rock_slot(b, k - N, d);
            CHECK(n >= 0 && n <= ROCK_PER && n == m && n == w);
            for (int i = 0; i < n; i++) {
                CHECK(a[i].ang == c[i].ang && a[i].ang == d[i].ang && a[i].size == d[i].size);
                CHECK(a[i].ang >= (double)(k % N) * dA && a[i].ang <= (double)(k % N + 1) * dA);
                CHECK(a[i].size >= 0.3f && a[i].size < 3.5f && a[i].pic >= 0 && a[i].pic < 10);
                CHECK(a[i].tone > 0.8f && a[i].tone < 1.1f && fabsf(a[i].tilt) < 0.25f);
                CHECK((a[i].pic < ROCK_BIG) == (a[i].size > 1.5f));
            }
        }
    }
}

TEST(rocks_amount) {
    for (int b = 0; b < BODY_COUNT; b++) {
        int rocks = 0, big = 0, slots = 0;
        long long N = rock_slots(g_bodies[b].radius);
        for (long long k = 0; k < 20000 && k < N; k++) {
            Rock r[ROCK_PER];
            int n = rock_slot(b, k, r);
            rocks += n;
            slots++;
            for (int i = 0; i < n; i++) big += r[i].pic < ROCK_BIG;
        }
        if (!g_bodies[b].hasSurface) { CHECK(rocks == 0); continue; }
        if (b == BODY_EARTH) { CHECK(rocks < slots / 8); continue; }
        // Now and then, not a carpet: 1 rock per 15..150 m, boulders rare.
        double per = slots * ROCK_SLOT / (rocks > 0 ? rocks : 1);
        CHECK_MSG(per > 15.0 && per < 150.0, "%s: a rock every %g m", g_bodies[b].name, per);
        CHECK_MSG(big > 0 && big * 8 < rocks, "%s: %d boulders of %d", g_bodies[b].name, big, rocks);
    }
}

TEST(rocks_clear_of_pad_and_sea) {
    long long N = rock_slots(g_bodies[BODY_EARTH].radius), pad = N / 4;
    int seen = 0;
    for (long long k = pad - 400; k < pad + 400; k++) {
        Rock r[ROCK_PER];
        int n = rock_slot(BODY_EARTH, k, r);
        for (int i = 0; i < n; i++)
            CHECK(fabs(r[i].ang - TERRAIN_PAD_ANGLE) * g_bodies[BODY_EARTH].radius > TERRAIN_PAD_HALFWIDTH + 20.0);
    }
    for (long long k = 0; k < N; k += 3) {
        Rock r[ROCK_PER];
        int n = rock_slot(BODY_EARTH, k, r);
        for (int i = 0; i < n; i++) { CHECK(!terrain_sea_at(BODY_EARTH, r[i].ang)); seen++; }
    }
    CHECK_MSG(seen > 100, "only %d rocks on all of Earth", seen);
}

TEST(rocks_sample) {
    CHECK(fabs(rock_sample(1.5, 1.0, 0.1, 11) - 5.0) < 1e-9);
    CHECK(fabs(rock_sample(0.2, SKY_TAU - 0.3, 0.1, 11) - 5.0) < 1e-6);    // across the join
    CHECK(fabs(rock_sample(SKY_TAU - 0.1, -0.3, 0.1, 11) - 2.0) < 1e-6);   // grid starts below zero
    CHECK(fabs(rock_sample(0.2, 0.1 - SKY_TAU, 0.1, 11) - 1.0) < 1e-6);
    CHECK(rock_sample(0.9, 1.0, 0.1, 11) < 0.0);
    CHECK(rock_sample(2.1, 1.0, 0.1, 11) < 0.0);
}

// The runway beside the pad (ASK-A11) is kept clear of rocks too; rocks lie just past it again.
TEST(rocks_clear_of_runway) {
    long long N = rock_slots(g_bodies[BODY_EARTH].radius), pad = N / 4;
    double R = g_bodies[BODY_EARTH].radius;
    int on = 0, past = 0;
    for (long long k = pad - 3000; k <= pad; k++) {
        Rock r[ROCK_PER];
        int n = rock_slot(BODY_EARTH, k, r);
        for (int i = 0; i < n; i++) {
            double d = (TERRAIN_PAD_ANGLE - r[i].ang) * R;
            on += d > 0.0 && d < TERRAIN_STRIP_LEN + 20.0;
            past += d > TERRAIN_STRIP_LEN + 200.0;
        }
    }
    CHECK_MSG(on == 0, "%d rocks on the runway", on);
    CHECK(past > 0);
}
