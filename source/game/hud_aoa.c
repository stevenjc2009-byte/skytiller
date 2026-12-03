// hud_aoa.c - angle of attack: how far the nose points away from the way the plane flies.
#include <math.h>
#include "hud_aoa.h"
#include "../sim/aero_wing.h"
#include "../sim/atmo.h"
#include "../sim/bodies.h"
#include "../sim/simint.h"

#define AOA_MIN_SPEED 10.0   // m/s: slower than this the angle means nothing
#define AOA_MIN_Q 5.0        // Pa: too little air to fly on

int hud_aoa(const Craft *c, Vec2d r, Vec2d v, double *deg, int *stall) {
    double sp = v2d_len(v), rho, a;
    int i, wing = 0;
    if (c->kind != CRAFT_ROCKET || c->grounded || c->parked || c->onRails || sp < AOA_MIN_SPEED) return 0;
    for (i = 0; i < c->nparts && !wing; i++)
        wing = g_parts[c->parts[i].def].kind == PK_WING && part_alive(&c->parts[i]);
    if (!wing) return 0;
    rho = atmo_density(c->soi, v2d_len(r) - g_bodies[c->soi].radius);
    if (0.5 * rho * sp * sp < AOA_MIN_Q) return 0;
    a = fabs(wrap_angle(atan2(-v.x, v.y) - c->rot));
    *deg = a * 180.0 / SKY_PI;
    if (a > 0.5 * SKY_PI) a = SKY_PI - a;   // tail first a wing works the same
    *stall = a > (double)WING_STALL;
    return 1;
}
