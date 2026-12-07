// autopilot_node.c - the autopilot flying the map's maneuver nodes: warp to the node, turn
// along the burn, burn its delta-v centred on the node time (the course-correction burn's
// way of counting delta-v), stop. Started by ap_start_node (one burn) or ap_start_nodes (a
// list: each burn is worked out when the craft is at its body; a burn that sends it into
// another SOI is followed by a small correction, or a trip to a moon arrives far off the plan).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "bodies.h"

#define TRIM_LEAD 120.0   // s between the burn and its correction, at least
#define TRIM_MAX 60.0     // m/s: more than this is not a correction any more

// What a node run needs of the world, and the run set up. 0 = refused.
static int begin(Autopilot *ap, const World *w) {
    const Craft *c;
    const char *why;
    memset(ap, 0, sizeof *ap);
    ap->nodeMode = 1;
    ap->target = ap->legTarget = -1;
    ap->tStart = ap->tLast = w->time;
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].kind != CRAFT_ROCKET) {
        ap_abort(ap, "NO ROCKET");
        return 0;
    }
    c = &w->crafts[w->active];
    if ((why = ap_turned_why(c, 0)) != NULL) { ap_abort(ap, why); return 0; }
    ap->target = ap->legTarget = c->soi;
    ap->craftUid = c->uid;
    ap->lastSoi = c->soi;
    ap->tStage = -1e9;
    return 1;
}

static int first_burn(Autopilot *ap, const World *w, double t, double dv) {
    ap->nodeBurn = transfer_burn_time(&w->crafts[w->active], dv);
    if (!isfinite(ap->nodeBurn)) { ap_abort(ap, "NOT ENOUGH DELTA-V"); return 0; }
    if (t + 0.5 * ap->nodeBurn < w->time) { ap_abort(ap, "NODE PASSED"); return 0; }
    ap->tm = t;
    return 1;
}

int ap_start_node(Autopilot *ap, const World *w, double tNode, Vec2d dv) {
    double n = v2d_len(dv);
    if (!begin(ap, w)) return 0;
    if (!(n > 0.05) || !isfinite(n)) { ap_abort(ap, "NODE HAS NO BURN"); return 0; }
    if (!first_burn(ap, w, tNode, n)) return 0;
    ap->dvWant = dv;
    ap->dvPlanned = n;
    ap_set_phase(ap, w, AP_NODE);
    return 1;
}

// Where the plan leaves each burn's SOI on the way to the next burn.
static void find_aims(Autopilot *ap, const World *w, const Craft *c) {
    Orbit o;
    MnvPredict p;
    int i;
    if (!ap_orbit(w, c, &o)) return;
    for (i = 0; i + 1 < ap->nNodes && ap->nodes[i].body == o.body; i++) {
        const MnvBurn *b = &ap->nodes[i];
        if (!mnv_predict(&o, b->t, b->pro, b->rad, &p)) return;
        if (b[1].body == o.body) { o = p.after; continue; }
        if (p.enc && p.innerOk && p.child == b[1].body) o = p.inner;
        else if (p.exits && p.outerOk && p.outer.body == b[1].body) o = p.outer;
        else return;
        orbit_state_at(&p.after, p.tEnd, &ap->aim[i], NULL);
        ap->aimT[i] = p.tEnd;
    }
}

// Delta-v at time t on o that puts the craft at `aim` at tAim (Newton on the two components).
static int aim_dv(const Orbit *o, double t, Vec2d aim, double tAim, Vec2d *out) {
    Vec2d r, v, dv = v2d(0.0, 0.0), q[3];
    const double h = 0.002;
    int it, j;
    orbit_state_at(o, t, &r, &v);
    for (it = 0; it < 10; it++) {
        double a, b, c, d, det;
        Vec2d e;
        for (j = 0; j < 3; j++) {
            Orbit n;
            Vec2d u = v2d(v.x + dv.x + (j == 1 ? h : 0.0), v.y + dv.y + (j == 2 ? h : 0.0));
            if (orbit_from_state(&n, o->body, o->gm, r, u, t) != 0) return 0;
            orbit_state_at(&n, tAim, &q[j], NULL);
        }
        e = v2d_sub(aim, q[0]);
        if (v2d_len(e) < 100.0) { *out = dv; return 1; }
        a = (q[1].x - q[0].x) / h; b = (q[2].x - q[0].x) / h;
        c = (q[1].y - q[0].y) / h; d = (q[2].y - q[0].y) / h;
        det = a * d - b * c;
        if (!(fabs(det) > 1e-6)) return 0;
        dv.x += (d * e.x - b * e.y) / det;
        dv.y += (a * e.y - c * e.x) / det;
    }
    return 0;
}

// After a burn that leaves the SOI: the correction, if it is worth one and can be flown.
static int start_trim(Autopilot *ap, const World *w, const Craft *c) {
    double T = ap->aimT[ap->iNode], t = w->time + TRIM_LEAD + 0.03 * (T - w->time), n;
    Orbit o;
    if (T < t + TRIM_LEAD || !ap_orbit(w, c, &o) || !aim_dv(&o, t, ap->aim[ap->iNode], T, &ap->dvWant)) return 0;
    n = v2d_len(ap->dvWant);
    if (n < 0.05 || n > TRIM_MAX) return 0;
    ap->nodeBurn = transfer_burn_time(c, n);
    if (!isfinite(ap->nodeBurn)) return 0;
    ap->tm = t;
    ap->trim = 1;
    ap_set_phase(ap, w, AP_NODE);
    return 1;
}

int ap_start_nodes(Autopilot *ap, const World *w, const MnvBurn *list, int n) {
    int i;
    if (!begin(ap, w)) return 0;
    for (i = 0; i < n && ap->nNodes < MNV_PLAN_MAX; i++) {
        double dv = hypot(list[i].pro, list[i].rad);
        if (!(dv > 0.05) || !isfinite(dv)) continue;   // a burn not pulled out yet
        ap->nodes[ap->nNodes++] = list[i];
        ap->dvPlanned += dv;
    }
    if (ap->nNodes == 0) { ap_abort(ap, "NODE HAS NO BURN"); return 0; }
    if (!isfinite(transfer_burn_time(&w->crafts[w->active], ap->dvPlanned))) {   // all of them together
        ap_abort(ap, "NOT ENOUGH DELTA-V");
        return 0;
    }
    if (!first_burn(ap, w, ap->nodes[0].t, hypot(ap->nodes[0].pro, ap->nodes[0].rad))) return 0;
    find_aims(ap, w, &w->crafts[w->active]);
    ap_set_phase(ap, w, AP_NODE);
    return 1;
}

// A burn of the list: its direction on the orbit the craft is on now. 0 = not at its body yet
// (coasting there, or given up).
static int list_burn(Autopilot *ap, const World *w, const Craft *c, double dt, double tLeft, ApControl *k) {
    const MnvBurn *b = &ap->nodes[ap->iNode];
    Orbit o;
    char tt[16];
    if (c->soi == b->body && ap_orbit(w, c, &o)) {
        ap->dvWant = mnv_dv_vec(&o, ap->tm, b->pro, b->rad);
        return 1;
    }
    if (tLeft < -120.0) { ap_abort(ap, "MISSED THE NODE"); return 0; }
    tr_fmt_time(tt, (int)sizeof tt, tLeft > 0.0 ? tLeft : 0.0);
    snprintf(k->status, sizeof k->status, "COASTING TO %s NODE IN %s", ap_body_name(b->body), tt);
    k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
    return 0;
}

// The burn is done: on to the next one of the list. 0 = that was the last.
static int next_burn(Autopilot *ap, const World *w, const Craft *c) {
    const MnvBurn *b;
    if (ap->iNode + 1 >= ap->nNodes) return 0;
    if (ap->trim) ap->trim = 0;
    else if (start_trim(ap, w, c)) return 1;
    b = &ap->nodes[++ap->iNode];
    ap->tm = b->t;
    ap->nodeBurn = transfer_burn_time(c, hypot(b->pro, b->rad));
    if (!isfinite(ap->nodeBurn)) ap_abort(ap, "NOT ENOUGH DELTA-V");
    else ap_set_phase(ap, w, AP_NODE);
    return 1;
}

void ap_node(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    double tLeft = ap->tm - 0.5 * ap->nodeBurn - w->time, n, off;
    Vec2d rem;
    char tt[16], no[16] = "";
    if (ap->nNodes > 0 && ap->nodes[ap->iNode].no > 0)
        snprintf(no, sizeof no, ap->trim ? " %d TRIM" : " %d", ap->nodes[ap->iNode].no);
    if (!ap->burning && ap->nNodes > 0 && !ap->trim && !list_burn(ap, w, c, dt, tLeft, k)) return;
    rem = v2d_sub(ap->dvWant, ap->dvDone);
    n = v2d_len(rem);
    if (!ap->burning) {
        ap->dvDone = v2d(0.0, 0.0);   // count only the node burn itself
        rem = ap->dvWant;
        if (tLeft > AP_POINT_LEAD) {
            tr_fmt_time(tt, (int)sizeof tt, tLeft);
            snprintf(k->status, sizeof k->status, "WAITING FOR NODE%s %s", no, tt);
            k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
            if (k->warp > WORLD_PHYS_WARP_MAX) return;   // on rails: the nose cannot turn
            ap_steer(c, ap_heading_of(rem), 0.0, k);
            return;
        }
        snprintf(k->status, sizeof k->status, "TURNING FOR NODE%s", no);
        ap_steer(c, ap_heading_of(rem), 0.0, k);
        k->warp = ap_warp_for(dt, tLeft, 0);
        if (tLeft <= 0.0 && ap_off(c, rem) < 0.06) ap->burning = 1;
        else if (tLeft < -120.0) ap_abort(ap, "MISSED THE NODE");
        return;
    }
    snprintf(k->status, sizeof k->status, n < 1.0 ? "NODE BURN%s %.2f M/S" : "NODE BURN%s %.1f M/S", no, n);
    if (n < 0.02 || v2d_dot(rem, ap->dvWant) <= 0.0) {
        k->throttle = 0.0f;
        if (!next_burn(ap, w, c)) ap_set_phase(ap, w, AP_DONE);
        return;
    }
    if (w->time > ap->tm + ap->nodeBurn + 600.0) { ap_abort(ap, "NODE BURN TOO LONG"); return; }
    ap_steer(c, ap_heading_of(rem), 1.0, k);
    off = ap_off(c, rem);
    if (off < 0.05 || (n < 0.5 && off < 0.15)) k->throttle = (float)ap_throttle_for(c, n, w->time - ap->tLast);
}
