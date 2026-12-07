// wheel.c - see wheel.h.
#include <math.h>
#include "wheel.h"
#include "simint.h"

#define TYRE 0.45f           // tyre radius, share of the part's height (as drawn)
#define SPAWN_HANG 0.02f     // m another part may reach below the tyres
#define TILT_MAX 0.35        // rad: a stance steeper than this is no plane

float wheel_radius(const Part *p) { return TYRE * g_parts[p->def].h; }

Vec2f wheel_hub(const Part *p) {
    float dx = (g_parts[p->def].w * 0.5f - wheel_radius(p)) * (p->flip ? -1.0f : 1.0f);
    return v2f(p->x + (p->inv ? -dx : dx), p->y);
}

// 1 when the tyre of p hangs on the left of the craft (flip), the other way round when the part is turned
// 180 deg (inv: a docked craft's far half, whose positions are already turned but whose flip is not).
static int wheel_left(const Part *p) { return (p->flip != 0) != (p->inv != 0); }

double wheel_mu(const Craft *c, const Part *p, double grip, double vt) {
    double a = fabs(vt), k;
    if (p->state & PS_DEPLOYED) return grip;
    if (c->thrustNow > 0.0f || c->driveNow != 0.0f || a >= WHEEL_PARK_V) return WHEEL_MU;
    if (a <= WHEEL_HOLD_V) return grip;
    k = (a - WHEEL_HOLD_V) / (WHEEL_PARK_V - WHEEL_HOLD_V);   // the parking brake lets go smoothly: no jump at WHEEL_PARK_V
    k = k * k * (3.0 - 2.0 * k);
    return grip + (WHEEL_MU - grip) * k;
}

// Depth of the tyre of wheel p below the com (toward the belly side) when the plane lies on that
// side, tipped tilt rad nose-up from level (nose = the +y end).
static double tyre_depth(const Craft *c, const Part *p, int left, double tilt) {
    Vec2f h = wheel_hub(p);
    double u = left ? c->com.x - h.x : h.x - c->com.x, v = h.y - c->com.y;
    return u * cos(tilt) - v * sin(tilt) + (double)wheel_radius(p);
}

// Deepest tyre ahead of the com minus deepest one behind it: 0 when both ends touch the ground.
static double fore_over_aft(const Craft *c, int left, double tilt) {
    double fore = -1e9, aft = -1e9;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        double d;
        if (g_parts[p->def].kind != PK_WHEEL) continue;
        d = tyre_depth(c, p, left, tilt);
        if (p->y > c->com.y) fore = d > fore ? d : fore;
        else aft = d > aft ? d : aft;
    }
    return fore - aft;
}

// 1 when c is a plane: *left = its belly side, *tilt = how far it tips to stand on a tyre ahead of the
// com and one behind it (wheels on parts of different widths), *depth = the com's height then.
static int plane_stance(const Craft *c, int *left, double *tilt, double *depth) {
    float lo = 1e9f, hi = -1e9f;
    double a = -TILT_MAX, b = TILT_MAX, mid, low = -1e9;
    int i, k, n = 0, nl = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (g_parts[p->def].kind != PK_WHEEL) continue;
        n++;
        nl += wheel_left(p);
        if (p->y < lo) lo = p->y;
        if (p->y > hi) hi = p->y;
    }
    if ((nl != 0 && nl != n) || lo >= c->com.y || hi <= c->com.y) return 0;
    *left = nl != 0;
    // fore_over_aft only falls as the tilt grows
    if (fore_over_aft(c, *left, a) < 0.0 || fore_over_aft(c, *left, b) > 0.0) return 0;
    for (k = 0; k < 50; k++) {
        mid = 0.5 * (a + b);
        if (fore_over_aft(c, *left, mid) > 0.0) a = mid;
        else b = mid;
    }
    *tilt = fabs(a + b) < 1e-9 ? 0.0 : 0.5 * (a + b);
    *depth = -1e9;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float cx, cy, w, h;
        if (g_parts[p->def].kind == PK_WHEEL) {
            double d = tyre_depth(c, p, *left, *tilt);
            if (d > *depth) *depth = d;
            continue;
        }
        part_rect(p, &cx, &cy, &w, &h);
        for (k = 0; k < 4; k++) {
            double x = (double)(cx + (k & 1 ? 0.5f : -0.5f) * w);
            double v = (double)(cy + (k & 2 ? 0.5f : -0.5f) * h - c->com.y);
            double u = *left ? (double)c->com.x - x : x - (double)c->com.x, d = u * cos(*tilt) - v * sin(*tilt);
            if (d > low) low = d;
        }
    }
    if (low > *depth + (double)SPAWN_HANG) return 0;
    if (low > *depth) *depth = low;
    return 1;
}

double wheel_spawn_turn(const Craft *c) {
    double tilt, depth;
    int left;
    if (!plane_stance(c, &left, &tilt, &depth)) return 0.0;
    return left ? SKY_PI * 0.5 - tilt : -SKY_PI * 0.5 + tilt;
}

double wheel_spawn_depth(const Craft *c) {
    double tilt, depth;
    int left;
    return plane_stance(c, &left, &tilt, &depth) ? depth : 0.0;
}
