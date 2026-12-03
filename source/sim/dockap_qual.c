// dockap_qual.c - which crafts can fly a docking run (A) or be docked to (B), and why not.
#include <math.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "dock.h"
#include "dockap.h"
#include "res_int.h"
#include "simint.h"
#include "resources.h"

static int in_orbit(const World *w, const Craft *c) {
    Orbit o;
    if (c->grounded || c->parked || !ap_orbit(w, c, &o)) return 0;
    return o.e < 1.0 && o.rp >= transfer_safe_radius(c->soi);
}

static int free_port(const Craft *c) {
    Vec2f t, n;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (dock_face(c, i, &t, &n)) return 1;
    return 0;
}

static int engine_fuel(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        float fu, cap;
        if (!part_alive(&c->parts[i]) || g_parts[c->parts[i].def].kind != PK_ENGINE) continue;
        craft_fuel_group(c, i, &fu, &cap);
        if (fu > 0.0f) return 1;
    }
    return 0;
}

static int has_rcs(const Craft *c) {   // thrusters that push every way (translation needs all four)
    return res_rcs_accel(c, v2d(1.0, 0.0)) > 0.0 && res_rcs_accel(c, v2d(-1.0, 0.0)) > 0.0 &&
           res_rcs_accel(c, v2d(0.0, 1.0)) > 0.0 && res_rcs_accel(c, v2d(0.0, -1.0)) > 0.0;
}

static int any_rcs_part(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_RCS) return 1;
    return 0;
}

const char *dockap_why_a(const World *w, int ci) {
    const Craft *c;
    double mono, cap;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive) return "NO CRAFT";
    c = &w->crafts[ci];
    if (c->kind != CRAFT_ROCKET || c->destroyedFlag) return "NOT A SHIP";
    if (!in_orbit(w, c)) return "NOT IN ORBIT";
    if (!free_port(c)) return "NO FREE DOCKING PORT";
    if (!res_can_steer(c)) return "NO CONTROL";
    res_pool_get(c, PC_MONO, &mono, &cap);
    if (!engine_fuel(c) && mono <= 0.0) return "NO FUEL";
    if (!any_rcs_part(c)) return "NEEDS RCS";
    if (mono <= 0.0) return "NO RCS FUEL";
    if (!has_rcs(c)) return "NEEDS RCS BOTH WAYS";
    return NULL;
}

int dockap_pick_ports(const Craft *a, const Craft *b, int *pa, int *pb) {
    Vec2f ta, tb, na, nb;
    double best = 1e30;
    int i, j, found = 0;
    for (i = 0; i < a->nparts; i++) {
        if (!dock_face(a, i, &ta, &na)) continue;
        for (j = 0; j < b->nparts; j++) {
            double d;
            if (!dock_face(b, j, &tb, &nb)) continue;
            if (fabsf(g_parts[a->parts[i].def].w - g_parts[b->parts[j].def].w) > 0.05f) continue;
            d = v2d_len(v2d_sub(craft_local_to_world(a, ta), craft_local_to_world(b, tb)));
            if (d < best) { best = d; *pa = i; *pb = j; found = 1; }
        }
    }
    return found;
}

const char *dockap_why_b(const World *w, int a, int b) {
    const Craft *ca, *cb;
    int pa, pb;
    if (a < 0 || a >= WORLD_MAX_CRAFTS || b < 0 || b >= WORLD_MAX_CRAFTS || !w->crafts[b].alive) return "NO CRAFT";
    if (a == b) return "THIS IS THE FLYING CRAFT";
    ca = &w->crafts[a];
    cb = &w->crafts[b];
    if (cb->kind != CRAFT_ROCKET || cb->destroyedFlag) return "NOT A SHIP";
    if (cb->soi != ca->soi) return "DIFFERENT PLANET";
    if (!in_orbit(w, cb)) return "NOT IN ORBIT";
    if (!free_port(cb)) return "NO FREE DOCKING PORT";
    if (!dockap_pick_ports(ca, cb, &pa, &pb)) return "NO PORT THAT FITS";
    return NULL;
}
