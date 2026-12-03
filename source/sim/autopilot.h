// autopilot.h - debug "FLY HERE AUTOMATICALLY": flies the active rocket into a low orbit
// around a target body using only the player's controls (throttle, turn, SAS, stage, warp).
// A trip ends in a stable orbit above the air and the hills; ap_start_land takes it down from
// there. Host-compilable.
//
// How the UI should call this (flight.c / the map tap; nothing here touches the UI):
//   static Autopilot ap; ApControl k;
//   map tap "FLY HERE AUTOMATICALLY" (debug menu AUTOPILOT on):  ap_start(&ap, w, body);
//   every flight_update frame while ap_running(&ap), BEFORE world_step(w, dt):
//       ap_update(&ap, w, dt, &k);    // reads the world, decides (dt = the frame's real dt)
//       ap_apply(w, &k);              // writes the controls, fires a stage, sets warp
//   and skip flight_controls()' rocket stick / throttle / A-stage / D-pad warp writes that
//   frame, or they overwrite ap_apply (flight.c:119-133 and flight_act_warp). SELECT (map)
//   and START (pause) can stay. ap_apply clamps warp with world_clamp_warp and drops rails
//   warp before staging, like flight_act_stage.
//   Show k.status on the HUD (upper case, < 48 chars, e.g. "WAITING FOR WINDOW 2D 4H");
//   k.heading is the wanted nose direction (NAN = none) for a marker if wanted.
//   k.done / k.failed: the run is over (k.status says the result / why); ap_running() = 0.
//   Call ap_stop(&ap) when the player touches a flight control, switches craft, leaves the
//   flight or reloads, so the player always gets control back at once.
// Cost: ap_update plans in small slices (AP_PLAN_UNITS planner units a frame) and makes at
// most one orbit prediction a frame (host test prints the worst frame time).
#ifndef SKY_AUTOPILOT_H
#define SKY_AUTOPILOT_H

#include "world.h"
#include "transfer.h"
#include "dockap.h"
#include "maneuver.h"
#include "landap.h"

typedef enum {
    AP_IDLE = 0,
    AP_ASCENT,      // launch / low orbit: gravity turn, coast, circularise (staging as needed)
    AP_PLAN,        // transfer planner running (a few units a frame)
    AP_WAIT,        // warping to the window, then turning for the burn
    AP_BURN,        // transfer burn
    AP_COAST,       // coasting (warp); checks the predicted arrival now and then
    AP_MCC_SOLVE,   // working out a course correction
    AP_MCC_BURN,    // course-correction burn
    AP_CAPTURE,     // braking into orbit at the target periapsis
    AP_DONE,        // in orbit around the target
    AP_ABORT,       // stopped; ApControl.status / Autopilot.why says why
    AP_NODE,        // maneuver node run (ap_start_node): wait, turn, burn the node's delta-v
    AP_DOCK,        // docking run (ap_start_dock): transfer to the target craft, close in, dock
    AP_LAND         // landing run (ap_start_land): leave orbit, brake, touch down
} ApPhase;

#define AP_PLAN_UNITS 2

typedef struct {
    float throttle;      // 0..1
    float rotInput;      // -1..1 turn input (0 = SAS holds / damps the spin)
    int sas;             // SAS on
    int sasMode;         // SasMode (resources.h); the autopilot uses SAS_HOLD
    int stage;           // 1 = fire the next stage this frame
    int warp;            // wanted warp level (index into world_warp_levels)
    double heading;      // wanted craft rotation (rad), NAN when none
    int done, failed;    // run finished in orbit / aborted
    int rcs;             // 0 = leave RCS alone, 1 = RCS on and translate (rcsX, rcsY), 2 = on, no
                         // translate, 3 = off (docking autopilot)
    float rcsX, rcsY;    // RCS translate, -1..1, craft frame (x right, y nose)
    int legs, chutes;    // landing: put the legs out / arm the parachutes
    char status[48];     // HUD text, upper case (usually under 30 chars)
} ApControl;

typedef struct {
    ApPhase phase;
    int target, legTarget, legKind, multiLeg;
    int craftUid, lastSoi, ascPhase, planning, burning, nMcc, mccIter, mccSub;
    double tLast, tStage, tCheck, tPhase, tArr;
    double sGoal, margin, eps1, burnDv;
    double mccP, mccQ, mccBestF, mccBestP, mccBestQ, mccF0, mccFp, tm;
    Vec2d dvWant, dvDone;
    double dvUsed, dvPlanned, tStart;   // stats: total dv spent / planned, start time
    TransferPlan plan;
    TransferJob job;
    char why[32];
    int nodeMode;        // 1 = a maneuver node run (ap_start_node), not a trip to a body
    double nodeBurn;     // its full-throttle burn time (s), centred on the node time tm
    DockAp dk;           // docking run state (ap_start_dock)
    MnvBurn nodes[MNV_PLAN_MAX];   // ap_start_nodes: the burns to fly, in order
    // The planned place and time of leaving burn i's SOI towards burn i+1 (aimT 0 = same SOI):
    // a small correction after burn i (trim = it is being flown) puts the craft back on it.
    Vec2d aim[MNV_PLAN_MAX];
    double aimT[MNV_PLAN_MAX];
    int trim;
    int nNodes, iNode;   // how many (0 = ap_start_node's single one) / burns finished
    LandAp la;           // landing run state (ap_start_land)
} Autopilot;

// Start flying the active craft of w to `target`. Returns 0 (phase AP_ABORT, why set) if refused.
int ap_start(Autopilot *ap, const World *w, int target);
// Fly the map's maneuver node: wait (warp) for time tNode, point along dv (SOI frame, m/s),
// burn it centred on tNode, then stop (k.done, status "NODE BURN DONE"). 0 = refused.
int ap_start_node(Autopilot *ap, const World *w, double tNode, Vec2d dv);
// Fly a list of planned burns in order (n <= MNV_PLAN_MAX). Each one waits (warps, through SOI
// changes) until the craft is at its body, and takes its direction from the orbit the craft is
// really on then: a burn after an encounter can be started from the beginning of the trip.
int ap_start_nodes(Autopilot *ap, const World *w, const MnvBurn *list, int n);
// Fly the active craft (A) to dock with craft index `target` (B) in orbit round the same body.
// 0 = refused (phase AP_ABORT, why = dockap_why_a / dockap_why_b text). Status: "MATCHING
// ORBIT", "CLOSING IN 420 M", "LINING UP PORTS", "DOCKING 0.3 M/S", then k.done "DOCKED".
int ap_start_dock(Autopilot *ap, const World *w, int target);
// Land the active craft on the body it is at, from orbit or on its way down. 0 = refused (phase
// AP_ABORT, why says it in plain words). Ends at rest: k.done, status "LANDED ON MOON".
int ap_start_land(Autopilot *ap, const World *w);
// Decide this frame's controls. dt = frame time (s, real time, not warped).
void ap_update(Autopilot *ap, const World *w, double dt, ApControl *k);
// Write the controls into the world (active craft + warp; fires a stage when k->stage).
void ap_apply(World *w, const ApControl *k);
// Stop at once (player took over). Writes nothing: the player's own inputs apply from the
// next frame (the UI may zero the throttle if the player did not touch it).
void ap_stop(Autopilot *ap);
int ap_running(const Autopilot *ap);

#endif
