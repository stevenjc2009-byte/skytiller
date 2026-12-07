// navball_logic.c - see navball_logic.h.
#include <math.h>

#include "navball_logic.h"

#define PI_F 3.14159265f

float nb_wrap(float a) {
    if (!(a == a) || a > 1.0e6f || a < -1.0e6f) return 0.0f;   // NaN / absurd: nothing sensible to wrap
    a = fmodf(a, 2.0f * PI_F);
    if (a > PI_F) a -= 2.0f * PI_F;
    if (a <= -PI_F) a += 2.0f * PI_F;
    return a;
}

float nb_vec_angle(double x, double y) { return (float)atan2(-x, y); }

float nb_ball_angle(float worldAng, float noseRot) { return nb_wrap(worldAng - noseRot); }

float nb_pitch_deg(float noseRot, float upAng) {
    float off = fabsf(nb_wrap(noseRot - upAng));   // 0 = nose on up, pi = nose straight down
    return 90.0f - off * (180.0f / PI_F);
}

void nb_point(float cx, float cy, float a, float r, float *x, float *y) {
    *x = cx - sinf(a) * r;
    *y = cy - cosf(a) * r;
}

float nb_ground_start(float upBall) { return nb_wrap(upBall + PI_F * 0.5f); }
