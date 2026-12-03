// test_shake.c - LOOK-2: the camera shake (game/flight_shake.c) is short, small and scaled.
#include <math.h>
#include "t.h"
#include "game/flight_shake.c"

// Largest view offset (px) and the time of the last non-zero offset, at fps frames a second.
static float run(float fps, float *last) {
    float m = 0.0f, t;
    *last = 0.0f;
    for (t = 0.0f; t < 2.0f; t += 1.0f / fps) {
        float x, y, d;
        flight_shake_offset(&x, &y);
        d = sqrtf(x * x + y * y);
        if (d > m) m = d;
        if (d > 0.0f) *last = t;
        flight_shake_update(1.0f / fps);
    }
    return m;
}

TEST(shake_liftoff_scales_with_thrust) {
    static const double th[] = { 20e3, 100e3, 250e3, 600e3, 1.5e6, 6e6 };
    float prev = -1.0f, last;
    int i;
    for (i = 0; i < 6; i++) {
        float m;
        flight_shake_reset();
        flight_shake_liftoff(th[i]);
        m = run(60.0f, &last);
        CHECK_MSG(m > prev || (m == 0.0f && i == 0), "%.0f kN: %.2f px, less thrust gave %.2f", th[i] / 1e3, (double)m, (double)prev);
        CHECK_MSG(m <= 4.0f && last < SHAKE_TIME + 0.02f, "%.0f kN: %.2f px until %.2f s", th[i] / 1e3, (double)m, (double)last);
        prev = m;
    }
    CHECK(prev > 2.0f);
}

TEST(shake_crash_scales_with_impact_and_distance) {
    float a, b, c, d, e, last;
    flight_shake_reset(); flight_shake_crash(1.2, 12.0, 0.0);  a = run(60.0f, &last);
    flight_shake_reset(); flight_shake_crash(1.2, 60.0, 0.0);  b = run(60.0f, &last);
    CHECK(last < SHAKE_TIME + 0.02f);
    flight_shake_reset(); flight_shake_crash(3.0, 60.0, 0.0);  c = run(30.0f, &last);
    flight_shake_reset(); flight_shake_crash(1.2, 60.0, 100.0); d = run(60.0f, &last);
    flight_shake_reset(); flight_shake_crash(3.0, 900.0, 500.0); e = run(60.0f, &last);
    CHECK_MSG(a > 0.3f && a < b && b < c && c <= SHAKE_MAX, "%.2f %.2f %.2f", (double)a, (double)b, (double)c);
    CHECK_MSG(d < b && d > 0.0f && e == 0.0f, "near %.2f, far %.2f, out of sight %.2f", (double)b, (double)d, (double)e);
}

TEST(shake_a_weak_one_never_cuts_a_hard_one_short) {
    float x, y, m0, m1;
    flight_shake_reset();
    flight_shake_crash(3.0, 200.0, 0.0);
    flight_shake_offset(&x, &y); m0 = x * x + y * y;
    flight_shake_crash(1.0, 8.0, 0.0);
    flight_shake_offset(&x, &y); m1 = x * x + y * y;
    CHECK(m0 > 1.0f && m1 == m0);
}
