// maneuver.h - the player's maneuver node: one burn at a chosen time on the current orbit,
// given as prograde and radial-out delta-v, and where it leads (the orbit after the burn, an
// encounter with a moon / planet, leaving the SOI, hitting the ground). Patched conics with
// the same orbit_* maths the planner and rails warp use. Host-compilable.
//
// Directions at the node (SOI-relative frame):
//   prograde   = along the orbital velocity
//   radial out = perpendicular to the velocity, on the side away from the body
// (so a radial burn at an apsis points straight up / down; it turns the line of apsides).
#ifndef SKY_MANEUVER_H
#define SKY_MANEUVER_H

#include "orbit.h"

typedef struct {
    int ok;               // 0 = no orbit after the burn (degenerate)
    Vec2d r, v;           // craft position / velocity at the node before the burn (SOI-relative)
    Vec2d dvVec;          // burn delta-v vector (SOI frame)
    double dv;            // |dvVec| (m/s)
    Orbit after;          // orbit just after the burn, around the node's body
    double tEnd;          // where the path on `after` ends (encounter, SOI exit, impact, or
                          // one revolution for a closed orbit)
    int impact;           // 1 = hits the body's surface at tEnd
    int enc;              // 1 = enters the SOI of child body `child` at tEnd
    int child;
    Vec2d childRel;       //   child position at entry, relative to the node's body
    int innerOk;          //   orbit inside the child SOI (child-relative)
    Orbit inner;
    double peAlt;         //   its periapsis above the child's surface (m)
    int exits;            // 1 = leaves the node body's SOI at tEnd
    int outerOk;          //   orbit around the parent after leaving (parent-relative)
    Orbit outer;
} MnvPredict;

// One planned burn of a list (the map's nodes, in order): made in the SOI of `body`. no = the
// number the map shows for it (0 = none).
#define MNV_PLAN_MAX 4
typedef struct { int body; double t, pro, rad; int no; } MnvBurn;

// Unit prograde and radial-out directions on o at time t.
void mnv_dirs(const Orbit *o, double t, Vec2d *pro, Vec2d *rad);
// Burn delta-v vector (SOI frame) for prograde / radial-out components at time t on o.
Vec2d mnv_dv_vec(const Orbit *o, double t, double pro, double rad);
// Orbit right after the burn. Returns 1 if there is one.
int mnv_after(const Orbit *o, double t, double pro, double rad, Orbit *o1);
// Full prediction (one encounter search: call it when the node changes, not every frame).
int mnv_predict(const Orbit *o, double t, double pro, double rad, MnvPredict *p);
// Up to n positions (relative to o->body) along o from time t0 to t1, evenly spaced in
// true anomaly (smooth at periapsis). t1 = INFINITY: one whole revolution of a closed orbit
// (open orbits: up to the SOI radius maxR). Returns the count.
int mnv_path(const Orbit *o, double t0, double t1, double maxR, Vec2d *out, int n);
// Delta-v still to burn: the node's burn minus what the craft has already gained over the
// orbit it was on (vNow - velocity of `base` at tNow). Valid near the node.
Vec2d mnv_left(const Orbit *base, Vec2d dvVec, double tNow, Vec2d vNow);

#endif
