// test_flight_util.h - shared helpers for the craft / physics / flight / world tests.
#ifndef SKY_TEST_FLIGHT_UTIL_H
#define SKY_TEST_FLIGHT_UTIL_H

#include "sim/world.h"
#include "sim/blueprint.h"

#define TF_DT (1.0 / 60.0)

// Reference 2-stage orbital rocket (see tf_ref2 in test_flight_util.c):
// Canopy / Acorn Pod / Shield 2m / Splitter 2m / Tank 2x4 / Lumen /
// Splitter 2m / Tank 2x8 (+2 fins) / Heron. Autostaged.
void tf_ref2(Craft *bp);
// Index of the first part with this PartId, or -1.
int tf_find(const Craft *c, int def);
// world_init + spawn bp on the pad at t=0 + add as the active craft. Returns its index.
int tf_spawn(World *w, const Craft *bp);
// Put a craft (already built) at altitude alt above terrain / mean radius on `body` at
// polar angle ang, nose along up, relative velocity (vr radial, vt tangential, CCW).
void tf_place(World *w, int ci, int body, double ang, double alt, int aboveTerrain, double vr,
              double vt);
// PD-steer craft c toward world rotation `target` (sets rotInput).
void tf_steer(Craft *c, double target);
// Run the world for `sec` seconds at 1x (world_step at TF_DT).
void tf_run(World *w, double sec);
// Relative state of craft ci to its SOI body.
Vec2d tf_rel_pos(const World *w, int ci);
Vec2d tf_rel_vel(const World *w, int ci);
// Count alive crafts of a kind (-1 = any).
int tf_count(const World *w, int kind);
// Count events of a type in the event buffer (and clear the buffer when clear != 0).
int tf_events(World *w, int type, int clear);
// Scripted gravity-turn ascent of the active craft to orbit (periapsis > target).
// Returns the periapsis altitude (m) reached; -1e9 on failure (craft lost).
double tf_ascend(World *w, double targetPe, double maxTime);

#endif
