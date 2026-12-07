// aero.c - drag with 1D occlusion, fin lift, wing lift (aero_wing.c), parachute drag (see PLAN "Aero").
// Parts are sorted by how far upstream their leading edge is (from the last step's order, which is
// still right until the air comes from another side); each part's interval
// across the flow is reduced by the intervals already covered by upstream parts.
#include <math.h>
#include <string.h>
#include "aero.h"
#include "aero_wing.h"
#include "aero_pod.h"
#include "simint.h"

#define FIN_CL 1.0
#define FIN_DAMP 4.0   // extra pitch damping from fins (gameplay: settles in a few s)
#define SIDE_CD 0.9

static void cd_faces(const Part *p, double *top, double *bot, double *side) {
    const PartDef *d = &g_parts[p->def];
    *top = *bot = d->cd;
    *side = SIDE_CD;
    switch (d->kind) {
    case PK_NOSE: *bot = 0.9; *side = 0.6; break;
    case PK_POD: case PK_PROBE: *bot = 1.0; break;
    case PK_FAIRING:
        if (!(p->state & (PS_ACTIVE | PS_HALF))) *bot = 0.9;
        else *top = *bot = 0.9;
        break;
    case PK_SHELL:   // on its base: a nose cone in front; flying off: a tumbling curved plate
        if (!(p->state & PS_HALF)) *bot = 0.9;
        else *top = *bot = 0.9;
        break;
    case PK_FIN: *side = d->cd; break;
    case PK_WING: *side = 0.05; break;   // thin edge on; the angle-of-attack drag is aero_wing.c's
    default: break;
    }
    if (p->inv) {   // the turned half of a docked craft: its nose faces -y, so top and bottom swap
        double t = *top;
        *top = *bot;
        *bot = t;
    }
}

void aero_compute(Craft *c, Vec2d vAir, double rho, AeroOut *out) {
    float front[CRAFT_MAX_PARTS];
    static struct { float cx, cy, w, h; } rc[CRAFT_MAX_PARTS];
    int order[CRAFT_MAX_PARTS];
    uint8_t skip[CRAFT_MAX_PARTS];
    double lo[CRAFT_MAX_PARTS + 1], hi[CRAFT_MAX_PARTS + 1];
    double speed = v2d_len(vAir), cs = cos(c->rot), sn = sin(c->rot);
    double vlx, vly, plx, ply, q, fx = 0.0, fy = 0.0, tq = 0.0, damp = 0.0;
    int i, j, k, n = 0, ns = 0, m = 0;
    out->force = v2d(0.0, 0.0);
    out->torque = 0.0;
    out->damp = 0.0;
    if (speed < 0.01 || rho <= 0.0) {
        for (i = 0; i < c->nparts; i++) c->parts[i].exposed = 0.0f;
        return;
    }
    vlx = (vAir.x * cs + vAir.y * sn) / speed; // flow direction in the craft frame
    vly = (-vAir.x * sn + vAir.y * cs) / speed;
    plx = -vly;
    ply = vlx;
    q = 0.5 * rho * speed * speed;
    if (c->aeroN != c->nparts) { // parts came or went: start from the list order
        for (i = 0; i < c->nparts; i++) c->aeroOrd[i] = (uint8_t)i;
        c->aeroN = c->nparts;
    }
    for (k = 0; k < c->nparts; k++) { // insertion sort by leading edge, most upstream first
        float fr;
        Part *p;
        i = c->aeroOrd[k];
        p = &c->parts[i];
        p->exposed = 0.0f;
        if (!part_alive(p) || (p->state & PS_SHIELDED)) { skip[ns++] = (uint8_t)i; continue; }
        part_rect(p, &rc[i].cx, &rc[i].cy, &rc[i].w, &rc[i].h);
        fr = (float)((double)(rc[i].cx - c->com.x) * vlx + (double)(rc[i].cy - c->com.y) * vly +
                     fabs((double)rc[i].w * 0.5 * vlx) + fabs((double)rc[i].h * 0.5 * vly));
        for (j = n; j > 0 && (front[j - 1] < fr || (front[j - 1] == fr && order[j - 1] > i)); j--) {
            front[j] = front[j - 1];
            order[j] = order[j - 1];   // same edge: the lower part number goes first
        }
        front[j] = fr;
        order[j] = i;
        n++;
    }
    for (i = 0; i < n; i++) c->aeroOrd[i] = (uint8_t)order[i];
    memcpy(c->aeroOrd + n, skip, (size_t)ns);
    for (i = 0; i < n; i++) {
        Part *p = &c->parts[order[i]];
        const PartDef *d = &g_parts[p->def];
        float cx = rc[order[i]].cx, cy = rc[order[i]].cy, w = rc[order[i]].w, h = rc[order[i]].h;
        double dx, dy, cp, hw, a, b, cov = 0.0, ew, ct, cb, csd, cdx, f, r2;
        int ins;
        dx = cx - c->com.x;
        dy = cy - c->com.y;
        cp = dx * plx + dy * ply;
        hw = fabs((double)w * 0.5 * plx) + fabs((double)h * 0.5 * ply);
        a = cp - hw;
        b = cp + hw;
        for (k = 0; k < m; k++) {
            double o0 = lo[k] > a ? lo[k] : a, o1 = hi[k] < b ? hi[k] : b;
            if (o1 > o0) cov += o1 - o0;
        }
        ew = (b - a) - cov;
        if (ew < 0.0) ew = 0.0;
        // merge [a,b] into the sorted disjoint interval list
        for (ins = 0; ins < m && lo[ins] < a; ins++) {}
        for (k = m; k > ins; k--) { lo[k] = lo[k - 1]; hi[k] = hi[k - 1]; }
        lo[ins] = a;
        hi[ins] = b;
        m++;
        for (k = 0, j = 1; j < m; j++) {
            if (lo[j] <= hi[k]) { if (hi[j] > hi[k]) hi[k] = hi[j]; }
            else { k++; lo[k] = lo[j]; hi[k] = hi[j]; }
        }
        m = k + 1;
        p->exposed = (float)(b - a > 1e-6 ? ew / (b - a) : 0.0);
        r2 = dx * dx + dy * dy;
        if (ew > 0.0) {
            cd_faces(p, &ct, &cb, &csd);
            cdx = vly >= 0.0 ? ct : cb;
            cdx = cdx * vly * vly + csd * vlx * vlx;
            f = q * cdx * ew * (double)w;
            fx -= vlx * f;
            fy -= vly * f;
            tq += dx * (-vly * f) - dy * (-vlx * f);
            damp += 0.5 * rho * speed * cdx * ew * (double)w * r2;
        }
        if (d->kind == PK_FIN) {
            double ux = -vlx, uy = -vly, s2 = 2.0 * fabs(ux) * fabs(uy), L, lx, ly;
            double sg = (-uy * (ux >= 0.0 ? 1.0 : -1.0)) >= 0.0 ? 1.0 : -1.0;
            L = q * (double)d->area * FIN_CL * s2;
            lx = -uy * sg * L;
            ly = ux * sg * L;
            fx += lx;
            fy += ly;
            tq += dx * ly - dy * lx;
            damp += FIN_DAMP * rho * speed * (double)d->area * FIN_CL * r2;
        } else if (d->kind == PK_WING) {
            aero_wing_force(p, dx, dy, -vlx, -vly, q, rho, speed, &fx, &fy, &tq, &damp);
        }
    }
    for (i = 0; i < c->nparts; i++) { // parachutes: outside the occlusion model
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        double A, f, dx, dy;
        if (d->kind != PK_CHUTE || !part_alive(p) || !(p->state & PS_ACTIVE)) continue;
        A = d->area * ((p->state & PS_CHUTE_FULL)
                           ? CHUTE_SEMI_FRAC + (1.0f - CHUTE_SEMI_FRAC) * p->anim
                           : CHUTE_SEMI_FRAC * p->anim);
        f = q * A;
        dx = p->x - c->com.x;
        dy = p->y - c->com.y;
        fx -= vlx * f;
        fy -= vly * f;
        tq += dx * (-vly * f) - dy * (-vlx * f);
        damp += rho * speed * A * (dx * dx + dy * dy);
    }
    tq += aero_pod_torque(c, vlx, vly, q, rho, speed, &damp);   // a lone capsule turns its shield forward
    out->force = v2d(fx * cs - fy * sn, fx * sn + fy * cs);
    out->torque = tq;
    out->damp = damp;
}
