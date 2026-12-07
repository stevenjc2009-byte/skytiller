// velarrow_logic.c - see velarrow_logic.h.
#include <math.h>

#include "navball_logic.h"
#include "velarrow_logic.h"

void velarrow_place(float ang, float cx, float cy, float l, float t, float r, float b, float *x, float *y) {
    float dx = -sinf(ang), dy = -cosf(ang), k = 1.0e9f, k2;   // screen direction, y down
    if (dx > 1.0e-6f) k = (r - cx) / dx;
    else if (dx < -1.0e-6f) k = (l - cx) / dx;
    if (dy > 1.0e-6f) k2 = (b - cy) / dy;
    else if (dy < -1.0e-6f) k2 = (t - cy) / dy;
    else k2 = 1.0e9f;
    if (k2 < k) k = k2;
    *x = cx + dx * k;
    *y = cy + dy * k;
}

float velarrow_screen_angle(double vx, double vy, float camRot) {
    return nb_wrap(nb_vec_angle(vx, vy) - camRot);
}

int velarrow_step(VelArrow *s, double vx, double vy, float camRot, int landed, int key, float dt) {
    double sp = sqrt(vx * vx + vy * vy);
    float want, k;
    if (landed || !(sp == sp) || sp < (s->shown ? (double)VELARROW_HIDE_MPS : (double)VELARROW_SHOW_MPS)) {
        s->shown = 0;
        return 0;
    }
    want = velarrow_screen_angle(vx, vy, camRot);
    if (!s->shown || s->key != key) {   // a new start: no sweep from wherever it was last
        s->ang = want;
    } else {
        k = 1.0f - expf(-(dt > 0.0f ? dt : 0.0f) / VELARROW_TAU);   // the same at 30 and 60 fps
        s->ang = nb_wrap(s->ang + nb_wrap(want - s->ang) * k);       // the short way round
    }
    s->shown = 1;
    s->key = key;
    return 1;
}
