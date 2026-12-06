// planettex_geom.c - pure maths of the planet disc dressing (no citro2d; host-tested).
#include "planettex.h"
#include "../sim/bodies.h"

// gfx/planets.t3s order: earth (pixel art, picked 2026-12-01, tools/art/planet_earth.py),
// then the other bodies (tools/art/planet_bodies.py ORDER). tests/test_body_tables.c checks it
// against gfx/planets.t3s.
int pt_tex_index(int body) {
    static const signed char k_idx[] = {
        [BODY_EARTH] = 0, [BODY_SUN] = 1, [BODY_MERCURY] = 2, [BODY_VENUS] = 3, [BODY_MOON] = 4,
        [BODY_MARS] = 5, [BODY_PHOBOS] = 6, [BODY_DEIMOS] = 7, [BODY_JUPITER] = 8, [BODY_IO] = 9,
        [BODY_EUROPA] = 10, [BODY_GANYMEDE] = 11, [BODY_CALLISTO] = 12, [BODY_SATURN] = 13,
        [BODY_TITAN] = 14, [BODY_CERES] = 15, [BODY_VESTA] = 16, [BODY_EROS] = 17,
    };
    _Static_assert(sizeof k_idx == BODY_COUNT, "one texture per body");
    return (body >= 0 && body < BODY_COUNT) ? k_idx[body] : -1;
}

static float pt_smooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

// d = cos(angle between the rim normal and the Sun). Starts a little on the Sun side
// of the limb (d = 0.25) so the soft edge is already dark at the limb itself, full by d = -0.85.
float pt_rim_dark(float nx, float ny, float sx, float sy) {
    float d = nx * sx + ny * sy;
    return PT_RIM_MAX * pt_smooth(0.25f, -0.85f, d);
}

float pt_tex_alpha(float rpx) {
    return pt_smooth(3.0f, 6.0f, rpx) * (1.0f - pt_smooth(PT_TEX_FADE0, PT_TEX_FADE1, rpx));
}
