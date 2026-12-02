// staging.h - stage firing, separation, fairing jettison, chute/leg devices, and
// splitting a craft into separate crafts by connectivity. Host-compilable.
#ifndef SKY_STAGING_H
#define SKY_STAGING_H

#include "world.h"

// Fire the next stage of craft ci (engines light, decouplers/side clamps separate with
// their impulse, fairings split into two debris halves, chutes arm, legs toggle).
void staging_fire(World *w, int ci);

// Per-step device logic: chute deploy / full open / rip, leg deploy animation.
// vRadial = vertical speed (m/s, + = climbing): an armed chute only opens while falling.
void staging_devices(World *w, int ci, double rho, double speed, double vRadial,
                     double altTerrain, double dt);

// Manual device controls (touch buttons, independent of staging):
// arm every packed chute of craft ci (each opens when falling slowly enough in air),
// and deploy every landing leg if any is stowed, else stow them all.
void staging_arm_chutes(World *w, int ci);
void staging_toggle_legs(World *w, int ci);
// Cut every open (deployed) chute of craft ci loose: the pack and canopy leave the craft for
// good (so no drag, and it can never re-arm). Returns how many were cut (0 = none open).
int staging_cut_chutes(World *w, int ci);

// Rebuild craft ci after parts were destroyed or links broken: compacts, recomputes
// mass properties and gives every disconnected piece its own craft (inherited point
// velocity; command-less pieces become CRAFT_DEBRIS). partCraft (optional, indexed by
// the part indices BEFORE the call) receives the craft index each part ended up in.
// Returns the number of crafts the parts ended up in.
int world_split(World *w, int ci, int *partCraft);

// Remove dead / empty crafts and debris > 30 km from the active craft that is not on rails.
void world_cull(World *w);

#endif
