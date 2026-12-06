// hud_nums.c - see hud_nums.h.
#include <math.h>
#include <stdio.h>
#include "hud_nums.h"
#include "../sim/atmo.h"
#include "../sim/bodies.h"
#include "../sim/simint.h"
#include "../sim/thrust_lit.h"
#include "../sim/transfer.h"

int hudn_vert(double vUp, char *buf, int n) {
    double a = fabs(vUp);
    buf[0] = 0;
    if (!(a >= HUDN_STILL)) return 0;
    if (a < 9.95) snprintf(buf, (size_t)n, "%.1f M/S", a);
    else if (a < 9999.5) snprintf(buf, (size_t)n, "%.0f M/S", a);
    else snprintf(buf, (size_t)n, "%.0f KM/S", fmin(a / 1000.0, 999.0));
    return vUp > 0.0 ? 1 : -1;
}

double hudn_twr(const World *w, const Craft *c) {
    const Body *b = &g_bodies[c->soi];
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    double R = v2d_len(r), p, f;
    if (c->mass <= 0.0f || R <= 0.0) return -1.0;
    p = b->atmoHeight > 0.0 ? atmo_pressure_frac(c->soi, R - b->radius) : 0.0;
    f = craft_lit_thrust(c, p, v2d_len(v2d_sub(c->vel, body_vel(c->soi, w->time))));
    return f > 0.0 ? f / ((double)c->mass * b->gm / (R * R)) : -1.0;
}

double hudn_dv(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        const PartDef *d = &g_parts[c->parts[i].def];
        if (!part_alive(&c->parts[i])) continue;
        if (d->kind == PK_SRB || (d->kind == PK_ENGINE && d->jetMach <= 0.0f)) return transfer_dv_have(c);
    }
    return -1.0;
}

void hudn_twr_text(double twr, char *buf, int n) {
    if (twr < 0.0) snprintf(buf, (size_t)n, "TWR ---");
    else if (twr < 9.995) snprintf(buf, (size_t)n, "TWR %.2f", twr);
    else snprintf(buf, (size_t)n, "TWR %.0f", fmin(twr, 999.0));
}

void hudn_dv_text(double dv, char *buf, int n) {
    if (dv < 0.0) snprintf(buf, (size_t)n, "DV ---");
    else snprintf(buf, (size_t)n, "DV %.0f M/S", fmin(dv, 99999.0));
}

double hudn_burn_wait(double t, double burnTime, double now) {
    return t - (isfinite(burnTime) ? 0.5 * burnTime : 0.0) - now;   // the same as AUTO BURN
}

void hudn_burn_text(double wait, double left, char *buf, int n) {
    long s = wait > 0.0 ? (long)fmin(wait + 0.5, 1e9) : 0L;
    if (!(wait > 0.0))
        snprintf(buf, (size_t)n, left < 10.0 ? "BURN NOW %.1f M/S" : "BURN NOW %.0f M/S", fmax(left, 0.0));
    else if (s >= 86400L) snprintf(buf, (size_t)n, "BURN IN %ldD %ldH", s / 86400L, (s % 86400L) / 3600L);
    else if (s >= 3600L) snprintf(buf, (size_t)n, "BURN IN %ldH %02ldM", s / 3600L, (s % 3600L) / 60L);
    else snprintf(buf, (size_t)n, "BURN IN %ldM %02ldS", s / 60L, s % 60L);
}
