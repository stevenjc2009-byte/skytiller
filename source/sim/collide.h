// collide.h - terrain contact for crafts: every part corner (+ deployed leg feet) is a
// penalty spring + damper + Coulomb friction point. Impacts over a part's crash
// tolerance destroy the part (EV_EXPLODE). Host-compilable.
#ifndef SKY_COLLIDE_H
#define SKY_COLLIDE_H

#include "world.h"

// Feet hold on to a tiny moon where gravity is under this, m/s^2 (Phobos 0.0057, Deimos 0.003, the
// next one is the Moon's 1.62). Also where physics.c lets the player's wheels tip a landed ship.
#define GRIP_G 0.05
// Longest contact sub-step (s) physics_step uses near the ground. The tyre / foot damper is explicit
// (collide.c), so its gain per sub-step (2*Z*W*h per foot) must stay under 2: collide.c sizes the damper
// of each foot by how many feet the craft has, for exactly this step.
#define CONTACT_H (1.0 / 240.0)

typedef struct {
    Vec2d force;     // world-frame total contact force (N)
    double torque;   // N*m about the com (CCW +)
    int contacts;    // points touching
    Vec2d nsum;      // sum of contact normals
    int wet;         // parts in the sea (buoyancy + water drag, collide_water.c)
    int hard;        // points touching that are not leg feet
    double lo, hi;   // where the points touch along the ground, measured from the com (m, CCW +)
    Vec2d imp;       // world-frame impulse (N*s) taken by the parts that broke just now ...
    double impT;     // ... and its turn about the com (N*m*s)
    Vec2d push;      // world-frame move (m) that lifts over-hit parts back out of the ground
} ContactOut;

// Contacts of craft ci in the state given RELATIVE to its SOI body (r, v), with
// orientation rot/angv. checkImpacts: destroy parts hit faster than their tolerance.
// gRef: ground radius under the com at r (= |r| - collide_altitude(soi, r)); the caller
// passes it so the terrain is not sampled again here.
void collide_contacts(World *w, int ci, Vec2d r, Vec2d v, double rot, double angv,
                      int checkImpacts, double gRef, ContactOut *out);

// The sea (Earth only): buoyancy, drag and splash impacts of every part below sea level,
// ADDED to out (collide_contacts calls it last).
void collide_water(World *w, int ci, Vec2d r, Vec2d v, double rot, double angv, int checkImpacts,
                   ContactOut *out);

// Crash budget: a hit of v m/s (its speed into the ground or sea plus its share of the skid) with nhard
// parts over their tolerance. Returns how many of them may still break in this crash.
int collide_crash_left(const World *w, Craft *c, double v, int nhard);

// Static sink (m) of a craft resting on n hard contact points (for spawning at rest).
double collide_rest_sink(int npoints);

// Altitude of the craft's com above the terrain (or the sea over it) directly below it (m).
double collide_altitude(int body, Vec2d r);

#endif
