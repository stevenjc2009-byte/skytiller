// orbit.h - 2D Kepler orbits (patched conics). Host-compilable.
// All vectors here are RELATIVE to the central body (not world frame).
#ifndef SKY_ORBIT_H
#define SKY_ORBIT_H

#include "../core/vec.h"

typedef struct {
    int body;          // central body id
    double gm;
    double a;          // semi-major axis (m); negative for hyperbolic
    double e;          // eccentricity
    double argp;       // argument of periapsis (rad, angle of periapsis direction)
    int dir;           // +1 counter-clockwise, -1 clockwise
    double epoch;      // time (s) at which meanAnom0 applies
    double meanAnom0;  // mean anomaly at epoch (rad; hyperbolic mean anomaly if e>1)
    double p;          // semi-latus rectum a(1-e^2) (>0)
    double rp;         // periapsis radius
    double ra;         // apoapsis radius (INFINITY for open orbits; finite for a bound radial e=1 path)
    double period;     // s (INFINITY for open orbits; finite for a bound radial e=1 path)
} Orbit;

// Build orbit from relative state at time t. Returns 0 on success, -1 if degenerate
// (r == 0). Handles near-circular (e < 1e-9), elliptic, parabolic-ish (treat
// e in [0.999999,1.000001] robustly) and hyperbolic orbits, and radial trajectories
// (h ~ 0) without NaNs.
int orbit_from_state(Orbit *o, int body, double gm, Vec2d r, Vec2d v, double t);

// Relative position/velocity on the orbit at time t.
void orbit_state_at(const Orbit *o, double t, Vec2d *r, Vec2d *v);

// Relative position at true anomaly nu.
Vec2d orbit_pos_at_true(const Orbit *o, double nu);

// True anomaly at time t.
double orbit_true_at(const Orbit *o, double t);

// Time (>= t0) of the next pass through radius rad (rising if rising!=0). Returns
// -1 if it never happens. Used for SOI exit and atmosphere/ground entry.
double orbit_time_to_radius(const Orbit *o, double t0, double rad, int rising);

// Time of next periapsis / apoapsis after t0 (apoapsis: -1 if e >= 1).
double orbit_next_periapsis(const Orbit *o, double t0);
double orbit_next_apoapsis(const Orbit *o, double t0);
// Seconds from t0 until the next apoapsis / periapsis (shared by the map and the flight
// HUD). -1 when there is none: an open orbit has no apoapsis, and its periapsis may be past.
double orbit_time_to_apoapsis(const Orbit *o, double t0);
double orbit_time_to_periapsis(const Orbit *o, double t0);

// Sample up to n points of the conic (relative), for drawing. For hyperbolas,
// samples are limited to radius <= maxR. Returns number of points written.
int orbit_sample(const Orbit *o, Vec2d *out, int n, double maxR);

// Encounter search: walk forward from t0 up to tMax looking for entry into the SOI of
// any child body of o->body. On hit, fills *child, *tEnter and returns 1.
int orbit_find_encounter(const Orbit *o, double t0, double tMax, int *child, double *tEnter);

// How far ahead an encounter search should look: 3 periods for a closed orbit, the
// SOI exit for an open one, and for an open orbit around the Sun (no real SOI edge)
// the time it passes beyond the outermost planet's SOI.
double orbit_encounter_horizon(const Orbit *o, double t0);

#endif
