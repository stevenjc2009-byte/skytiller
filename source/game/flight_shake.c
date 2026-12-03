// flight_shake.c - the short camera shake at liftoff (stronger with more thrust) and in a crash
// (stronger with a faster, bigger or nearer impact). Dies out in SHAKE_TIME.
#include <math.h>
#include "flight_shake.h"

static float s_amp, s_t;   // px at the start, s since the start

static void start(double a) {
    float left = s_t < SHAKE_TIME ? s_amp * (1.0f - s_t / SHAKE_TIME) : 0.0f;
    if (a > (double)SHAKE_MAX) a = (double)SHAKE_MAX;
    if (a < 0.3 || (float)a <= left) return;   // too weak to see, or a harder shake is still going
    s_amp = (float)a;
    s_t = 0.0f;
}

void flight_shake_reset(void) { s_amp = 0.0f; s_t = SHAKE_TIME; }

void flight_shake_liftoff(double thrust) { start(4.0 * (1.0 - exp(-thrust / 600e3))); }

void flight_shake_crash(double size, double speed, double dist) {
    if (dist > 400.0) return;
    start(6.0 * (1.0 - exp(-size * (speed + 5.0) / 60.0)) / (1.0 + dist / 80.0));
}

void flight_shake_update(float dt) {
    if (s_t < SHAKE_TIME) s_t += dt;
}

void flight_shake_offset(float *x, float *y) {
    float k;
    *x = *y = 0.0f;
    if (s_t >= SHAKE_TIME || s_amp <= 0.0f) return;
    k = s_amp * (1.0f - s_t / SHAKE_TIME);
    *x = k * 0.7f * sinf(61.0f * s_t + 0.6f);
    *y = k * 0.7f * sinf(83.0f * s_t + 1.9f);
}
