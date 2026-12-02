// transfer.h - "NAVIGATE TO" transfer planner for the 2D patched-conic world. Host-compilable.
//
// Given the active craft and a target body, finds the next burn that leads there:
//   target is a child of the current SOI body  (Earth -> Moon)       LEG_CHILD
//   target is a sibling / a sibling's moon     (Earth -> Mars/Phobos) LEG_SIBLING (to the sibling)
//   target is the parent / elsewhere up        (Moon -> Earth)        LEG_PARENT
//   target is the current SOI body             (already there)        LEG_LOCAL
// A multi-leg trip (Earth -> Phobos, Moon -> Mars) is planned one leg at a time: the plan
// holds the FIRST leg (legTarget) and sets multiLeg; plan again after that capture.
//
// Method: a prograde impulse at tBurn is solved so the craft's orbit just reaches the
// target's orbit (sibling: after leaving the SOI; parent: periapsis at rpGoal of the parent).
// The burn time is iterated on the arrival phase, then refined by bisection on the signed
// periapsis at the target, all with the game's own orbit_* maths (the same Kepler code
// rails warp uses), and checked with orbit_find_encounter. No time warp or sim state is
// touched: planning only reads the World.
//
// Cost: the work is split into units of about one orbit solve + one prediction each
// (host: see test output, ~0.05-0.2 ms per unit). Call transfer_step() with a small unit
// budget every frame on the 3DS (transfer_plan() runs it all at once).
#ifndef SKY_TRANSFER_H
#define SKY_TRANSFER_H

#include "world.h"

typedef enum { LEG_NONE = 0, LEG_LOCAL, LEG_CHILD, LEG_SIBLING, LEG_PARENT } LegKind;

typedef struct {
    int ok;              // 1 = a transfer was found (fields below valid); 0 = see why
    int shortDv;         // 1 = found, but the craft has less delta-v than dvTotal
    char why[40];        // reason / note, upper case ("NO TRANSFER FOUND", "NOT ENOUGH DELTA-V")
    int target;          // final target body
    int legTarget;       // body this leg goes to (== target unless multiLeg)
    int multiLeg;        // 1 = more legs after this one
    LegKind legKind;
    int needsLaunch;     // 1 = craft is landed / sub-orbital: plan is from a virtual parking orbit
    double tNow;         // world time the plan was made
    double tBurn;        // centre of the transfer burn (world time, s)
    double tStart;       // burn ignition = tBurn - burnTime/2
    double dv;           // transfer burn delta-v (m/s)
    int prograde;        // +1 burn along the velocity, -1 against it
    Vec2d dvVec;         // world-frame (= SOI-relative) delta-v vector of the burn
    double burnHeading;  // craft rotation for the burn (rad, 0 = nose +y, CCW +)
    double burnTime;     // s at full throttle with the current engines (staging-aware)
    double tArrive;      // time of entry into legTarget's SOI (LEG_PARENT: SOI exit)
    double tPeri;        // time of periapsis at legTarget
    double rpArrive;     // predicted periapsis radius at legTarget (m from its centre)
    double altArrive;    // rpArrive - legTarget radius (m)
    double sGoal;        // signed periapsis aimed for (+ = counter-clockwise around legTarget)
    double dvCapture;    // estimated capture burn to a low circular orbit (m/s)
    double dvAscent;     // estimated launch-to-orbit delta-v (needsLaunch only, else 0)
    double dvTotal;      // ascent + transfer + capture
    double dvHave;       // delta-v left on the craft (vacuum, all stages)
    double rpGoal;       // periapsis radius aimed for at legTarget (m)
    int encounter;       // 1 = orbit_find_encounter confirms the legTarget encounter
} TransferPlan;

// One leg's geometry (filled by the planner; read by the autopilot).
typedef struct {
    int kind;            // LegKind
    int src, tgt, par;   // start SOI body, leg target, parent of src (SIBLING / PARENT)
    int outward;         // 1 = the target orbit is outside the start orbit
    int dirSign;         // +1 prograde burn, -1 retrograde
    double rT;           // CHILD / SIBLING: target orbit radius around its parent
    double rpGoal;       // periapsis radius aimed for (around tgt; PARENT: around par)
    double dvMax;        // delta-v solve bound (m/s)
} TransferLeg;

// Stage table of a craft (vacuum): delta-v, exhaust speed, mass flow, start mass per stage.
#define TRANSFER_MAX_STAGES 16
typedef struct {
    int n;
    double dv[TRANSFER_MAX_STAGES], ve[TRANSFER_MAX_STAGES];
    double mdot[TRANSFER_MAX_STAGES], m0[TRANSFER_MAX_STAGES];
} TransferStages;

// Incremental planner job (treat as opaque).
typedef struct {
    int stage, iter, i, n, dirS, earlier, done, units;
    TransferLeg leg;
    TransferStages st;
    Orbit o0;            // orbit the burn is applied on (SOI-relative)
    double tNow, tmin, Pc, nRate, syn, tw, h0, h, tol;
    double scanT[25], scanDv[25];
    double ga, gb, gc, gd, fc, fd;
    double bestT, g, lo, hi, flo, tPrev, fPrev, f0;
    int useDv;           // CHILD: refine by extra delta-v at bestT (else by burn time)
    double dv0, bestV;   // minimum dv at bestT; refined variable (time or extra dv)
    TransferPlan plan;
} TransferJob;

// Body radius the craft must stay above to be safe (air top or hills + 500 m), as world.c.
double transfer_safe_radius(int body);
// Periapsis radius aimed for around `body`: safe radius + max(5% radius, 1 km), capped
// to a quarter of the room left in the SOI.
double transfer_rp_goal(int body);
// Leg kind and the body the next leg goes to, from SOI body `from` to `target`.
LegKind transfer_route(int from, int target, int *legTarget);

// Start planning for craft ci of w to `target`. tHint > 0: start the window search there
// (a replan close to a known window). Returns 0 and fills job->plan.why if refused at once.
int transfer_begin(TransferJob *job, const World *w, int ci, int target, double tHint);
// Do up to `units` work units. Returns 1 when finished (result in job->plan).
int transfer_step(TransferJob *job, int units);
// Blocking: plan in one go. Returns plan->ok.
int transfer_plan(const World *w, int ci, int target, TransferPlan *plan);

// Delta-v (vacuum) left on craft c over all stages from the current one, and the time at
// full throttle to spend dv (stage by stage; INFINITY if dv exceeds what is left).
double transfer_dv_have(const Craft *c);
double transfer_burn_time(const Craft *c, double dv);
// The same from a stage table (transfer_stages fills it once; cheap to reuse every frame).
void transfer_stages(const Craft *c, TransferStages *st);
double transfer_stages_time(const TransferStages *st, double dv);

#endif
