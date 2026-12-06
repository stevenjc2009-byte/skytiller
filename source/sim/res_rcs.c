// res_rcs.c - RCS thrusters (translate / turn) and the SAS target heading per mode.
// Nozzles (craft frame, side part, out = +x on the right side, -x when flipped):
//   quad: exhaust up, down and outward -> pushes the craft down, up and inward;
//   single: exhaust outward only -> pushes the craft inward.
// A nozzle fires by how much its push matches the translate command plus how much its
// torque matches the turn command. Thrust scales with Isp(p) / IspVac at a fixed mono flow.
#include <math.h>
#include "res_int.h"
#include "bodies.h"
#include "simint.h"

#define MAXN 3

// Push directions (unit, craft frame) of the nozzles of RCS part p; returns the count.
static int nozzles(const Part *p, Vec2d *f) {
    double out = p->flip ? -1.0 : 1.0, up = p->inv ? -1.0 : 1.0;   // inv: turned 180 deg
    out *= up;
    if (p->def == P_RCS_SINGLE) { f[0] = v2d(-out, 0.0); return 1; }
    f[0] = v2d(0.0, -up);
    f[1] = v2d(0.0, up);
    f[2] = v2d(-out, 0.0);
    return 3;
}

static double nozzle_torque(const Craft *c, const Part *p, Vec2d f) {
    double dx = (double)(p->x - c->com.x), dy = (double)(p->y - c->com.y);
    return dx * f.y - dy * f.x;
}

static double isp_scale(const PartDef *d, double pfrac) {
    double isp = (double)d->ispVac + (double)(d->ispSl - d->ispVac) * pfrac;
    return d->ispVac > 0.0f && isp > 0.0 ? isp / (double)d->ispVac : 0.0;
}

static double max_torque(const Craft *c) {
    double m = 0.0;
    int i, k, n;
    Vec2d f[MAXN];
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].kind != PK_RCS) continue;
        n = nozzles(p, f);
        for (k = 0; k < n; k++) {
            double t = fabs(nozzle_torque(c, p, f[k]));
            if (t > m) m = t;
        }
    }
    return m;
}

double res_rcs_torque_cap(const Craft *c, double pfrac) {
    double sum = 0.0, mono, cap;
    int i, k, n;
    Vec2d f[MAXN];
    if (!c->rcsOn || c->kind == CRAFT_ASTRONAUT) return 0.0;
    res_pool_get(c, PC_MONO, &mono, &cap);
    if (mono <= 0.0) return 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p) || d->kind != PK_RCS) continue;
        n = nozzles(p, f);
        for (k = 0; k < n; k++) {
            double t = nozzle_torque(c, p, f[k]);
            if (t > 0.0) sum += t * (double)d->rcsThrust * isp_scale(d, pfrac);   // CCW nozzles
        }
    }
    return sum;
}

double res_rcs(Craft *c, double pfrac, double dt, double rx, double ry, double rot,
               Vec2d *forceLocal, double *torque) {
    double tmax, mono, cap, need = 0.0, frac = 1.0, total = 0.0, fx = 0.0, fy = 0.0, tq = 0.0;
    int i, k, n, pass;
    Vec2d f[MAXN];
    *forceLocal = v2d(0.0, 0.0);
    *torque = 0.0;
    if (!c->rcsOn || c->kind == CRAFT_ASTRONAUT || dt <= 0.0) return 0.0;
    if (!isfinite(rx) || !isfinite(ry) || !isfinite(rot)) return 0.0;
    rx = clampd(rx, -1.0, 1.0);
    ry = clampd(ry, -1.0, 1.0);
    rot = clampd(rot, -1.0, 1.0);
    if (rx == 0.0 && ry == 0.0 && rot == 0.0) return 0.0;
    res_pool_get(c, PC_MONO, &mono, &cap);
    if (mono <= 0.0) return 0.0;
    tmax = max_torque(c);
    for (pass = 0; pass < 2; pass++) {   // pass 0: mono needed, pass 1: fire
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            const PartDef *d = &g_parts[p->def];
            if (!part_alive(p) || d->kind != PK_RCS) continue;
            n = nozzles(p, f);
            for (k = 0; k < n; k++) {
                double t = nozzle_torque(c, p, f[k]);
                double a = f[k].x * rx + f[k].y * ry + (tmax > 1e-6 ? rot * t / tmax : 0.0);
                if (a <= 0.0) continue;
                if (a > 1.0) a = 1.0;
                if (pass == 0) {
                    need += a * (double)d->rcsThrust / ((double)d->ispVac * SIM_G0) * dt;
                } else {
                    double F = a * frac * (double)d->rcsThrust * isp_scale(d, pfrac);
                    fx += F * f[k].x;
                    fy += F * f[k].y;
                    tq += F * t;
                    total += F;
                }
            }
        }
        if (pass == 0) {
            if (need <= 0.0) return 0.0;
            if (need > mono) frac = mono / need;
            if (!(c->cheat & CHEAT_FUEL)) res_pool_add(c, PC_MONO, -need * frac);   // debug INFINITE FUEL: kept
        }
    }
    *forceLocal = v2d(fx, fy);
    *torque = tq;
    return total;
}

double res_sas_target(const Craft *c, double t) {
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, t));
    Vec2d v = v2d_sub(c->vel, body_vel(c->soi, t)), d;
    if (!c->sas) return NAN;
    switch (c->sasMode) {
    case SAS_PROGRADE:
    case SAS_RETROGRADE:
        if (v2d_len(v) < RES_SAS_MIN_V) return NAN;   // no clear direction: stop the spin
        d = c->sasMode == SAS_PROGRADE ? v : v2d_scale(v, -1.0);
        break;
    case SAS_RADIAL_IN: d = v2d_scale(r, -1.0); break;
    case SAS_RADIAL_OUT:
    case SAS_SURFACE_UP: d = r; break;   // 2D, bodies do not spin: up = away from the centre
    default: return NAN;
    }
    if (v2d_len(d) <= 0.0) return NAN;
    return atan2(-d.x, d.y);
}

double res_rcs_accel(const Craft *c, Vec2d dir) {
    double mono, cap, sum = 0.0;
    int i, k, n;
    Vec2d f[MAXN];
    if (c->kind == CRAFT_ASTRONAUT || c->mass <= 0.0f) return 0.0;
    res_pool_get(c, PC_MONO, &mono, &cap);
    if (mono <= 0.0) return 0.0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p) || d->kind != PK_RCS) continue;
        n = nozzles(p, f);
        for (k = 0; k < n; k++) {
            double a = f[k].x * dir.x + f[k].y * dir.y;
            if (a > 0.0) sum += a * (double)d->rcsThrust * isp_scale(d, 0.0);
        }
    }
    return sum / (double)c->mass;
}
