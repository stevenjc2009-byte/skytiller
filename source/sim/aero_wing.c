// aero_wing.c - wing lift curve, wing forces and control-surface deflection (FEAT-1).
// Cheap on purpose (Old 3DS): one atan2f and a few multiplies per wing per physics step.
#include <math.h>
#include "aero_wing.h"
#include "simint.h"

#define WING_STALL_W 0.1745329f  // rad (10 deg): lift falls to the flat-plate value over this
#define WING_FLAT 0.9f           // stalled: flat-plate lift CL = 0.9 sin 2a
#define WING_CDN 1.8f            // stalled: flat-plate drag CD = 1.8 sin^2 a
#define WING_K 0.07f             // induced drag CDi = k CL^2 (aspect ratio ~6)
#define WING_DAMP 2.5            // 0.5 * lift slope: pitch damping of a wing swinging through the air
#define HALF_PI_F 1.5707963f

float aero_wing_cl(float a, float *cd) {
    float r = a, ar, cl, t = 0.0f, s;
    while (r > HALF_PI_F) r -= 2.0f * HALF_PI_F;   // a plate works the same either way round
    while (r < -HALF_PI_F) r += 2.0f * HALF_PI_F;
    ar = fabsf(r);
    if (ar <= WING_STALL) {
        cl = WING_CLA * r;
    } else {
        t = (ar - WING_STALL) / WING_STALL_W;
        if (t > 1.0f) t = 1.0f;
        cl = (1.0f - t) * WING_CLA * (r > 0.0f ? WING_STALL : -WING_STALL) +
             t * WING_FLAT * sinf(2.0f * r);
    }
    if (cd) {
        s = sinf(r);
        *cd = WING_K * cl * cl + WING_CDN * s * s * t;
    }
    return cl;
}

// Deflection direction of a control surface: + when more angle of attack turns the craft CCW.
// (-uy, ux) is the lift direction for positive lift; its torque arm about the com is dx*ux + dy*uy.
static double surf_arm(double dx, double dy, double ux, double uy) { return dx * ux + dy * uy; }

void aero_wing_force(const Part *p, double dx, double dy, double ux, double uy, double q,
                     double rho, double speed, double *fx, double *fy, double *tq, double *damp) {
    const PartDef *d = &g_parts[p->def];
    float a = atan2f((float)ux, (float)-uy), cl, cd;
    double L, D, lx, ly;
    if (d->gimbal > 0.0f) {
        float del = clampf(p->anim, -1.0f, 1.0f) * d->gimbal;
        a += surf_arm(dx, dy, ux, uy) >= 0.0 ? del : -del;
    }
    cl = aero_wing_cl(a, &cd);
    L = q * (double)d->area * (double)cl;
    D = q * (double)d->area * (double)cd;
    lx = -uy * L + ux * D;
    ly = ux * L + uy * D;
    *fx += lx;
    *fy += ly;
    *tq += dx * ly - dy * lx;
    *damp += WING_DAMP * rho * speed * (double)d->area * (dx * dx + dy * dy);
}

void aero_surfaces(Craft *c, Vec2d vAir, double rho, double rin, double tWant, double dt) {
    double speed = v2d_len(vAir), ux = 0.0, uy = 0.0, q = 0.0, cap = 0.0, u;
    int i, any = 0;
    if (speed > 0.01 && rho > 0.0) {
        double cs = cos(c->rot), sn = sin(c->rot);
        ux = -(vAir.x * cs + vAir.y * sn) / speed;
        uy = -(-vAir.x * sn + vAir.y * cs) / speed;
        q = 0.5 * rho * speed * speed;
    }
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (d->kind != PK_WING || d->gimbal <= 0.0f || !part_alive(p)) continue;
        any = 1;
        cap += q * (double)d->area * (double)WING_CLA * (double)d->gimbal *
               fabs(surf_arm((double)(p->x - c->com.x), (double)(p->y - c->com.y), ux, uy));
    }
    if (!any) return;
    if (rin != 0.0) u = clampd(rin, -1.0, 1.0);
    else u = cap > 1e-6 ? clampd(tWant / cap, -1.0, 1.0) : 0.0;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (d->kind != PK_WING || d->gimbal <= 0.0f || !part_alive(p)) continue;
        p->aux = clampf(p->aux + (float)(clampd(rin, -1.0, 1.0) * dt) * WING_TRIM_RATE, -1.0f, 1.0f);
        p->anim = clampf(p->aux + (float)u, -1.0f, 1.0f);
    }
}
