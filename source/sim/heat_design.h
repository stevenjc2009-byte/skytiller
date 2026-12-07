// heat_design.h - builder check: can this design's equipment keep cool? (aucost 2026-12-07)
// Worst case: every drill, refinery and fuel cell running at once, at the 290 K reference air. The
// answer is what the thermostat in heat.h would settle at, so "OK" means the HEAT bar stays below
// its 60% warning and the equipment never has to shut itself off.
#ifndef SKY_HEAT_DESIGN_H
#define SKY_HEAT_DESIGN_H

#include <stddef.h>
#include "craft.h"

typedef struct {
    int nEquip;       // drills + refineries + fuel cells on the design (0 = nothing to check)
    int nRad;         // radiators on the design
    int needRad;      // fewest radiators that keep the equipment under the 60% warning
    double loadW;     // heat of all that equipment running at once, in watts
    double coolW;     // what the radiators on the design carry away, in watts
    float worst;      // hottest equipment part, fraction of its limit, as the design stands (0..1)
} HeatDesign;

void heat_design_check(const Craft *bp, HeatDesign *d);

// 1 when the design needs more radiators than it has.
int heat_design_short(const HeatDesign *d);

// Builder text, short enough for one 26 character stats row. which: 0 = HEAT LOAD value, 1 = COOLING
// value, 2 = verdict (what to do). Fills out with "" for a design with no equipment.
void heat_design_text(const HeatDesign *d, int which, char *out, size_t len);

#endif
