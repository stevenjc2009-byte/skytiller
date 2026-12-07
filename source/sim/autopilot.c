// autopilot.c - "FLY HERE AUTOMATICALLY" state machine: launch, plan, wait for the window,
// transfer burn; coast / corrections / capture live in autopilot_nav.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "resources.h"
#include "simint.h"
#include "staging.h"

static char s_name[16];

const char *ap_body_name(int body) {
    const char *n = g_bodies[body].name;
    int i;
    for (i = 0; n[i] && i < (int)sizeof s_name - 1; i++)
        s_name[i] = (char)(n[i] >= 'a' && n[i] <= 'z' ? n[i] - 32 : n[i]);
    s_name[i] = '\0';
    return s_name;
}

void ap_set_phase(Autopilot *ap, const World *w, ApPhase ph) {
    ap->phase = ph;
    ap->tPhase = w->time;
    ap->burning = 0;
}

void ap_abort(Autopilot *ap, const char *why) {
    strncpy(ap->why, why, sizeof ap->why - 1);
    ap->why[sizeof ap->why - 1] = '\0';
    ap->phase = AP_ABORT;
}

static int needs_launch(const World *w, const Craft *c) {
    Orbit o;
    if (c->grounded) return 1;
    if (c->soi == BODY_SUN) return 0;
    return !ap_orbit(w, c, &o) || o.rp < transfer_safe_radius(c->soi);
}

int ap_start(Autopilot *ap, const World *w, int target) {
    const Craft *c;
    const char *why;
    memset(ap, 0, sizeof *ap);
    ap->target = ap->legTarget = target;
    ap->tStart = ap->tLast = w->time;
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].kind != CRAFT_ROCKET) {
        ap_abort(ap, "NO ROCKET");
        return 0;
    }
    if (target <= BODY_SUN || target >= BODY_COUNT) {
        ap_abort(ap, "CAN'T TARGET THE SUN");
        return 0;
    }
    c = &w->crafts[w->active];
    if ((why = ap_turned_why(c, 0)) != NULL) { ap_abort(ap, why); return 0; }
    ap->craftUid = c->uid;
    ap->lastSoi = c->soi;
    ap->tStage = -1e9;
    if (needs_launch(w, c)) {
        ap->ascPhase = c->grounded ? 0 : 1;
        ap->dvPlanned += 1.35 * sqrt(g_bodies[c->soi].gm / transfer_rp_goal(c->soi));
        ap_set_phase(ap, w, AP_ASCENT);
    } else {
        ap_set_phase(ap, w, AP_PLAN);
    }
    return 1;
}

void ap_stop(Autopilot *ap) { ap->phase = AP_IDLE; }

int ap_running(const Autopilot *ap) {
    return ap->phase != AP_IDLE && ap->phase != AP_DONE && ap->phase != AP_ABORT;
}

// Launch: gravity turn counter-clockwise to an apoapsis at the parking height, coast,
// then circularise there.
static void ap_ascent(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    const Body *b = &g_bodies[c->soi];
    Vec2d r, v;
    Orbit o;
    double R, alt, up, H, f, pitch, apGoal = transfer_rp_goal(c->soi), safe = transfer_safe_radius(c->soi);
    double ra, dtSim = w->time - ap->tLast;
    int haveO;
    ap_rel(w, c, &r, &v);
    R = v2d_len(r);
    alt = R - b->radius;
    up = atan2(r.y, r.x) - 0.5 * SKY_PI;
    haveO = ap_orbit(w, c, &o);
    {   // apoapsis from energy and angular momentum (also right for v = 0 on the pad)
        double eps = 0.5 * v2d_dot(v, v) - b->gm / R, h = v2d_cross(r, v), e2;
        e2 = 1.0 + 2.0 * eps * h * h / (b->gm * b->gm);
        ra = eps >= 0.0 ? (double)INFINITY : -b->gm / (2.0 * eps) * (1.0 + sqrt(e2 > 0.0 ? e2 : 0.0));
    }
    if (ap->ascPhase == 0) {   // climb
        H = b->atmoHeight > 0.0 ? 1.2 * b->atmoHeight : fmax(4000.0, 0.02 * b->radius);
        f = (alt - (b->atmoHeight > 0.0 ? 500.0 : 100.0)) / H;
        pitch = f <= 0.0 ? 0.0 : 1.5 * pow(f, 0.55);
        if (pitch > 1.45) pitch = 1.45;
        k->throttle = 1.0f;
        ap_steer(c, up + pitch, 1.0, k);
        snprintf(k->status, sizeof k->status, "LAUNCH");
        if (ra >= apGoal) ap->ascPhase = 1;
    } else if (ap->ascPhase == 1) {   // coast to the apoapsis (top up what the air takes)
        double tApo = haveO && o.e < 1.0 ? orbit_next_apoapsis(&o, w->time) - w->time : 0.0;
        double vApo = haveO && o.e < 1.0 ? sqrt(o.gm * (2.0 / o.ra - 1.0 / o.a)) : 0.0;
        double tb = transfer_burn_time(c, sqrt(o.gm / apGoal) - vApo);
        int inAir = alt < b->atmoHeight || R < safe;
        if (!isfinite(tb)) tb = 120.0;
        ap_steer(c, ap_heading_of(v), 0.0, k);
        if (inAir && ra < apGoal - 1000.0) k->throttle = 1.0f;
        if (!haveO || o.e >= 1.0 || (R >= safe && tApo < 0.5 * tb + 15.0)) ap->ascPhase = 2;
        else k->warp = ap_warp_for(dt, tApo - 0.5 * tb - 30.0, !inAir);
        if (k->throttle > 0.0f) k->warp = 0;
        snprintf(k->status, sizeof k->status, "COASTING TO APOAPSIS");
    } else {   // circularise here
        Vec2d d = ap_circ_dv(w, c);
        double rem = v2d_len(d), off = ap_off(c, d);
        ap_steer(c, ap_heading_of(d), 1.0, k);
        snprintf(k->status, sizeof k->status, "CIRCULARISING");
        if (rem < 0.3 || (rem < 3.0 && off > 0.35)) {
            k->throttle = 0.0f;
            if (haveO && o.e < 1.0 && o.rp >= safe) {
                ap->planning = 0;
                ap_set_phase(ap, w, AP_PLAN);
            } else {
                ap_abort(ap, "COULD NOT REACH ORBIT");
            }
            return;
        }
        if (off < (rem > 5.0 ? 0.09 : 0.2)) k->throttle = (float)ap_throttle_for(c, rem, dtSim);
    }
}

static void ap_plan(Autopilot *ap, const World *w, ApControl *k) {
    TransferPlan *p = &ap->plan;
    snprintf(k->status, sizeof k->status, "PLANNING");
    if (!ap->planning) {
        if (!transfer_begin(&ap->job, w, w->active, ap->target, 0.0)) {
            ap_abort(ap, ap->job.plan.why);
            return;
        }
        ap->planning = 1;
    }
    if (!transfer_step(&ap->job, AP_PLAN_UNITS)) return;
    ap->planning = 0;
    *p = ap->job.plan;
    if (!p->ok) { ap_abort(ap, p->why); return; }
    ap->legTarget = p->legTarget;
    ap->legKind = (int)p->legKind;
    ap->multiLeg = p->multiLeg;
    ap->sGoal = p->legKind == LEG_LOCAL ? p->rpGoal : p->sGoal;
    ap->margin = p->rpGoal - transfer_safe_radius(p->legTarget);
    ap->nMcc = 0;
    if (p->legKind == LEG_LOCAL) {   // already around the target: just make the orbit low and round
        ap_set_phase(ap, w, AP_CAPTURE);
        return;
    }
    if (p->needsLaunch) { ap->ascPhase = 1; ap_set_phase(ap, w, AP_ASCENT); return; }
    if (p->shortDv) { ap_abort(ap, "NOT ENOUGH DELTA-V"); return; }
    {   // cut-off energy of the planned orbit just after the burn
        Orbit o1;
        Vec2d r, v;
        tr_after_burn(&ap->job.o0, p->tBurn, p->dvVec, &o1);
        orbit_state_at(&o1, p->tBurn, &r, &v);
        ap->eps1 = 0.5 * v2d_dot(v, v) - o1.gm / v2d_len(r);
    }
    ap->dvPlanned += p->dv + p->dvCapture;
    ap_set_phase(ap, w, AP_WAIT);
}

static void ap_wait(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k) {
    TransferPlan *p = &ap->plan;
    Vec2d r, v, u;
    double tLeft = p->tStart - w->time;
    char tt[16];
    ap_rel(w, c, &r, &v);
    u = v2d_scale(v2d_norm(v), (double)p->prograde);
    if (tLeft > AP_POINT_LEAD) {
        tr_fmt_time(tt, (int)sizeof tt, tLeft);
        snprintf(k->status, sizeof k->status, "WAITING FOR WINDOW %s", tt);
        k->warp = ap_warp_for(dt, tLeft - AP_POINT_LEAD, 1);
        if (k->warp > WORLD_PHYS_WARP_MAX) return;   // on rails: the nose cannot turn
        ap_steer(c, ap_heading_of(u), 0.0, k);
        return;
    }
    ap_steer(c, ap_heading_of(u), 0.0, k);
    snprintf(k->status, sizeof k->status, "TURNING FOR BURN");
    k->warp = ap_warp_for(dt, tLeft, 0);
    if (tLeft <= 0.0 && ap_off(c, u) < 0.06) {
        ap->burnDv = 0.0;
        ap_set_phase(ap, w, AP_BURN);
    } else if (tLeft < -120.0) {   // could not turn in time: plan again from here
        ap->planning = 0;
        ap->dvPlanned -= p->dv + p->dvCapture;
        ap_set_phase(ap, w, AP_PLAN);
    }
}

static void ap_burn(Autopilot *ap, const World *w, const Craft *c, ApControl *k) {
    TransferPlan *p = &ap->plan;
    Vec2d r, v, u;
    double eps = ap_energy(w, c), rem, dtSim = w->time - ap->tLast;
    ap_rel(w, c, &r, &v);
    u = v2d_scale(v2d_norm(v), (double)p->prograde);
    rem = (double)p->prograde * (ap->eps1 - eps) / v2d_len(v);
    snprintf(k->status, sizeof k->status, "TRANSFER BURN");
    ap_steer(c, ap_heading_of(u), 1.0, k);
    if (rem <= 0.0 || ap->burnDv > 1.3 * p->dv + 20.0) {
        k->throttle = 0.0f;
        ap->tCheck = w->time + 20.0;
        ap_set_phase(ap, w, AP_COAST);
        return;
    }
    k->throttle = ap_off(c, u) < 0.15 ? (float)ap_throttle_for(c, rem, dtSim) : 0.0f;
}

void ap_update(Autopilot *ap, const World *w, double dt, ApControl *k) {
    const Craft *c = NULL;
    double dtSim = w->time - ap->tLast;
    memset(k, 0, sizeof *k);
    k->heading = (double)NAN;
    k->sas = 1;
    k->sasMode = SAS_HOLD;
    if (ap->phase == AP_IDLE) return;
    if (ap_running(ap)) {
        if (w->active >= 0) c = &w->crafts[w->active];
        if (!c || !c->alive || c->uid != ap->craftUid || c->destroyedFlag) ap_abort(ap, "CRAFT LOST");
        else if (ap->phase == AP_LAND && (ap->la.sub == LD_REST || (ap->la.capsule && ap->la.sub >= LD_ENTRY))) {}   // down, or the air and the chutes do it
        else if (!res_can_steer(c)) ap_abort(ap, "CAN'T STEER");
        // flat batteries and no RCS: nothing turns the craft, so it could never point for a
        // burn (it sat in CAPTURE BURN at throttle 0 until it flew past the Moon)
        else if (!res_powered(c) && !(c->rcsOn && res_rcs_torque_cap(c, 1.0) > 0.0)) ap_abort(ap, "NO POWER TO TURN");
    }
    if (ap_running(ap)) {
        if (dtSim > 0.0 && dtSim < 0.2 && c->thrustNow > 0.0f && c->mass > 0.0f) {   // dv spent
            double a = (double)c->thrustNow / (double)c->mass * dtSim;
            ap->dvUsed += a;
            ap->burnDv += a;
            ap->dvDone = v2d_add(ap->dvDone, v2d_scale(ap_nose(c->rot), a));
        }
        if (c->soi != ap->lastSoi) {   // a new SOI: look at the arrival again soon
            ap->lastSoi = c->soi;
            ap->tCheck = w->time + 1.0;
        }
        switch (ap->phase) {
        case AP_ASCENT: ap_ascent(ap, w, c, dt, k); break;
        case AP_PLAN: ap_plan(ap, w, k); break;
        case AP_WAIT: ap_wait(ap, w, c, dt, k); break;
        case AP_BURN: ap_burn(ap, w, c, k); break;
        case AP_COAST: ap_coast(ap, w, c, dt, k); break;
        case AP_MCC_SOLVE: ap_mcc_solve(ap, w, c, k); break;
        case AP_MCC_BURN: ap_mcc_burn(ap, w, c, dt, k); break;
        case AP_CAPTURE: ap_capture(ap, w, c, dt, k); break;
        case AP_NODE: ap_node(ap, w, c, dt, k); break;
        case AP_DOCK: ap_dock(ap, w, c, dt, k); break;
        case AP_LAND: ap_land(ap, w, c, dt, k); break;
        default: break;
        }
    }
    if (ap_running(ap) && k->throttle > 0.0f) {   // staging: thrust wanted, nothing can burn
        k->warp = 0;
        if (!ap_engine_ready(c)) {
            if (!ap_stage_useful(c)) ap_abort(ap, "OUT OF FUEL");
            else if (w->time - ap->tStage > 0.5) {
                k->stage = 1;
                ap->tStage = w->time;
            }
        }
    }
    ap->tLast = w->time;
    if (ap->phase == AP_DONE) {
        k->done = 1;
        if (ap->dk.bUid) snprintf(k->status, sizeof k->status, "DOCKED");
        else if (ap->la.on) snprintf(k->status, sizeof k->status, "LANDED ON %s", ap_body_name(ap->target));
        else if (ap->nodeMode) snprintf(k->status, sizeof k->status, "NODE BURN DONE");
        else snprintf(k->status, sizeof k->status, "IN ORBIT AROUND %s", ap_body_name(ap->target));
    }
    if (ap->phase == AP_ABORT) {
        k->failed = 1;
        snprintf(k->status, sizeof k->status, "AUTOPILOT: %s", ap->why);
    }
    if (!ap_running(ap)) {
        k->throttle = 0.0f;
        k->rotInput = 0.0f;
        k->warp = 0;
        k->stage = 0;
        k->rcsX = k->rcsY = 0.0f;
        if (ap->dk.bUid) k->rcs = 2;   // a docking run ends with the RCS armed, not pushing
    }
}

void ap_apply(World *w, const ApControl *k) {
    Craft *c;
    int warp = k->warp;
    if (w->active < 0 || !w->crafts[w->active].alive) return;
    c = &w->crafts[w->active];
    c->throttle = k->throttle;
    c->rotInput = k->rotInput;
    c->handTurn = 0;
    c->sas = k->sas;
    c->sasMode = k->sasMode;
    if (k->rcs == 1 || k->rcs == 2) {   // docking: RCS armed, translate as asked
        c->rcsOn = 1;
        c->rcsX = k->rcs == 1 ? k->rcsX : 0.0f;
        c->rcsY = k->rcs == 1 ? k->rcsY : 0.0f;
    } else if (k->rcs == 3) {
        c->rcsOn = 0;
        c->rcsX = c->rcsY = 0.0f;
    }
    if (k->legs) {   // landing: legs out (the toggle puts every leg out while one is still in)
        int i;
        for (i = 0; i < c->nparts; i++)
            if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_LEGS && !(c->parts[i].state & PS_ACTIVE)) {
                staging_toggle_legs(w, w->active);
                break;
            }
    }
    if (k->chutes) staging_arm_chutes(w, w->active);
    if (k->stage) {
        if (w->warpIndex > WORLD_PHYS_WARP_MAX) w->warpIndex = 0;
        world_stage(w);
    }
    if (k->throttle > 0.0f && warp > WORLD_PHYS_WARP_MAX) warp = WORLD_PHYS_WARP_MAX;
    w->warpIndex = world_clamp_warp(w, warp);
}
