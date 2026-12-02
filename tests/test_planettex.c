// test_planettex.c - planet disc dressing maths: the rim shadow sits on the side away
// from the Sun (for many Sun angles), never on the Sun side; texture fade has no pop.
#include <math.h>
#include "t.h"
#include "render/planettex_geom.c"

// For a Sun direction at angle `sa`, sample the rim every degree.
static void rim_case(double sa) {
    float sx = (float)cos(sa), sy = (float)sin(sa);
    double mx = 0.0, my = 0.0;
    float best = -1.0f;
    for (int k = 0; k < 360; k++) {
        double a = (double)k * 3.14159265358979 / 180.0;
        float nx = (float)cos(a), ny = (float)sin(a), d = pt_rim_dark(nx, ny, sx, sy);
        double dot = (double)(nx * sx + ny * sy);
        if (d > best) best = d;
        mx += (double)(d * nx); my += (double)(d * ny);   // darkness-weighted rim direction
        // Sun side (facing it by > ~72 deg) stays fully clear
        CHECK_MSG(dot < 0.3 || d == 0.0f, "sun %.2f rad: dark %.3f at rim %.2f rad (dot %.2f)", sa, (double)d, a, dot);
        CHECK_MSG(d >= 0.0f && d <= PT_RIM_MAX + 1e-6f, "dark %.3f out of range", (double)d);
    }
    // The shadow, as a whole, sits on the side facing away from the Sun.
    double ml = sqrt(mx * mx + my * my);
    CHECK_MSG(ml > 1.0, "sun %.2f rad: no shadow (%.3f)", sa, ml);
    double dot = ml > 0.0 ? (mx * (double)sx + my * (double)sy) / ml : 0.0;
    CHECK_MSG(dot < -0.99, "sun %.2f rad: shadow centre dot with sun %.3f", sa, dot);
    CHECK_NEAR(best, PT_RIM_MAX, 1e-4);
    // Exactly opposite the Sun is darkest, exactly toward it is clear.
    CHECK_NEAR(pt_rim_dark(-sx, -sy, sx, sy), PT_RIM_MAX, 1e-4);
    CHECK(pt_rim_dark(sx, sy, sx, sy) == 0.0f);
}

TEST(planettex_rim_dark_away_from_sun) {
    for (int i = 0; i < 12; i++) rim_case((double)i * 3.14159265358979 / 6.0 + 0.1);
}

// Soft: neighbouring rim points (1 degree apart) never jump by more than a few percent.
TEST(planettex_rim_soft) {
    float sx = 0.6f, sy = -0.8f, prev = pt_rim_dark(1.0f, 0.0f, sx, sy);
    for (int k = 1; k <= 360; k++) {
        double a = (double)k * 3.14159265358979 / 180.0;
        float d = pt_rim_dark((float)cos(a), (float)sin(a), sx, sy);
        CHECK_MSG(fabsf(d - prev) < 0.03f, "jump %.3f at %d deg", (double)fabsf(d - prev), k);
        prev = d;
    }
}

TEST(planettex_tex_alpha_blend) {
    CHECK(pt_tex_alpha(1.0f) == 0.0f);                 // a dot: no texture
    CHECK_NEAR(pt_tex_alpha(60.0f), 1.0f, 1e-6);       // map / view size: full texture
    CHECK_NEAR(pt_tex_alpha(92.0f), 1.0f, 1e-6);         // debug VIEW picture (~91 px)
    CHECK(pt_tex_alpha(PT_TEX_FADE1 + 1.0f) == 0.0f);  // close: flat colour
    float mid = pt_tex_alpha(0.5f * (PT_TEX_FADE0 + PT_TEX_FADE1));
    CHECK_MSG(mid > 0.3f && mid < 0.7f, "mid blend %.3f", (double)mid);
    // no pop: small steps in radius give small steps in opacity
    float prev = pt_tex_alpha(PT_TEX_FADE0 - 5.0f);
    for (float r = PT_TEX_FADE0 - 4.0f; r < PT_TEX_FADE1 + 5.0f; r += 1.0f) {
        float a = pt_tex_alpha(r);
        CHECK_MSG(a <= prev + 1e-6f && prev - a < 0.04f, "r %.0f: %.3f -> %.3f", (double)r, (double)prev, (double)a);
        prev = a;
    }
}
