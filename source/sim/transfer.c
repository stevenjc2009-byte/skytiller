// transfer.c - "NAVIGATE TO" planner: routing, window search and refinement as an
// incremental job (one unit = one delta-v solve, plus one prediction where needed).
#include <math.h>
#include <string.h>
#include "transfer_int.h"
#include "bodies.h"

enum { J_PHASE, J_SCAN, J_GOLD, J_PHASE_PRED, J_FINE0, J_BRACKET, J_BISECT, J_CONFIRM, J_DONE };

#define J_NSCAN 25
#define J_NGOLD 14
#define J_MAX_PHASE 12
#define J_MAX_BRACKET 40
#define J_MAX_BISECT 64

static const double kG = 0.61803398874989485;

static int is_descendant(int b, int anc) {
    while (b >= 0) {
        if (b == anc) return 1;
        b = g_bodies[b].parent;
    }
    return 0;
}

// Child of `anc` on the path down to `b` (b must be a strict descendant).
static int child_toward(int b, int anc) {
    while (g_bodies[b].parent != anc) b = g_bodies[b].parent;
    return b;
}

LegKind transfer_route(int from, int target, int *legTarget) {
    int par = g_bodies[from].parent;
    *legTarget = target;
    if (target == from) return LEG_LOCAL;
    if (is_descendant(target, from)) { *legTarget = child_toward(target, from); return LEG_CHILD; }
    if (par < 0) return LEG_NONE;
    if (target == par) return LEG_PARENT;
    if (is_descendant(target, par)) { *legTarget = child_toward(target, par); return LEG_SIBLING; }
    *legTarget = par;
    return LEG_PARENT;
}

static int fail(TransferJob *j, const char *why) {
    strncpy(j->plan.why, why, sizeof j->plan.why - 1);
    j->plan.why[sizeof j->plan.why - 1] = '\0';
    j->plan.ok = 0;
    j->done = 1;
    j->stage = J_DONE;
    return 0;
}

int transfer_begin(TransferJob *j, const World *w, int ci, int target, double tHint) {
    const Craft *c;
    Vec2d r, v;
    Orbit oc;
    int src, legT, sub;
    double lead, nT;
    memset(j, 0, sizeof *j);
    j->plan.target = target;
    j->plan.tNow = j->tNow = w->time;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].kind != CRAFT_ROCKET)
        return fail(j, "NO ROCKET");
    if (target <= BODY_SUN || target >= BODY_COUNT) return fail(j, "CAN'T TARGET THE SUN");
    c = &w->crafts[ci];
    src = c->soi;
    j->plan.legKind = transfer_route(src, target, &legT);
    j->plan.legTarget = legT;
    j->plan.multiLeg = legT != target;
    transfer_stages(c, &j->st);
    {
        int i;
        for (i = 0; i < j->st.n; i++) j->plan.dvHave += j->st.dv[i];
    }
    r = v2d_sub(c->pos, body_pos(src, w->time));
    v = v2d_sub(c->vel, body_vel(src, w->time));
    if (orbit_from_state(&oc, src, g_bodies[src].gm, r, v, w->time) != 0) return fail(j, "NO ORBIT");
    sub = c->grounded || (src != BODY_SUN && oc.rp < transfer_safe_radius(src));
    j->o0 = oc;
    if (sub) {   // plan from a circular counter-clockwise parking orbit at the goal height
        double R = transfer_rp_goal(src), ang = atan2(r.y, r.x), vc = sqrt(g_bodies[src].gm / R);
        Vec2d e = v2d(cos(ang), sin(ang));
        orbit_from_state(&j->o0, src, g_bodies[src].gm, v2d_scale(e, R), v2d_scale(v2d_perp(e), vc),
                         w->time);
        j->plan.needsLaunch = 1;
        j->plan.dvAscent = vc * (g_bodies[src].atmoHeight > 0.0 ? 1.35 : 1.12);
    } else if (oc.e >= 1.0) {
        return fail(j, "NOT IN A CLOSED ORBIT");
    }
    if (j->plan.legKind == LEG_NONE) return fail(j, "NO ROUTE");
    if (j->plan.legKind == LEG_LOCAL) {
        j->plan.ok = 1;
        j->plan.rpGoal = transfer_rp_goal(target);
        j->plan.dvTotal = j->plan.dvAscent;
        strcpy(j->plan.why, "ALREADY THERE");
        j->done = 1;
        j->stage = J_DONE;
        return 1;
    }
    tr_leg_setup(&j->leg, (int)j->plan.legKind, src, legT, &j->o0);
    j->Pc = j->o0.period;
    lead = 60.0 + 0.5 * transfer_stages_time(&j->st, j->leg.dvMax / 2.5);
    if (!isfinite(lead)) lead = 120.0;
    if (j->plan.needsLaunch) lead += 900.0;
    j->tmin = w->time + lead;
    j->tol = 0.02 * (j->leg.rpGoal - transfer_safe_radius(legT));
    if (j->leg.kind == LEG_CHILD) {
        double nc = (double)j->o0.dir * SKY_TAU / j->Pc;
        nT = SKY_TAU / body_period(legT);
        j->nRate = nT - nc;
        j->stage = J_PHASE;
        j->tw = tHint > 0.0 ? tHint : j->tmin + 0.25 * j->Pc;
        j->h0 = 0.1 * g_bodies[legT].soi / (j->leg.rT * fabs(nc));
    } else if (j->leg.kind == LEG_SIBLING) {
        nT = SKY_TAU / body_period(legT);
        j->nRate = nT - SKY_TAU / body_period(src);
        j->stage = J_SCAN;
        j->tw = tHint > 0.0 ? tHint : j->tmin + 0.5 * j->Pc;
        j->h0 = j->Pc * 1e-5;
    } else {
        j->stage = J_SCAN;
        j->tw = j->tmin + 0.5 * j->Pc;
    }
    if (j->nRate != 0.0) j->syn = SKY_TAU / fabs(j->nRate);
    while (j->tw < j->tmin && j->syn > 0.0) j->tw += j->syn;
    j->g = j->leg.rpGoal;
    return 1;
}

// One evaluation at tb: delta-v solve, then prediction. Returns the dv or -1.
static double eval(TransferJob *j, double tb, Orbit *o1, TrPredict *pr) {
    double dv;
    j->units++;
    if (tb < j->tmin) { pr->valid = 0; return -1.0; }
    dv = tr_solve_dv(&j->leg, &j->o0, tb, o1);
    if (dv < 0.0) { pr->valid = 0; return -1.0; }
    tr_predict(&j->leg, o1, tb, pr);
    return pr->valid ? dv : -1.0;
}

static double solve_only(TransferJob *j, double tb) {
    Orbit o1;
    double dv;
    j->units++;
    if (tb < j->tmin) return INFINITY;
    dv = tr_solve_dv(&j->leg, &j->o0, tb, &o1);
    return dv < 0.0 ? (double)INFINITY : dv;
}

// One evaluation of the refined variable: burn time, or (useDv) extra dv at bestT.
static double eval_var(TransferJob *j, double var, Orbit *o1, TrPredict *pr) {
    double dv;
    Vec2d u;
    if (!j->useDv) return eval(j, var, o1, pr);
    j->units++;
    dv = j->dv0 + var;
    u = tr_burn_dir(&j->o0, j->bestT, j->leg.dirSign, NULL);
    if (dv < 0.0 || !tr_after_burn(&j->o0, j->bestT, v2d_scale(u, dv), o1)) {
        pr->valid = 0;
        return -1.0;
    }
    tr_predict(&j->leg, o1, j->bestT, pr);
    return pr->valid ? dv : -1.0;
}

static void next_phase(TransferJob *j, double dtheta) {
    j->tw -= dtheta / j->nRate;
    while (j->tw < j->tmin) j->tw += j->syn;
    j->iter++;
}

static void finish(TransferJob *j) {
    TransferPlan *p = &j->plan;
    Orbit o1, o2;
    TrPredict pr;
    double dv = eval_var(j, j->bestV, &o1, &pr), te, tEnd, tE;
    int child = -1;
    Vec2d u;
    if (dv < 0.0) { fail(j, "NO TRANSFER FOUND"); return; }
    if (!j->useDv) j->bestT = j->bestV;
    if (j->leg.kind != LEG_PARENT && !pr.inside) { fail(j, "NO ENCOUNTER FOUND"); return; }
    u = tr_burn_dir(&j->o0, j->bestT, j->leg.dirSign, &p->burnHeading);
    p->ok = 1;
    p->tBurn = j->bestT;
    p->dv = dv;
    p->prograde = j->leg.dirSign;
    p->dvVec = v2d_scale(u, dv);
    p->burnTime = transfer_stages_time(&j->st, dv);
    p->tStart = p->tBurn - 0.5 * (isfinite(p->burnTime) ? p->burnTime : 0.0);
    p->tArrive = pr.tEnter;
    p->tPeri = pr.tPeri;
    p->rpArrive = pr.rp;
    p->sGoal = j->g;
    p->rpGoal = j->leg.rpGoal;
    if (j->leg.kind == LEG_PARENT) {
        p->altArrive = pr.rp - g_bodies[j->leg.par].radius;
        p->dvCapture = tr_capture_dv(j->leg.par, pr.rp, pr.vEnter, g_bodies[j->leg.src].orbitRadius);
        p->encounter = !orbit_find_encounter(&o1, j->bestT, pr.tEnter, &child, &tE);
    } else {
        p->altArrive = pr.rp - g_bodies[j->leg.tgt].radius;
        p->dvCapture = tr_capture_dv(j->leg.tgt, pr.rp, pr.vEnter, g_bodies[j->leg.tgt].soi);
        if (j->leg.kind == LEG_CHILD) {
            tEnd = pr.tEnter + 0.2 * (pr.tEnter - j->bestT);
            p->encounter = orbit_find_encounter(&o1, j->bestT, tEnd, &child, &tE) && child == j->leg.tgt;
        } else if (tr_exit(&o1, j->bestT, &o2, &te)) {
            if (orbit_find_encounter(&o1, j->bestT, te, &child, &tE)) {
                p->encounter = 0;   // another moon is in the way on the way out
                strcpy(p->why, "MOON IN THE WAY");
            } else {
                tEnd = pr.tEnter + 0.2 * (pr.tEnter - te);
                p->encounter = orbit_find_encounter(&o2, te + 1.0, tEnd, &child, &tE) && child == j->leg.tgt;
            }
        }
    }
    p->dvTotal = p->dvAscent + p->dv + p->dvCapture;
    if (p->dvHave < p->dvTotal) {
        p->shortDv = 1;
        strcpy(p->why, "NOT ENOUGH DELTA-V");
    }
    j->done = 1;
    j->stage = J_DONE;
}

static int sgn(double x) { return x < 0.0 ? -1 : 1; }

// SIBLING: how close the arrival must be before the fine aim takes over: twice the target's
// sphere of influence, but never under the distance the target moves in two parking orbits.
// The phase steps pick the burn from a scan of one parking orbit, so they swing about that
// much either way; a small asteroid's sphere is smaller (Eros: 17 km). The fine aim can do it.
static double phase_tol(const TransferJob *j) {
    double soi2 = 2.0 * g_bodies[j->leg.tgt].soi, floor_ = 2.0 * SKY_TAU * j->leg.rT / body_period(j->leg.tgt) * j->Pc;
    return soi2 > floor_ ? soi2 : floor_;
}

static void step_one(TransferJob *j) {
    Orbit o1;
    TrPredict pr;
    double dv, f;
    switch (j->stage) {
    case J_PHASE:   // CHILD: burn time from the arrival phase error
        dv = eval(j, j->tw, &o1, &pr);
        if (dv < 0.0 || j->iter > J_MAX_PHASE) { fail(j, "NO TRANSFER FOUND"); return; }
        if (fabs(pr.dtheta) * j->leg.rT < 0.5 * g_bodies[j->leg.tgt].soi) {
            if (!j->earlier && j->tw - j->syn >= j->tmin) {   // an earlier window exists
                j->earlier = 1;
                j->tw -= j->syn * floor((j->tw - j->tmin) / j->syn);
                return;
            }
            j->bestT = j->tw;
            j->stage = J_FINE0;
            return;
        }
        next_phase(j, pr.dtheta);
        return;
    case J_SCAN: {  // delta-v over one parking orbit around tw
        double t0 = j->leg.kind == LEG_PARENT ? j->tmin : j->tw - 0.5 * j->Pc;
        if (t0 < j->tmin) t0 = j->tmin;
        j->scanT[j->i] = t0 + j->Pc * (double)j->i / (double)(J_NSCAN - 1);
        j->scanDv[j->i] = solve_only(j, j->scanT[j->i]);
        if (++j->i < J_NSCAN) return;
        {
            int k = 0, i;
            for (i = 1; i < J_NSCAN; i++)
                if (j->scanDv[i] < j->scanDv[k]) k = i;
            if (!isfinite(j->scanDv[k])) { fail(j, "NO TRANSFER FOUND"); return; }
            j->ga = j->scanT[k > 0 ? k - 1 : 0];
            j->gb = j->scanT[k < J_NSCAN - 1 ? k + 1 : J_NSCAN - 1];
            j->gc = j->gb - kG * (j->gb - j->ga);
            j->gd = j->ga + kG * (j->gb - j->ga);
            j->fc = solve_only(j, j->gc);
            j->fd = solve_only(j, j->gd);
            j->n = 0;
            j->stage = J_GOLD;
        }
        return;
    }
    case J_GOLD:
        if (j->fc < j->fd) {
            j->gb = j->gd; j->gd = j->gc; j->fd = j->fc;
            j->gc = j->gb - kG * (j->gb - j->ga);
            j->fc = solve_only(j, j->gc);
        } else {
            j->ga = j->gc; j->gc = j->gd; j->fc = j->fd;
            j->gd = j->ga + kG * (j->gb - j->ga);
            j->fd = solve_only(j, j->gd);
        }
        if (++j->n < J_NGOLD) return;
        j->bestV = j->bestT = j->fc < j->fd ? j->gc : j->gd;
        j->stage = j->leg.kind == LEG_PARENT ? J_CONFIRM : J_PHASE_PRED;
        return;
    case J_PHASE_PRED:  // SIBLING: arrival phase error at the cheapest ejection
        dv = eval(j, j->bestT, &o1, &pr);
        if (dv < 0.0 || j->iter > J_MAX_PHASE) { fail(j, "NO TRANSFER FOUND"); return; }
        j->i = 0;
        if (fabs(pr.dtheta) * j->leg.rT < phase_tol(j)) {
            if (!j->earlier && j->tw - j->syn >= j->tmin) {
                j->earlier = 1;
                j->tw -= j->syn * floor((j->tw - j->tmin) / j->syn);
                j->stage = J_SCAN;
                return;
            }
            j->stage = J_FINE0;
            return;
        }
        next_phase(j, pr.dtheta);
        j->stage = J_SCAN;
        return;
    case J_FINE0:   // aim the signed periapsis: pick the nearer side
        dv = eval(j, j->bestT, &o1, &pr);
        if (dv < 0.0) { fail(j, "NO TRANSFER FOUND"); return; }
        j->g = (double)sgn(pr.s) * j->leg.rpGoal;
        j->f0 = j->fPrev = pr.s - j->g;
        j->dirS = 1;
        if (j->leg.kind == LEG_CHILD) {
            // the Hohmann arrival is tangent to the target orbit: moving the burn time only
            // slides the craft along its approach line. Extra dv moves the apoapsis across
            // the target's path, so the miss distance is refined by dv at this burn time.
            double a = o1.a, gm = g_bodies[j->leg.src].gm, vb;
            Vec2d r, v;
            orbit_state_at(&j->o0, j->bestT, &r, &v);
            vb = v2d_len(v) + dv;
            j->useDv = 1;
            j->dv0 = dv;
            j->tPrev = j->bestV = 0.0;
            j->h = a > 0.0 ? 0.05 * g_bodies[j->leg.tgt].soi * gm / (4.0 * a * a * vb) : 0.1;
            j->h0 = j->h;
        } else {
            j->tPrev = j->bestV = j->bestT;
            j->h = j->h0;
        }
        j->n = 0;
        j->stage = J_BRACKET;
        return;
    case J_BRACKET: {
        double t = j->tPrev + (double)j->dirS * j->h;
        dv = eval_var(j, t, &o1, &pr);
        if (++j->n > J_MAX_BRACKET) { fail(j, "NO TRANSFER FOUND"); return; }
        f = dv < 0.0 ? (double)NAN : pr.s - j->g;
        if (!isnan(f) && sgn(f) != sgn(j->fPrev)) {
            j->lo = j->tPrev; j->flo = j->fPrev; j->hi = t;
            j->n = 0;
            j->stage = J_BISECT;
        } else if (!isnan(f) && fabs(f) < fabs(j->fPrev)) {
            j->tPrev = t; j->fPrev = f; j->h *= 2.0;
        } else if (j->dirS > 0) {   // getting worse: search the other way
            j->dirS = -1; j->tPrev = j->bestV; j->fPrev = j->f0; j->h = j->h0;
        } else if (j->leg.kind == LEG_SIBLING && !j->useDv) {
            // A giant planet pulls a tangent arrival straight in whenever it leaves: the burn
            // time cannot move the miss distance, a little more or less delta-v does.
            j->useDv = 1;
            j->dv0 = solve_only(j, j->bestT);
            j->tPrev = j->bestV = 0.0;
            j->fPrev = j->f0;
            j->h = j->h0 = 1e-5 * j->dv0;
            j->dirS = 1;
            j->n = 0;
        } else {
            fail(j, "NO TRANSFER FOUND");
        }
        return;
    }
    case J_BISECT: {
        double mid = 0.5 * (j->lo + j->hi);
        dv = eval_var(j, mid, &o1, &pr);
        if (dv < 0.0) { fail(j, "NO TRANSFER FOUND"); return; }
        f = pr.s - j->g;
        if (sgn(f) == sgn(j->flo)) { j->lo = mid; j->flo = f; } else j->hi = mid;
        j->bestV = mid;
        if (fabs(f) < j->tol || j->hi - j->lo < 1e-7 || ++j->n > J_MAX_BISECT) j->stage = J_CONFIRM;
        return;
    }
    case J_CONFIRM:
        finish(j);
        return;
    default:
        j->done = 1;
        return;
    }
}

int transfer_step(TransferJob *j, int units) {
    int start = j->units;
    while (!j->done && j->units - start < units) {
        int before = j->units;
        step_one(j);
        if (j->units == before && !j->done) j->units++;   // count a no-eval step too
    }
    return j->done;
}

int transfer_plan(const World *w, int ci, int target, TransferPlan *plan) {
    static TransferJob j;
    transfer_begin(&j, w, ci, target, 0.0);
    while (!transfer_step(&j, 1000)) {}
    *plan = j.plan;
    return plan->ok;
}
