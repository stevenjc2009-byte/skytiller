// autopilot_nav.c - after the transfer burn: coast with warp, check the predicted arrival
// now and then, course corrections (MCC), and the capture burn at the target periapsis.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "bodies.h"

#define AP_MCC_H 0.002     // m/s: finite-difference step of the correction solve
#define AP_MCC_STEP 100.0  // m/s: largest Newton step

int ap_err(const Autopilot *ap, const Orbit *o, double t, double *f, double *tArr) {
    TrLeg L;
    TrPredict pr;
    int lt, kind;
    double goal = fabs(ap->sGoal);
    if (o->body == ap->legTarget) {   // inside: the periapsis itself
        *f = o->rp - goal;
        *tArr = orbit_next_periapsis(o, t);
        return 1;
    }
    kind = (int)transfer_route(o->body, ap->legTarget, &lt);
    if (lt != ap->legTarget || kind == LEG_NONE || kind == LEG_LOCAL) return 0;
    tr_leg_setup(&L, kind, o->body, ap->legTarget, o);
    tr_predict(&L, o, t, &pr);
    if (!pr.valid) return 0;
    *tArr = pr.tEnter > 0.0 ? pr.tEnter : pr.tPeri;
    *f = kind == LEG_PARENT ? pr.s - goal : pr.s - ap->sGoal;
    return 1;
}

// Capture start: periapsis time minus half the braking burn (now if past / too low).
static double ap_capture_start(const Craft *c, const Orbit *o, double now, double *tb) {
    double tPeri = orbit_next_periapsis(o, now), vp, dvc;
    vp = sqrt(o->gm * (2.0 / o->rp - 1.0 / o->a));
    dvc = fabs(vp - sqrt(o->gm / o->rp));
    *tb = transfer_burn_time(c, dvc);
    if (tPeri < 0.0 || o->rp < transfer_safe_radius(o->body)) return now;
    return tPeri - 0.5 * (isfinite(*tb) ? *tb : 0.0);
}

// Course corrections. Lead = seconds from the start of a solve to the middle of its burn; frac = how far
// to the arrival the next check sits. Swept on the Mars run (tests/test_audit_aucost.c, three departure
// phases, lead 30..180 s, frac 0.33..0.7): the lead costs frames and nothing else (the end orbit is the
// same to a few hundred metres, a burn waits for the nose anyway), and a later check needs fewer
// corrections for the same total delta-v (0.27 m/s). 60 s / 0.7 flies Mars in 17.4k frames and 5
// corrections where 90 s / 0.5 took 24.6k and 8. Not shown or saved anywhere.
#define AP_MCC_LEAD 60.0
#define AP_MCC_FRAC 0.7

void ap_coast(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    Orbit o;
    double now = w->time, f, tArr, tNext, tCap = (double)INFINITY, tb;
    int inside = c->soi == ap->legTarget;
    char tt[16];
    if (!ap_orbit(w, c, &o)) { ap_abort(ap, "NO ORBIT"); return; }
    if (now >= ap->tCheck) {
        double left;
        if (!ap_err(ap, &o, now, &f, &tArr)) { ap_abort(ap, "LOST THE TARGET"); return; }
        ap->tArr = tArr;
        left = tArr - now;
        if (fabs(f) > 0.5 * ap->margin && ap->nMcc < AP_MAX_MCC && left > 2.5 * AP_POINT_LEAD) {
            ap->mccP = ap->mccQ = ap->mccBestP = ap->mccBestQ = 0.0;
            ap->mccBestF = (double)INFINITY;
            ap->mccIter = ap->mccSub = 0;
            ap->tm = now + AP_MCC_LEAD;
            ap_set_phase(ap, w, AP_MCC_SOLVE);
            snprintf(k->status, sizeof k->status, "COURSE CORRECTION");
            return;
        }
        ap->tCheck = left > 4.0 * AP_POINT_LEAD ? now + AP_MCC_FRAC * left : (double)INFINITY;
    }
    if (inside) {
        tCap = ap_capture_start(c, &o, now, &tb);
        if (now >= tCap - AP_POINT_LEAD) { ap_set_phase(ap, w, AP_CAPTURE); return; }
    }
    tNext = (ap->tCheck < tCap - AP_POINT_LEAD ? ap->tCheck : tCap - AP_POINT_LEAD) - now;
    k->warp = ap_warp_for(dt, tNext, 1);
    tr_fmt_time(tt, (int)sizeof tt, (inside ? tCap : ap->tArr) - now);
    snprintf(k->status, sizeof k->status, "%s %s %s", inside ? "APPROACHING" : "COASTING TO",
             ap_body_name(ap->legTarget), tt);
}

static int mcc_eval(const Autopilot *ap, const Orbit *o, Vec2d pu, Vec2d qu, double p, double q,
                    double *f) {
    Orbit o1;
    double tA;
    Vec2d dv = v2d_add(v2d_scale(pu, p), v2d_scale(qu, q));
    if (!tr_after_burn(o, ap->tm, dv, &o1)) return 0;
    return ap_err(ap, &o1, ap->tm, f, &tA);
}

// Newton steps on the arrival error over (prograde, radial) delta-v at tm. One prediction a
// frame (frame cost): sub-step 0 = error at the guess, 1 = prograde slope, 2 = radial slope.
void ap_mcc_solve(Autopilot *ap, const World *w, const Craft *c, ApControl *k) {
    Orbit o;
    Vec2d r, v, pu, qu;
    double f0, fq, jp, jq, n2, sp, sq, sl;
    snprintf(k->status, sizeof k->status, "COURSE CORRECTION");
    ap_steer(c, c->rot, 0.0, k);
    if (!ap_orbit(w, c, &o)) { ap_abort(ap, "NO ORBIT"); return; }
    orbit_state_at(&o, ap->tm, &r, &v);
    pu = v2d_norm(v);
    qu = v2d_norm(r);
    if (ap->mccSub == 1) {
        if (!mcc_eval(ap, &o, pu, qu, ap->mccP + AP_MCC_H, ap->mccQ, &ap->mccFp)) {
            ap->mccIter = AP_MCC_ITERS;   // cannot linearise here: use the best so far
            ap->mccSub = 0;
        } else {
            ap->mccSub = 2;
        }
        return;
    }
    if (ap->mccSub == 2) {
        ap->mccSub = 0;
        if (!mcc_eval(ap, &o, pu, qu, ap->mccP, ap->mccQ + AP_MCC_H, &fq)) {
            ap->mccIter = AP_MCC_ITERS;
            return;
        }
        f0 = ap->mccF0;
        jp = (ap->mccFp - f0) / AP_MCC_H;
        jq = (fq - f0) / AP_MCC_H;
        n2 = jp * jp + jq * jq;
        if (n2 <= 0.0) { ap->mccIter = AP_MCC_ITERS; return; }
        sp = -f0 * jp / n2;   // smallest delta-v change that zeroes the linearised error
        sq = -f0 * jq / n2;
        sl = sqrt(sp * sp + sq * sq);
        if (sl > AP_MCC_STEP) { sp *= AP_MCC_STEP / sl; sq *= AP_MCC_STEP / sl; }
        ap->mccP += sp;
        ap->mccQ += sq;
        return;
    }
    if (!mcc_eval(ap, &o, pu, qu, ap->mccP, ap->mccQ, &f0)) {
        if (ap->mccIter == 0) { ap_abort(ap, "LOST THE TARGET"); return; }
        f0 = (double)INFINITY;
    }
    if (fabs(f0) < fabs(ap->mccBestF)) {
        ap->mccBestF = f0;
        ap->mccBestP = ap->mccP;
        ap->mccBestQ = ap->mccQ;
    }
    if (fabs(ap->mccBestF) < 0.1 * ap->margin || ++ap->mccIter > AP_MCC_ITERS) {
        ap->dvWant = v2d_add(v2d_scale(pu, ap->mccBestP), v2d_scale(qu, ap->mccBestQ));
        ap->dvDone = v2d(0.0, 0.0);
        if (v2d_len(ap->dvWant) < 0.02) {
            ap->tCheck = w->time + AP_MCC_FRAC * (ap->tArr - w->time);
            ap_set_phase(ap, w, AP_COAST);
        } else {
            ap->nMcc++;
            ap_set_phase(ap, w, AP_MCC_BURN);
        }
        return;
    }
    if (f0 != ap->mccBestF) {   // worse than the best: go half way back
        ap->mccP = 0.5 * (ap->mccP + ap->mccBestP);
        ap->mccQ = 0.5 * (ap->mccQ + ap->mccBestQ);
        return;
    }
    ap->mccF0 = f0;
    ap->mccSub = 1;
}

void ap_mcc_burn(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    Vec2d rem = v2d_sub(ap->dvWant, ap->dvDone);
    double n = v2d_len(rem), a = ap_accel(c), tb = a > 0.0 ? n / a : 1.0, off;
    // two decimals below 1 m/s: a 0.03 m/s trim showed "0.0" for its whole 90 s turn
    snprintf(k->status, sizeof k->status, n < 1.0 ? "COURSE CORRECTION %.2f M/S" : "COURSE CORRECTION %.1f M/S", n);
    if (n < 0.02 || v2d_dot(rem, ap->dvWant) <= 0.0 || w->time > ap->tm + 600.0) {
        ap->tCheck = w->time + 30.0;
        ap_set_phase(ap, w, AP_COAST);
        return;
    }
    ap_steer(c, ap_heading_of(rem), 1.0, k);
    if (w->time < ap->tm - 0.5 * tb) {
        k->warp = ap_warp_for(dt, ap->tm - 0.5 * tb - w->time, 0);
        return;
    }
    off = ap_off(c, rem);
    if (off < 0.05 || (n < 0.5 && off < 0.15)) k->throttle = (float)ap_throttle_for(c, n, dt);
}

// "Low" orbit: apoapsis no higher than the goal periapsis plus twice its margin above the
// safe height (a run that ends far out is not the low orbit asked for).
static int ap_low(const Orbit *o) {
    double goal = transfer_rp_goal(o->body), safe = transfer_safe_radius(o->body);
    return o->e < 1.0 && o->ra <= goal + 2.0 * (goal - safe);
}

void ap_capture(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    Orbit o;
    Vec2d r, v, d;
    double safe = transfer_safe_radius(c->soi), rem, off, tCap, tb, now = w->time;
    char tt[16];
    if (!ap_orbit(w, c, &o)) { ap_abort(ap, "NO ORBIT"); return; }
    if (c->soi != ap->legTarget) { ap->tCheck = now; ap_set_phase(ap, w, AP_COAST); return; }
    ap_rel(w, c, &r, &v);
    d = ap_circ_dv(w, c);
    rem = v2d_len(d);
    off = ap_off(c, d);
    if (!ap->burning) {
        if (o.e < 0.1 && o.rp >= safe && ap_low(&o)) goto leg_done;
        tCap = ap_capture_start(c, &o, now, &tb);
        if (!isfinite(tb)) { ap_abort(ap, "NOT ENOUGH DELTA-V"); return; }
        if (now < tCap) {
            tr_fmt_time(tt, (int)sizeof tt, tCap - now);
            snprintf(k->status, sizeof k->status, "BRAKING IN %s", tt);
            k->warp = ap_warp_for(dt, tCap - now - AP_POINT_LEAD, 1);
            if (k->warp <= WORLD_PHYS_WARP_MAX) {
                k->warp = ap_warp_for(dt, tCap - now, 0);
                ap_steer(c, ap_heading_of(v2d_scale(v, -1.0)), 0.0, k);
            }
            return;
        }
        ap->burning = 1;
    }
    snprintf(k->status, sizeof k->status, "CAPTURE BURN");
    ap_steer(c, ap_heading_of(d), 1.0, k);
    if (rem < 0.3 || (rem < 3.0 && off > 0.35)) {
        ap->burning = 0;
        if (o.e < 1.0 && o.rp >= safe && ap_low(&o)) goto leg_done;
        ap_abort(ap, o.e < 1.0 && o.rp >= safe ? "ORBIT TOO HIGH" : "CAPTURE FAILED");
        return;
    }
    if (off < (rem > 5.0 ? 0.09 : 0.2)) k->throttle = (float)ap_throttle_for(c, rem, dt);
    return;
leg_done:
    k->throttle = 0.0f;
    if (ap->target != ap->legTarget) {   // next leg (e.g. Mars -> Phobos)
        ap->planning = 0;
        ap_set_phase(ap, w, AP_PLAN);
    } else {
        ap_set_phase(ap, w, AP_DONE);
    }
}
