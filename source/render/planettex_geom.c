// planettex_geom.c - pure maths of the planet disc dressing (no citro2d; host-tested).
#include "planettex.h"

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
