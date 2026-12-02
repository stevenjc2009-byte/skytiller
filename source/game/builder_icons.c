// builder_icons.c - the builder's category tab icons, drawn in code (own drawings):
// COMMAND capsule, FUEL tank with a drop, ENGINES bell with a flame, COUPLING disc with
// arrows apart, AERO nose cone with fins, UTILITY gear, POWER bolt, MINING drill bit.
#include <math.h>
#include "builder.h"
#include "../gfx/draw.h"

#define FLAME RGB(255, 150, 60)

// Category icon of size sz centred at (cx,cy), tinted col; bg = the tab fill (cut-outs).
void bld_cat_icon(int c, float cx, float cy, float sz, uint32_t col, uint32_t bg) {
    float u = sz * 0.8f;   // icons keep a margin inside sz
#define P(px, py) cx + (px) * u, cy + (py) * u
#define RECT(x0, y0, x1, y1, k) draw_rect(cx + (x0) * u, cy + (y0) * u, ((x1) - (x0)) * u, ((y1) - (y0)) * u, k)
    switch (c) {
    case CAT_COMMAND:   // capsule: docking nub, sloped sides, window, heat shield
        RECT(-0.10f, -0.52f, 0.10f, -0.42f, col);
        draw_tri(P(-0.18f, -0.42f), P(0.18f, -0.42f), P(-0.40f, 0.30f), col);
        draw_tri(P(0.18f, -0.42f), P(0.40f, 0.30f), P(-0.40f, 0.30f), col);
        RECT(-0.46f, 0.32f, 0.46f, 0.46f, col);
        draw_circle(P(0.0f, -0.04f), 0.11f * u, bg);
        break;
    case CAT_FUEL:      // tank with end bands and a drop cut out of it
        RECT(-0.32f, -0.46f, 0.32f, 0.46f, col);
        RECT(-0.32f, -0.34f, 0.32f, -0.30f, bg);
        RECT(-0.32f, 0.30f, 0.32f, 0.34f, bg);
        draw_tri(P(0.0f, -0.22f), P(-0.13f, 0.06f), P(0.13f, 0.06f), bg);
        draw_circle(P(0.0f, 0.08f), 0.135f * u, bg);
        break;
    case CAT_ENGINE:    // mount, bell widening down, flame
        RECT(-0.16f, -0.52f, 0.16f, -0.36f, col);
        draw_tri(P(-0.10f, -0.36f), P(0.10f, -0.36f), P(-0.32f, 0.10f), col);
        draw_tri(P(0.10f, -0.36f), P(0.32f, 0.10f), P(-0.32f, 0.10f), col);
        draw_tri(P(-0.24f, 0.14f), P(0.24f, 0.14f), P(0.0f, 0.54f), FLAME);
        draw_tri(P(-0.10f, 0.14f), P(0.10f, 0.14f), P(0.0f, 0.34f), RGB(255, 230, 150));
        break;
    case CAT_COUPLING:  // flat disc, arrows pointing apart
        RECT(-0.44f, -0.07f, 0.44f, 0.07f, col);
        draw_tri(P(0.0f, -0.52f), P(-0.20f, -0.30f), P(0.20f, -0.30f), col);
        RECT(-0.06f, -0.31f, 0.06f, -0.14f, col);
        draw_tri(P(0.0f, 0.52f), P(-0.20f, 0.30f), P(0.20f, 0.30f), col);
        RECT(-0.06f, 0.14f, 0.06f, 0.31f, col);
        break;
    case CAT_AERO:      // nose cone on a short body, two swept fins
        draw_tri(P(0.0f, -0.52f), P(-0.16f, -0.02f), P(0.16f, -0.02f), col);
        RECT(-0.16f, -0.02f, 0.16f, 0.40f, col);
        draw_tri(P(-0.16f, 0.06f), P(-0.40f, 0.46f), P(-0.16f, 0.40f), col);
        draw_tri(P(0.16f, 0.06f), P(0.16f, 0.40f), P(0.40f, 0.46f), col);
        break;
    case CAT_UTILITY: { // gear: 8 teeth round a wheel with a hole
        for (int k = 0; k < 8; k++) {
            float a = (float)k * 0.785398f;
            draw_line(P(0.0f, 0.0f), P(0.47f * cosf(a), 0.47f * sinf(a)), 0.17f * u, col);
        }
        draw_circle(P(0.0f, 0.0f), 0.33f * u, col);
        draw_circle(P(0.0f, 0.0f), 0.13f * u, bg);
        break;
    }
    case CAT_POWER:     // lightning bolt: two overlapping wedges
        draw_tri(P(0.22f, -0.50f), P(-0.30f, 0.10f), P(0.08f, 0.10f), col);
        draw_tri(P(-0.08f, -0.10f), P(0.30f, -0.10f), P(-0.22f, 0.50f), col);
        break;
    default:            // MINING drill: mount bar, body, threaded bit
        draw_rect(cx - 0.32f * u, cy - 0.50f * u, 0.64f * u, 0.12f * u, col);
        draw_rect(cx - 0.18f * u, cy - 0.40f * u, 0.36f * u, 0.36f * u, col);
        draw_tri(P(-0.22f, -0.06f), P(0.22f, -0.06f), P(0.0f, 0.50f), col);
        draw_line(P(-0.16f, 0.06f), P(0.14f, -0.02f), 1.0f, bg);
        draw_line(P(-0.10f, 0.22f), P(0.09f, 0.16f), 1.0f, bg);
        break;
    }
#undef RECT
#undef P
}
