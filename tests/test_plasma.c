// test_plasma.c - re-entry glow sheet: fades out on every border, no hard step anywhere, the
// same both sides of the craft, covers the craft's nose, trails further the stronger it is.
#include <math.h>
#include "t.h"
#include "render/plasma_geom.c"

static PlasmaIn pin(float half, float len, float k, float t) {
    PlasmaIn p = { half, len, k, 77u, t };
    return p;
}

TEST(plasma_borders_fade) {
    for (int q = 0; q < 60; q++) {
        PlasmaIn in = pin(0.3f + 0.1f * (float)(q % 13), 1.0f + (float)(q % 7), 0.05f + 0.95f * (float)(q % 5) / 4.0f, (float)q * 0.31f);
        float peak = 0.0f;
        for (int r = 0; r <= PLG_ROWS; r++)
            for (int c = 0; c <= PLG_COLS; c++) {
                PlasmaPt p = plasma_pt(&in, c, r);
                CHECK_MSG(p.a >= 0.0f && p.a <= 1.0f && p.hot >= 0.0f && p.hot <= 1.0f, "r %d c %d a %g", r, c, (double)p.a);
                if (r == 0 || r == PLG_ROWS || c == 0 || c == PLG_COLS) CHECK_MSG(p.a < 0.004f, "border r %d c %d a %g", r, c, (double)p.a);
                peak = fmaxf(peak, p.a);
                if (r > 0) CHECK(p.fwd < plasma_pt(&in, c, r - 1).fwd + 1e-4f);   // rows run backwards
                if (c > 0) CHECK(p.side >= plasma_pt(&in, c - 1, r).side);
            }
        CHECK_MSG(fabsf(peak - (0.35f + 0.65f * in.k)) < 0.01f, "peak %g", (double)peak);
    }
}

TEST(plasma_no_step) {
    PlasmaIn in = pin(1.0f, 3.0f, 1.0f, 1.7f);
    for (int r = 1; r <= PLG_ROWS; r++)
        for (int c = 0; c <= PLG_COLS; c++) {
            float d = fabsf(plasma_pt(&in, c, r).a - plasma_pt(&in, c, r - 1).a);
            CHECK_MSG(d < 0.36f, "row %d col %d step %g", r, c, (double)d);
        }
    for (int c = 1; c <= PLG_COLS; c++) CHECK(fabsf(plasma_pt(&in, c, 6).a - plasma_pt(&in, c - 1, 6).a) < 0.28f);
}

TEST(plasma_mirror_and_reach) {
    PlasmaIn a = pin(1.0f, 3.0f, 1.0f, 1.7f), b = pin(1.0f, 3.0f, 0.2f, 1.7f);
    for (int r = 0; r <= PLG_ROWS; r++)
        for (int c = 0; c <= PLG_COLS / 2; c++) {
            PlasmaPt p = plasma_pt(&a, c, r), q = plasma_pt(&a, PLG_COLS - c, r);
            CHECK_NEAR(p.fwd, q.fwd, 1e-4);
            CHECK_NEAR(p.side, -q.side, 1e-4);
            if (r <= 6) CHECK_NEAR(p.a, q.a, 1e-5);
        }
    CHECK(plasma_pt(&a, PLG_COLS / 2, 6).fwd > 0.0f);                  // peak just ahead of the nose
    CHECK(plasma_pt(&a, 1, 6).side < -1.0f);                           // wider than the craft
    CHECK(plasma_pt(&a, 6, PLG_ROWS).fwd < -5.0f);                     // wake behind the craft
    CHECK(plasma_pt(&a, 6, PLG_ROWS).fwd < 1.3f * plasma_pt(&b, 6, PLG_ROWS).fwd);
}
