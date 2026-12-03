// wheel.c - see wheel.h.
#include <math.h>
#include "wheel.h"
#include "simint.h"

#define TYRE 0.45f           // tyre radius, share of the part's height (as drawn)
#define SPAWN_HANG 0.02f     // m another part may reach below the tyres

float wheel_radius(const Part *p) { return TYRE * g_parts[p->def].h; }

Vec2f wheel_hub(const Part *p) {
    float dx = (g_parts[p->def].w * 0.5f - wheel_radius(p)) * (p->flip ? -1.0f : 1.0f);
    return v2f(p->x + (p->inv ? -dx : dx), p->y);
}

double wheel_mu(const Craft *c, const Part *p, double grip, double vt) {
    if (p->state & PS_DEPLOYED) return grip;
    return c->thrustNow <= 0.0f && fabs(vt) < WHEEL_PARK_V ? grip : WHEEL_MU;
}

double wheel_spawn_turn(const Craft *c) {
    float lo = 1e9f, hi = -1e9f, reach = 1e9f, minx, miny, maxx, maxy;
    int i, n = 0, left = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float r;
        if (g_parts[p->def].kind != PK_WHEEL) continue;
        n++;
        left += p->flip != 0;
        if (p->y < lo) lo = p->y;
        if (p->y > hi) hi = p->y;
        r = fabsf(wheel_hub(p).x) + wheel_radius(p);
        if (r < reach) reach = r;
    }
    if ((left != 0 && left != n) || lo >= c->com.y || hi <= c->com.y) return 0.0;
    craft_bounds(c, &minx, &miny, &maxx, &maxy);
    if ((left ? -minx : maxx) > reach + SPAWN_HANG) return 0.0;
    return left ? SKY_PI * 0.5 : -SKY_PI * 0.5;
}
