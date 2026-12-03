// design_info.h - small facts the builder shows about a design (no drawing here).
#ifndef SKY_DESIGN_INFO_H
#define SKY_DESIGN_INFO_H

#include <stddef.h>
#include "craft.h"

// Text for stage s in the stage list: "1234 m/s", "AIR-BREATHING" (its only engines are jets),
// "NO FUEL" (a rocket engine with nothing to burn), "" (no engine in this stage). dv = its delta-v.
void design_stage_text(const Craft *bp, int s, float dv, char *out, size_t len);

// 1 = the design has engines and every one of them is a jet.
int design_only_jets(const Craft *bp);

// Centre of mass of all the parts. 0 = no parts.
int design_com(const Craft *bp, float *x, float *y);

// Thrust line of the engines that fire first (lowest stage with an engine): x = where the push goes
// (thrust-weighted), y = the lowest of those nozzles, dir = +1 pushes up. 0 = no engine.
int design_thrust(const Craft *bp, float *x, float *y, float *dir);

// How far (m) an engine hangs below the feet of the deployed legs on the same piece (everything that
// stays with the legs once the splitters and clamps have let go). 0 = the feet touch first, or no legs.
float design_leg_gap(const Craft *bp);

#endif
