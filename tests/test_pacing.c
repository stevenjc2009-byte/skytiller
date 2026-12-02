// test_pacing.c - 60/30 fps switching logic (source/core/pacing.c): thresholds + hysteresis.
#include "t.h"
#include "core/pacing.h"

#define GOOD60 16.7f   // on-time interval at 60
#define MISS60 40.0f   // > 1.5 vsyncs
#define BUSY30 30.0f   // frame cost at 30: over 45% of the 33 ms budget
#define CALM30 5.0f    // frame cost at 30: well under it

static void warm(Pacing *p)
{
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) pacing_frame(p, MISS60);   // ignored
}

TEST(pacing_starts_60_adaptive)
{
    Pacing p;
    pacing_init(&p);
    CHECK(p.mode == 60 && p.forced == 0 && p.warmup == PACING_WARMUP_FRAMES);
}

TEST(pacing_warmup_ignores_misses)
{
    Pacing p;
    pacing_init(&p);
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) CHECK(pacing_frame(&p, 200.0f) == 0);
    CHECK(p.mode == 60 && p.missCount == 0);
}

TEST(pacing_switches_to_30_after_sustained_misses)
{
    Pacing p;
    pacing_init(&p);
    warm(&p);
    int n = 0, sw = 0;
    while (!sw && n < 100) { sw = pacing_frame(&p, MISS60); n++; }
    CHECK_MSG(sw == 30, "switched to %d", sw);
    CHECK_MSG(n == PACING_MISS_LIMIT + 1, "needed %d misses, want 7", n);   // > 6 of 60
    CHECK(p.mode == 30);
    CHECK(p.warmup == PACING_WARMUP_FRAMES && p.missCount == 0);          // window reset
}

TEST(pacing_stays_60_at_miss_limit)
{
    Pacing p;
    pacing_init(&p);
    warm(&p);
    // exactly 6 misses per 60 frames, repeated for 10 windows: never > 6
    for (int i = 0; i < 600; i++) CHECK(pacing_frame(&p, i % 10 == 0 ? MISS60 : GOOD60) == 0);
    CHECK(p.mode == 60 && p.missCount == PACING_MISS_LIMIT);
}

TEST(pacing_back_to_60_only_after_calm_run)
{
    Pacing p;
    pacing_init(&p);
    warm(&p);
    for (int i = 0; i < 7; i++) pacing_frame(&p, MISS60);
    CHECK(p.mode == 30);
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) CHECK(pacing_frame(&p, 33.4f) == 0);
    // 2 * 16.7124 ms per calm frame, 3 s needed -> 90 frames (89 is 2.974 s)
    int n = 0, sw = 0;
    while (!sw && n < 500) { sw = pacing_frame_end(&p, CALM30); n++; }
    CHECK_MSG(sw == 60, "switched to %d", sw);
    CHECK_MSG(n == 90, "calm frames needed %d, want 90", n);
    CHECK(p.mode == 60);
}

TEST(pacing_no_flapping_on_alternating_frames)
{
    Pacing p;
    pacing_init(&p);
    warm(&p);
    for (int i = 0; i < 7; i++) pacing_frame(&p, MISS60);
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) pacing_frame(&p, 33.4f);
    // calm/busy alternating: a busy frame zeroes the calm timer, so never back to 60
    for (int i = 0; i < 2000; i++) CHECK(pacing_frame_end(&p, i % 2 ? BUSY30 : CALM30) == 0);
    CHECK(p.mode == 30);
    // 89 calm frames then one busy frame, repeated: still 30
    for (int r = 0; r < 20; r++) {
        for (int i = 0; i < 89; i++) pacing_frame_end(&p, CALM30);
        CHECK(pacing_frame_end(&p, BUSY30) == 0);
    }
    CHECK(p.mode == 30);
}

TEST(pacing_30_mode_misses_judged_against_30_period)
{
    Pacing p;
    pacing_init(&p);
    warm(&p);
    for (int i = 0; i < 7; i++) pacing_frame(&p, MISS60);
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) pacing_frame(&p, 33.4f);
    for (int i = 0; i < 100; i++) pacing_frame(&p, 40.0f);   // fine at 30 (< 50 ms)
    CHECK(p.missCount == 0 && p.mode == 30);
}

TEST(pacing_forced_modes_respected)
{
    Pacing p;
    pacing_init(&p);
    CHECK(pacing_force(&p, 30) == 30 && p.mode == 30 && p.forced == 30);
    CHECK(pacing_force(&p, 30) == 0);                         // no change
    for (int i = 0; i < PACING_WARMUP_FRAMES; i++) pacing_frame(&p, 33.4f);   // burn warm-up
    for (int i = 0; i < 200; i++) CHECK(pacing_frame_end(&p, CALM30) == 0);
    CHECK(p.mode == 30);                                      // forced 30 never returns to 60
    CHECK(pacing_force(&p, 60) == 60 && p.mode == 60);
    for (int i = 0; i < 300; i++) CHECK(pacing_frame(&p, 200.0f) == 0);
    CHECK(p.mode == 60);                                      // forced 60 never drops to 30
    CHECK(pacing_force(&p, 0) == 0 && p.forced == 0 && p.mode == 60);   // auto keeps mode
    int sw = 0;
    for (int i = 0; i < 100 && !sw; i++) sw = pacing_frame(&p, 200.0f);
    CHECK(sw == 30);                                          // adaptive again
    CHECK(pacing_force(&p, 45) == 0 && p.forced == 0);        // junk value = adaptive
}
