// collide_craft.h - craft against craft (new 2026-12-02; terrain contact is collide.c).
// Every loaded, free-flying craft is a set of part rectangles in its own frame: each part's
// rectangle (part_rect: fairing shells included) plus what is deployed at its drawn size - open
// solar wings, antenna masts / dishes, extended legs. Two crafts that overlap get one impulse at
// the deepest contact (restitution + friction, momentum and angular momentum conserved) and are
// pushed apart. An impact (normal speed, plus a quarter of the sliding speed, as on the ground)
// over a part's crashTol destroys that part (EV_EXPLODE, then world_split / debris.c).
// Left alone: crafts on rails, two parked crafts, a pair that was one craft a moment ago (grace),
// an astronaut on the ladder it holds. Soft (no damage, no bounce): astronauts, port to port at
// docking speed, and a split pair after the grace while it is still overlapping.
// Host-compilable. Transient state only (Craft.ncGroup / ncTime / shatterKick), never saved.
#ifndef SKY_COLLIDE_CRAFT_H
#define SKY_COLLIDE_CRAFT_H

#include "world.h"

#define NC_GRACE 1.5f      // s two pieces of one split craft pass through each other
#define NC_SOFT_S 6.0f     // s after that they may only push apart gently
#define NC_E 0.25          // restitution of a hard hit (0 below NC_E_MIN_V)
#define NC_E_MIN_V 1.0     // m/s
#define NC_MU 0.4          // Coulomb friction
#define NC_TANG 0.25       // sliding speed weight in the damage rule (CRASH_TANG of collide.c)
#define NC_SUBSTEP_M 0.06  // m: largest relative travel per swept sub-step (thin antennas)
#define NC_SUBSTEP_MAX 32
#define NC_BUBBLE 300.0    // m: a craft this close to the active one stays in physics (not on rails), so it can be hit

// Called by phys_tick after the crafts moved: counts the grace timers down, finds contacts,
// applies impulses, destroys over-hit parts and splits crafts that lost parts. Returns the
// number of contacts resolved this call.
int collide_craft_step(World *w, double dt);

// 1 if craft i (not the active one) must keep full physics because it is within NC_BUBBLE of the
// active craft (a rails craft cannot be rammed).
int collide_craft_keep_physics(const World *w, int i);

// Craft c is about to split (or a piece is added next to it): it and everything copied from it
// now share a group and pass through each other for NC_GRACE.
void collide_craft_mark(Craft *c);
// Two crafts that were one a moment ago (fairing half, astronaut leaving a pod).
void collide_craft_mark_pair(Craft *a, Craft *b);

// Collision boxes of a craft (craft frame, relative to the com), for tests and the debug view.
typedef struct { float cx, cy, hw, hh, r; int part; } CcBox;
#define CC_MAX_BOX (CRAFT_MAX_PARTS * 3)
int collide_craft_boxes(const Craft *c, CcBox *out, float *radius);

#endif
