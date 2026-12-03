// test_net_meet_util.c - see test_net_meet_util.h (no TESTs here).
#include <math.h>
#include "t.h"
#include "test_net_meet_util.h"
#include "test_flight_util.h"
#include "sim/dock.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/world_int.h"

void nm_ship(Craft *bp, int ports) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, ports > 1 ? P_DOCK_1 : P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static int port_of(const Craft *c, int nth) {
    int i;
    for (i = 0; i < c->nparts; i++) if (c->parts[i].def == P_DOCK_1 && nth-- == 0) return i;
    return 0;
}

void nm_face(NtSim *n, int k, int ua, int pa, int ub, int pb, double gap, double v) {
    World *w = n->w[k];
    const Craft *a = &w->crafts[world_find_uid(w, ua)];
    Craft *b = &w->crafts[world_find_uid(w, ub)];
    Vec2f ta = { 0, 0 }, tb = { 0, 0 }, na = { 0, 1 }, nb = { 0, 1 };
    Vec2d axis, fb;
    dock_face(a, port_of(a, pa), &ta, &na);
    dock_face(b, port_of(b, pb), &tb, &nb);
    axis = v2d_rot(v2d((double)na.x, (double)na.y), a->rot);
    fb = v2d_add(craft_local_to_world(a, ta), v2d_scale(axis, gap));
    b->soi = a->soi;
    b->onRails = 0;
    b->grounded = 0;
    b->rot = a->rot + SKY_PI + atan2((double)na.y, (double)na.x) - atan2((double)nb.y, (double)nb.x);
    b->angv = 0.0;
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, v));
    b->dockLock = 0.0f;
}

int nm_mine(const NtSim *n, int k) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (n->w[k]->crafts[i].alive && !n->w[k]->crafts[i].remote) return n->w[k]->crafts[i].uid;
    return -1;
}

int nm_owner(const NtSim *n, int uid) {
    int k, j, o = -1;
    for (k = 0; k < n->nk; k++) {
        if (n->frozen[k] || (j = world_find_uid(n->w[k], uid)) < 0 || n->w[k]->crafts[j].remote) continue;
        if (o >= 0) return -1;
        o = k;
    }
    return o;
}

static int s_left;
static int left(NtSim *n) {
    int k;
    for (k = 0; k < n->nk; k++) if (!n->frozen[k] && nt_count(n->w[k], 2) != s_left) return 0;
    return nt_agree(n) == NULL;
}

int nm_one(NtSim *n) { s_left = 1; return left(n); }

int nm_dock(NtSim *n, int k, int ua, int pa, int ub, int crafts) {
    int t, i;
    for (t = 0; t < 5; t++) {                      // a missed approach is flown again
        int o = nm_owner(n, ua);
        if (o < 0 || world_find_uid(n->w[k], ub) < 0) return 0;
        i = world_find_uid(n->w[o], ua);
        n->w[o]->crafts[i].angv = 0.0;
        nt_run(n, 4.0);
        nm_face(n, k, ua, pa, ub, 0, 0.6, 0.3);
        s_left = crafts;
        if (nt_until(n, 25.0, left)) return 1;
    }
    return 0;
}
