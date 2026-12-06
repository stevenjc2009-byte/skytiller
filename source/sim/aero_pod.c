// aero_pod.c - the pull that turns a returning capsule's shield into the wind (FLY-1). Only a
// craft made of pods, heat shields, chutes and small fittings gets it; every other craft flies
// exactly as before. It acts like the capsule's mass sitting a little nearer the shield.
#include <math.h>
#include "aero_pod.h"
#include "bodies.h"
#include "simint.h"

#define POD_TURN 0.9    // pull: torque = POD_TURN * q * width^3 side on (the air alone pushes the other way by up to 0.6)
#define POD_DAMP 1.6    // how fast the swing dies out

// The craft's widest live heat shield, or -1 when it is not a lone capsule.
int aero_pod_shield(const Craft *c) {
    int i, pod = 0, s = -1;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p)) continue;
        switch (g_parts[p->def].kind) {
        case PK_POD: pod = 1; break;
        case PK_HEATSHIELD: if (s < 0 || g_parts[p->def].w > g_parts[c->parts[s].def].w) s = i; break;
        case PK_CHUTE: case PK_RCS: case PK_LIGHT: case PK_LADDER: case PK_ANTENNA: case PK_SOLAR:
        case PK_BATTERY: case PK_GENERATOR: case PK_MONOTANK: case PK_DOCK: case PK_FLAG: case PK_PROBE: break;
        default: return -1;   // a tank, an engine, a decoupler...: not a lone capsule
        }
    }
    return pod ? s : -1;
}

int aero_pod_hard_fall(const Craft *c, double down) {
    int i;
    if (c->soi != BODY_TITAN || down <= TITAN_FALL_V || aero_pod_shield(c) < 0) return 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (part_alive(p) && g_parts[p->def].kind == PK_CHUTE && (p->state & PS_ACTIVE)) return 0;
    }
    return 1;
}

double aero_pod_torque(const Craft *c, double vlx, double vly, double q, double rho, double speed,
                       double *damp) {
    int s = aero_pod_shield(c);
    double w, f;
    if (s < 0) return 0.0;
    w = (double)g_parts[c->parts[s].def].w;
    if (c->parts[s].y > c->com.y) { vlx = -vlx; vly = -vly; }   // shield on top: that side goes first
    f = vly > 0.0 ? (vlx >= 0.0 ? 1.0 : -1.0) : vlx;   // full pull while the shield trails: no dead spot
    *damp += POD_DAMP * rho * speed * w * w * w * w;
    return POD_TURN * q * w * w * w * f;
}
