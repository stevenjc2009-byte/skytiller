// planetdraw_geom.c - pure geometry for planetdraw (no citro2d; host-tested).
#include "planetdraw_int.h"
#include "../core/mathx.h"

int pd_visible_arc(Vec2d rel, double radius, double reach, double *mid, double *half) {
    double d = v2d_len(rel), h = d - radius, s2;
    *mid = atan2(-rel.y, -rel.x);   // angle of the camera seen from the body centre
    *half = 0.0;
    if (d < 1e-6) { *half = SKY_PI; return 2; }
    // Surface point at angle offset p from the camera's angle has
    // dist^2 = h^2 + 4 d R sin^2(p/2) (exact; no cancellation near p = 0).
    if (h * h >= reach * reach && h > 0.0) return 0;
    s2 = (reach * reach - h * h) / (4.0 * d * radius);
    if (h <= 0.0 && -h > reach) {
        // camera deep inside the body: everything around it is ground
        *half = SKY_PI;
        return 2;
    }
    if (s2 >= 1.0) { *half = SKY_PI; return 2; }
    if (s2 < 0.0) s2 = 0.0;
    *half = 2.0 * asin(sqrt(s2));
    return 1;
}


void pd_band_depths(float scale, double *d1, double *d2) {
    double s = (double)scale;
    double a = 8.0 / s, b = 40.0 / s;
    if (a < 1.5) a = 1.5;
    if (b < 30.0) b = 30.0;
    *d1 = a;
    *d2 = a + b;
}

void pd_star(int i, float *ux, float *uy, float *bright, float *warm) {
    uint32_t h1 = hash32_2((uint32_t)i, 0x5747u), h2 = hash32_2((uint32_t)i, 0x9911u);
    uint32_t h3 = hash32_2((uint32_t)i, 0x1234u), h4 = hash32_2((uint32_t)i, 0x4321u);
    double r = sqrt(hash_unit(h1)), a = hash_unit(h2) * SKY_TAU, b = hash_unit(h3);
    *ux = (float)(r * cos(a));
    *uy = (float)(r * sin(a));
    // Most stars faint, a few bright ones (power law).
    *bright = (float)(0.25 + 0.75 * b * b * b);
    *warm = (float)hash_signed(h4);
}

int pd_screen_arc(const PdView *v, Vec2d rel, double *lo, double *hi) {
    const Camera *cam = v->cam;
    const float m = 4.0f;   // px outside the screen edge
    Vec2f c = pd_proj(v, rel);
    double mid = atan2(-rel.y, -rel.x), dlo = 0.0, dhi = 0.0, inv = 1.0 / (double)cam->scale;
    if (c.x > -m && c.x < v->sw + m && c.y > -m && c.y < v->sh + m) {
        *lo = mid - SKY_PI;
        *hi = mid + SKY_PI;
        return 0;
    }
    // The camera point is on screen, so the range contains mid; the corners span it.
    for (int i = 0; i < 4; i++) {
        double x = (double)(((i & 1) ? v->sw + m : -m) - cam->cx) * inv;
        double y = (double)(cam->cy - ((i & 2) ? v->sh + m : -m)) * inv;
        double wx = x * v->cs + y * v->sn - rel.x, wy = -x * v->sn + y * v->cs - rel.y;
        double d = atan2(wy, wx) - mid;
        if (d > SKY_PI) d -= SKY_TAU;
        if (d < -SKY_PI) d += SKY_TAU;
        if (d < dlo) dlo = d;
        if (d > dhi) dhi = d;
    }
    *lo = mid + dlo;
    *hi = mid + dhi;
    return 1;
}

int pd_fine_grid(double lo, double hi, int full, double radius, float scale, double *step, int *k0) {
    double circ = SKY_TAU * radius * (double)scale;   // px around the whole body
    int m = 3, n, a, e;
    while (m < 28 && circ / ldexp(1.0, m + 1) >= PD_STEP_PX) m++;
    for (;;) {
        double st = SKY_TAU / ldexp(1.0, m);
        a = (int)floor(lo / st);
        if (a % 2) a--;
        if (full) {
            n = 1 << m;
        } else {
            e = (int)ceil(hi / st);
            if (e % 2) e++;
            n = e - a;
            if (n < 2) n = 2;
        }
        if (n <= PD_MAX_FINE || m <= 3) {
            *step = st;
            *k0 = a;
            return n > PD_MAX_FINE ? PD_MAX_FINE : n;
        }
        m--;
    }
}

// Day factor 0 (night) .. 1 (day) from d = cos(angle between the surface normal
// and the Sun). A smooth S-curve ~0.4 wide in d, slightly shifted to the night
// side (twilight: the Sun lights the sky a little below the horizon).
float pd_day_factor(double d) {
    return (float)smoothstepd(-0.25, 0.15, d);
}

// Ground brightness multiplier. z = close-up zoom blend: the night floor is
// 0.28 in far views (planet disc) and 0.52 close up (stays readable); both
// views use this one curve, so there is no jump as the zoom changes.
float pd_lit(double d, float z) {
    float fl = 0.28f + 0.24f * z;
    return fl + (1.0f - fl) * pd_day_factor(d);
}

// Night-side factor for the sky: 1 = full night. Only where there is air
// (skyT < 1); fades out toward space where the sky is black anyway.
float pd_sky_night(double d, float skyT) {
    float air = 1.0f - (float)smoothstepd(0.5, 0.95, (double)skyT);
    return (1.0f - pd_day_factor(d)) * air;
}

// Star field strength 0..1: out in space (skyT -> 1) and in a dark night sky, but not in a
// low-Sun blue sky. Titan's thick orange haze hides them from the ground, day or night;
// they come back near the top of its air.
float pd_star_alpha(int body, float skyT, float night) {
    float a = (float)smoothstepd(0.55, 0.92, (double)skyT);
    float n = 0.95f * (float)smoothstepd(0.5, 0.9, (double)night);
    if (n > a) a = n;
    if (body == BODY_TITAN) a *= (float)smoothstepd(0.8, 0.98, (double)skyT);
    return a;
}
