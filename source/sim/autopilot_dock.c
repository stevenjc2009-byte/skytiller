// autopilot_dock.c - "DOCK": start, and the far part of the run (plan, burn, coast, hand over
// to the close-in guidance in dockap_close.c). See dockap.h for the whole picture.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "dock.h"
#include "resources.h"

#define CLOSE_NEAR 3000.0     // m and
#define CLOSE_SPEED 15.0      // m/s: already this close and slow, skip the transfer
#define MCC_LEAD 120.0        // s between deciding a correction and its burn
#define MCC_MIN 0.3           // m/s: smaller corrections are skipped

void dockap_fmt_dist(char *out, int len, double m) {
    if (m >= 10000.0) snprintf(out, (size_t)len, "%.0f KM", m / 1000.0);
    else if (m >= 1000.0) snprintf(out, (size_t)len, "%.1f KM", m / 1000.0);
    else snprintf(out, (size_t)len, "%.0f M", m);
}

static const Craft *find_b(const World *w, int uid) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].uid == uid) return &w->crafts[i];
    return NULL;
}

int ap_start_dock(Autopilot *ap, const World *w, int target) {
    const Craft *c, *b;
    const char *why;
    DockAp *ds = &ap->dk;
    memset(ap, 0, sizeof *ap);
    ap->target = ap->legTarget = -1;
    ap->tStart = ap->tLast = w->time;
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].kind != CRAFT_ROCKET) {
        ap_abort(ap, "NO ROCKET");
        return 0;
    }
    if ((why = ap_turned_why(&w->crafts[w->active], 0)) != NULL) {
        ap_abort(ap, why);
        return 0;
    }
    if ((why = dockap_why_a(w, w->active)) != NULL || (why = dockap_why_b(w, w->active, target)) != NULL) {
        ap_abort(ap, why);
        return 0;
    }
    c = &w->crafts[w->active];
    b = &w->crafts[target];
    ds->bUid = b->uid;
    dockap_pick_ports(c, b, &ds->pa, &ds->pb);
    ap->craftUid = c->uid;
    ap->lastSoi = c->soi;
    ap->target = ap->legTarget = c->soi;
    ap->tStage = -1e9;
    ds->pairs0 = dock_pairs(c);
    ds->mass0 = ds->massLast = (double)c->mass;
    ds->tStart = w->time;
    // standoff in front of B's port: clear of both hulls, and near enough that a slowly
    // tumbling B's port does not sweep round faster than the RCS can follow
    ds->xh = 400.0;
    if (fabs(b->angv) > 1e-4) ds->xh = fmax(100.0, fmin(400.0, 0.5 / fabs(b->angv)));
    ds->xh = fmax(ds->xh, 1.8 * (double)(b->halfExtent + c->halfExtent) + 30.0);
    ds->sub = (v2d_len(v2d_sub(c->pos, b->pos)) < CLOSE_NEAR && v2d_len(v2d_sub(c->vel, b->vel)) < CLOSE_SPEED)
                  ? DK_CLOSE : DK_PLAN;
    ap_set_phase(ap, w, AP_DOCK);
    return 1;
}

static void begin_burn(Autopilot *ap, const Craft *c, Vec2d dv, double tCentre) {
    DockAp *ds = &ap->dk;
    double tb = transfer_burn_time(c, v2d_len(dv));
    ds->dvVec = dv;
    ds->burnStart = tCentre - 0.5 * (isfinite(tb) ? tb : 0.0);
    ds->sub = DK_BURN;
    ap->burning = 0;
    ap->dvDone = v2d(0.0, 0.0);
}

static void plan(Autopilot *ap, const World *w, const Craft *c, const Craft *b, ApControl *k) {
    DockAp *ds = &ap->dk;
    snprintf(k->status, sizeof k->status, "PLANNING RENDEZVOUS");
    if (!dockap_plan_step(ap, w, c, b)) return;
    if (ds->bestCost >= 1e29) {
        ap_abort(ap, "NO SAFE TRANSFER");
        return;
    }
    ds->tArr = w->time + ds->bestW + ds->bestT;
    ds->nMcc = 0;
    ap->dvPlanned = ds->bestCost;
    ds->vArr = ds->bestArr;
    begin_burn(ap, c, ds->bestDv, w->time + ds->bestW);
}

static void burn(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    DockAp *ds = &ap->dk;
    Vec2d rem;
    double n, tLeft, off;
    char tt[16];
    if (!ap->burning) {
        ap->dvDone = v2d(0.0, 0.0);
        tLeft = ds->burnStart - w->time;
        if (tLeft > AP_POINT_LEAD) {
            tr_fmt_time(tt, (int)sizeof tt, tLeft);
            snprintf(k->status, sizeof k->status, "WAITING FOR BURN %s", tt);
            k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
            if (k->warp > WORLD_PHYS_WARP_MAX) return;   // on rails: the nose cannot turn
            ap_steer(c, ap_heading_of(ds->dvVec), 0.0, k);
            return;
        }
        snprintf(k->status, sizeof k->status, "TURNING FOR BURN");
        ap_steer(c, ap_heading_of(ds->dvVec), 0.0, k);
        k->warp = ap_warp_for(dt, tLeft, 0);
        off = ap_off(c, ds->dvVec);
        if (tLeft <= 0.0 && off < 0.06) ap->burning = 1;
        else if (tLeft < -120.0) { ds->gi = 0; ds->sub = DK_PLAN; }   // could not turn in time: plan again
        return;
    }
    rem = v2d_sub(ds->dvVec, ap->dvDone);
    n = v2d_len(rem);
    snprintf(k->status, sizeof k->status, "MATCHING ORBIT");
    if (n < 0.05 || v2d_dot(rem, ds->dvVec) <= 0.0) {
        k->throttle = 0.0f;
        ap->burning = 0;
        ds->sub = DK_COAST;
        ds->tMcc = w->time + (ds->tArr - w->time) * (ds->nMcc == 0 ? 0.45 : 0.5);
        return;
    }
    if (w->time > ds->burnStart + 3600.0) { ap_abort(ap, "BURN TOO LONG"); return; }
    ap_steer(c, ap_heading_of(rem), 1.0, k);
    off = ap_off(c, rem);
    if (off < 0.05 || (n < 0.5 && off < 0.15)) k->throttle = (float)ap_throttle_for(c, n, w->time - ap->tLast);
}

static void coast(Autopilot *ap, const World *w, const Craft *c, const Craft *b, double dt, ApControl *k) {
    DockAp *ds = &ap->dk;
    Vec2f tb, nb;
    Vec2d S, vr;
    double dS, dB, vrel, trig, aEng = ap_accel(c), tTrig;
    char dd[16];
    if (!dock_face(b, ds->pb, &tb, &nb)) { ap_abort(ap, "NO PORT THAT FITS"); return; }
    S = v2d_add(craft_local_to_world(b, tb), v2d_scale(v2d_rot(v2d((double)nb.x, (double)nb.y), b->rot), ds->xh));
    vr = v2d_sub(c->vel, b->vel);
    dS = v2d_len(v2d_sub(S, c->pos));
    dB = v2d_len(v2d_sub(c->pos, b->pos));
    vrel = v2d_len(vr);
    trig = ds->vArr * ds->vArr / (1.2 * (aEng > 0.5 ? aEng : 0.5)) + 800.0;
    dockap_fmt_dist(dd, (int)sizeof dd, dB);
    snprintf(k->status, sizeof k->status, "MATCHING ORBIT %s", dd);
    if (dS <= trig || ds->tArr - w->time < 30.0 || dB < CLOSE_NEAR) {
            ds->sub = DK_CLOSE;
        return;
    }
    if (ds->nMcc < 2 && w->time >= ds->tMcc) {
        Vec2d d1, d2;
        double Trem = ds->tArr - (w->time + MCC_LEAD);
        ds->nMcc++;
        ds->tMcc = w->time + (ds->tArr - w->time) * 0.5;
        if (Trem > 300.0 && dockap_solve_leg(ap, w, c, b, MCC_LEAD, Trem, &d1, &d2) && v2d_len(d1) > MCC_MIN) {
            ds->vArr = v2d_len(d2);
            begin_burn(ap, c, d1, w->time + MCC_LEAD);
            return;
        }
    }
    tTrig = vrel > 0.1 ? (dS - trig) / vrel : 1e9;
    if (ds->nMcc < 2) tTrig = fmin(tTrig, ds->tMcc - w->time);
    k->warp = ap_warp_for(dt, tTrig, 1);
}

void ap_dock(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    DockAp *ds = &ap->dk;
    const Craft *b = find_b(w, ds->bUid);
    if (!b) {   // B is gone: it joined A (docked), or it was lost
        if (dock_pairs(c) > ds->pairs0) ap_set_phase(ap, w, AP_DONE);
        else ap_abort(ap, "TARGET LOST");
        return;
    }
    ds->massLast = (double)c->mass;
    if (b->soi != c->soi) { ap_abort(ap, "DIFFERENT PLANET"); return; }
    if (w->time - ds->tStart > DOCK_MAX_RUN) { ap_abort(ap, "TAKING TOO LONG"); return; }
    k->rcs = res_powered(c) ? 3 : 2;   // far out the engine pushes: RCS off keeps the burn counting true
    switch ((DockSub)ds->sub) {
    case DK_PLAN: plan(ap, w, c, b, k); break;
    case DK_BURN: burn(ap, w, c, dt, k); break;
    case DK_COAST: coast(ap, w, c, b, dt, k); break;
    case DK_CLOSE: ap_dock_close(ap, w, c, b, dt, k); break;
    }
}
