// autopilot_node.c - the autopilot flying the map's maneuver node: warp to the node, turn
// along the burn, burn its delta-v centred on the node time (the course-correction burn's
// way of counting delta-v), stop. Started by ap_start_node (autopilot.h).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "bodies.h"

int ap_start_node(Autopilot *ap, const World *w, double tNode, Vec2d dv) {
    const Craft *c;
    double n = v2d_len(dv);
    memset(ap, 0, sizeof *ap);
    ap->nodeMode = 1;
    ap->target = ap->legTarget = -1;
    ap->tStart = ap->tLast = w->time;
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].kind != CRAFT_ROCKET) {
        ap_abort(ap, "NO ROCKET");
        return 0;
    }
    c = &w->crafts[w->active];
    if (!(n > 0.05) || !isfinite(n)) { ap_abort(ap, "NODE HAS NO BURN"); return 0; }
    ap->nodeBurn = transfer_burn_time(c, n);
    if (!isfinite(ap->nodeBurn)) { ap_abort(ap, "NOT ENOUGH DELTA-V"); return 0; }
    if (tNode + 0.5 * ap->nodeBurn < w->time) { ap_abort(ap, "NODE PASSED"); return 0; }
    ap->target = ap->legTarget = c->soi;
    ap->craftUid = c->uid;
    ap->lastSoi = c->soi;
    ap->tStage = -1e9;
    ap->tm = tNode;
    ap->dvWant = dv;
    ap->dvPlanned = n;
    ap_set_phase(ap, w, AP_NODE);
    return 1;
}

void ap_node(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    Vec2d rem = v2d_sub(ap->dvWant, ap->dvDone);
    double n = v2d_len(rem), tLeft = ap->tm - 0.5 * ap->nodeBurn - w->time, off;
    char tt[16];
    if (!ap->burning) {
        ap->dvDone = v2d(0.0, 0.0);   // count only the node burn itself
        rem = ap->dvWant;
        if (tLeft > AP_POINT_LEAD) {
            tr_fmt_time(tt, (int)sizeof tt, tLeft);
            snprintf(k->status, sizeof k->status, "WAITING FOR NODE %s", tt);
            k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
            if (k->warp > WORLD_PHYS_WARP_MAX) return;   // on rails: the nose cannot turn
            ap_steer(c, ap_heading_of(rem), 0.0, k);
            return;
        }
        snprintf(k->status, sizeof k->status, "TURNING FOR NODE");
        ap_steer(c, ap_heading_of(rem), 0.0, k);
        k->warp = ap_warp_for(dt, tLeft, 0);
        if (tLeft <= 0.0 && ap_off(c, rem) < 0.06) ap->burning = 1;
        else if (tLeft < -120.0) ap_abort(ap, "MISSED THE NODE");
        return;
    }
    snprintf(k->status, sizeof k->status, n < 1.0 ? "NODE BURN %.2f M/S" : "NODE BURN %.1f M/S", n);
    if (n < 0.02 || v2d_dot(rem, ap->dvWant) <= 0.0) {
        k->throttle = 0.0f;
        ap_set_phase(ap, w, AP_DONE);
        return;
    }
    if (w->time > ap->tm + ap->nodeBurn + 600.0) { ap_abort(ap, "NODE BURN TOO LONG"); return; }
    ap_steer(c, ap_heading_of(rem), 1.0, k);
    off = ap_off(c, rem);
    if (off < 0.05 || (n < 0.5 && off < 0.15)) k->throttle = (float)ap_throttle_for(c, n, w->time - ap->tLast);
}
