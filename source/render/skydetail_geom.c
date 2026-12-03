// skydetail_geom.c - where the clouds and the Milky Way stars are (pure). See skydetail.h.
#include <math.h>
#include "skydetail.h"
#include "../core/mathx.h"
#include "../core/vec.h"

float sk_cover(int body) {
    switch (body) {
    case BODY_EARTH: return 0.55f;
    case BODY_VENUS: return 0.95f;
    case BODY_MARS: return 0.22f;
    case BODY_JUPITER: case BODY_SATURN: return 0.9f;
    case BODY_TITAN: return 0.85f;
    default: return 0.0f;
    }
}

// Height of the cloud deck (m).
static void deck(int body, float *lo, float *hi) {
    *lo = 900.0f; *hi = 8000.0f;
    if (body == BODY_VENUS) { *lo = 2500.0f; *hi = 14000.0f; }
    if (body == BODY_MARS) { *lo = 2500.0f; *hi = 7000.0f; }
    if (body == BODY_JUPITER || body == BODY_SATURN) { *lo = 4000.0f; *hi = 60000.0f; }
    if (body == BODY_TITAN) { *lo = 5000.0f; *hi = 20000.0f; }   // the ground stays in view below
}

float sk_fade(int body, double alt) {
    float lo, hi;
    if (sk_cover(body) <= 0.0f) return 0.0f;
    deck(body, &lo, &hi);
    return 1.0f - (float)smoothstepd((double)hi * 0.9, (double)hi * 1.6 + 2000.0, alt);
}

long long sk_slots(int body) {
    long long n = (long long)(SKY_TAU * g_bodies[body].radius * (double)SK_PXH / (double)SK_SLOT);
    return n < 4 ? 4 : n;
}

int sk_cloud(int body, long long k, int layer, SkCloud *out) {
    long long N = sk_slots(body);
    uint32_t h;
    float lo, hi, w, u, ht;
    k %= N;
    if (k < 0) k += N;
    h = hash32_2(g_bodies[body].seed ^ 0xc10du ^ ((uint32_t)layer * 7919u), (uint32_t)k);
    if ((float)hash_unit(h) >= sk_cover(body)) return 0;
    deck(body, &lo, &hi);
    u = (float)hash_unit(hash32(h ^ 1u));
    // Layer 0 low and thick, layer 1 high and thin.
    out->alt = layer == 0 ? lo + (hi - lo) * 0.45f * u : lo + (hi - lo) * (0.5f + 0.5f * u);
    out->off = SK_SLOT * (0.1f + 0.8f * (float)hash_unit(hash32(h ^ 2u)));
    w = (layer == 0 ? 34.0f : 48.0f) * (0.6f + 0.8f * (float)hash_unit(hash32(h ^ 3u)));
    if (body == BODY_JUPITER || body == BODY_VENUS || body == BODY_SATURN || body == BODY_TITAN) w *= 1.6f;
    ht = layer == 0 ? 0.34f : 0.12f;
    out->n = 4 + (int)(hash32(h ^ 4u) % (uint32_t)(SK_PUFFS - 3));
    for (int i = 0; i < out->n; i++) {
        SkPuff *p = &out->p[i];
        uint32_t q = hash32_2(h, (uint32_t)i + 5u);
        // Spread along the base, tallest in the middle, flat underneath.
        float s = 2.0f * ((float)i + 0.5f) / (float)out->n - 1.0f, big = 1.0f - 0.55f * s * s;
        p->x = s * w + 5.0f * (float)hash_signed(q);
        p->d = (layer == 0 ? 0.95f : 0.8f) * w * big * (0.75f + 0.45f * (float)hash_unit(hash32(q ^ 1u)));
        p->y = ht * p->d * (0.6f + 0.8f * (float)hash_unit(hash32(q ^ 2u)));
        p->a = (layer == 0 ? 0.62f : 0.38f) * (body == BODY_MARS ? 0.55f : 1.0f);
        p->shade = 1.0f - big * (0.75f + 0.25f * (float)hash_unit(hash32(q ^ 3u)));
    }
    return 1;
}

void sk_milky(int i, float *ux, float *uy, float *bright) {
    uint32_t h = hash32_2((uint32_t)i, 0x3a11u);
    float s = (float)hash_signed(h), w, t, c = 0.848f, sn = 0.530f;   // the band leans 32 degrees
    // Two random numbers added together crowd the stars towards the middle of the band.
    w = 0.11f * ((float)hash_signed(hash32(h ^ 1u)) + (float)hash_signed(hash32(h ^ 2u))) + 0.05f * sinf(s * 4.0f);
    t = sqrtf(1.0f - w * w) * s * 0.98f;
    *ux = t * c - w * sn;
    *uy = t * sn + w * c;
    *bright = 0.15f + 0.35f * (float)hash_unit(hash32(h ^ 3u));
}
