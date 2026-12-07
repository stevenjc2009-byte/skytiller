// autopilot_int.h - internals shared by autopilot*.c (not for UI code).
#ifndef SKY_AUTOPILOT_INT_H
#define SKY_AUTOPILOT_INT_H

#include "autopilot.h"
#include "transfer_int.h"

#define AP_POINT_LEAD 90.0   // s before a burn to stop warping and turn the nose
#define AP_MAX_MCC 16        // course corrections per leg at most
#define AP_MCC_ITERS 12      // Newton iterations per correction (one per frame)

// NULL = the craft can be flown by the autopilot, else why not (Autopilot.why text): an engine in the
// turned half of a docked craft (Part.inv) pushes the other way and the autopilot steers the nose along
// the burn; landing also puts the heat shield first, so a turned shield is refused when landing.
const char *ap_turned_why(const Craft *c, int landing);
// Active craft state relative to its SOI body.
void ap_rel(const World *w, const Craft *c, Vec2d *r, Vec2d *v);
int ap_orbit(const World *w, const Craft *c, Orbit *o);
Vec2d ap_nose(double rot);
double ap_heading_of(Vec2d d);
// Angle between the nose and direction d (rad, 0..pi).
double ap_off(const Craft *c, Vec2d d);
// Turn toward rotation `target` (wheels + gimbal at `throttle`); fills rotInput/sas/heading.
void ap_steer(const Craft *c, double target, double throttle, ApControl *k);
// Same, turning along with a target that spins at wFF rad/s (always writes rotInput).
void ap_steer_w(const Craft *c, double target, double wFF, double throttle, ApControl *k);
// Time (s) a half turn takes.
double ap_flip_time(const Craft *c);
// Full-throttle vacuum thrust of the burning / ready engines (N) and acceleration (m/s^2).
double ap_accel(const Craft *c);
// 1 = some engine can burn now (active with fuel).
int ap_engine_ready(const Craft *c);
// 1 = firing the next stage brings an engine (and drops no chute / pod-only stage).
int ap_stage_useful(const Craft *c);
// Largest warp level that will not jump past an event tLeft seconds away.
int ap_warp_for(double dt, double tLeft, int rails);
// Throttle that spends `rem` m/s smoothly (no overshoot within one frame of dt sim seconds).
double ap_throttle_for(const Craft *c, double rem, double dtSim);
// Specific orbital energy of the craft around its SOI body.
double ap_energy(const World *w, const Craft *c);
// "Circular orbit here" velocity change (SOI frame), keeping the direction of motion.
Vec2d ap_circ_dv(const World *w, const Craft *c);
// Arrival error for the current leg from orbit o (valid from t): signed periapsis minus the
// goal (m), and the arrival time (SOI entry / periapsis). Returns 0 if the target is missed.
int ap_err(const Autopilot *ap, const Orbit *o, double t, double *f, double *tArr);
// Navigation phases (autopilot_nav.c).
void ap_coast(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
void ap_mcc_solve(Autopilot *ap, const World *w, const Craft *c, ApControl *k);
void ap_mcc_burn(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
void ap_capture(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
// Maneuver node run (autopilot_node.c).
void ap_node(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
// Docking run (autopilot_dock.c, dockap_close.c, dockap_plan.c).
void ap_dock(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
void ap_dock_close(Autopilot *ap, const World *w, const Craft *c, const Craft *b, double dt, ApControl *k);
// The near part without thrusters (dockap_norcs.c). 0 = still too far off or too fast for it.
int ap_dock_norcs(Autopilot *ap, const World *w, const Craft *c, const Craft *b, double dt, ApControl *k);
// Where to fly to reach W from pa without hitting B (hull circle Rc): W, or a point round B.
Vec2d dockap_goal_point(const Craft *b, Vec2d pa, Vec2d W, double Rc, int *detour);
// Plan the transfer: one slice a frame. Returns 1 when finished (ds->bestCost < 1e29 = found one).
int dockap_plan_step(Autopilot *ap, const World *w, const Craft *c, const Craft *b);
// Lambert burn from the craft's state at time now+lead to the standoff point at ds->tArr. 0 = none.
int dockap_solve_leg(const Autopilot *ap, const World *w, const Craft *c, const Craft *b, double lead, double T, Vec2d *dv1, Vec2d *dv2);
// "420 M" / "12.5 KM" for status lines.
void dockap_fmt_dist(char *out, int len, double m);
// Landing run (autopilot_land.c, autopilot_down.c).
void ap_land(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
void ap_land_down(Autopilot *ap, const World *w, const Craft *c, double dt, ApControl *k);
// Before a run (autopilot_landchk.c): NULL, or why the batteries will not last to the ground.
const char *ap_land_power(const World *w, const Craft *c, const Orbit *o, const LandAp *la);
// Flattest dry place from `back` m behind ang to `ahead` m past it (angle).
double ap_land_pick(int body, double ang, double ahead, double back, double step);
double ap_site_rough(int body, double a);
const char *ap_land_ground(const Craft *c, Vec2d r, Vec2d v, const LandAp *la);
// 1 = a heat shield is fitted and something is still below it.
int ap_land_shield_covered(const Craft *c);
// Set phase / abort / status helpers (autopilot.c).
void ap_set_phase(Autopilot *ap, const World *w, ApPhase ph);
void ap_abort(Autopilot *ap, const char *why);
const char *ap_body_name(int body);

#endif
