// heat_int.h - shared by heat.c, heat_equip.c, heat_design.c (not for UI code).
#ifndef SKY_HEAT_INT_H
#define SKY_HEAT_INT_H

#include "heat.h"
#include "resources.h"

#define HEAT_C 600.0          // J/(kg K) of a part's dry mass
#define SHIELD_CAP_MULT 8.0   // an ablative heat shield holds this much more heat
#define COOL 40.0             // W/(m^2 K): everyday exchange with the surroundings

// Equipment thermostat (see heat.h): fractions of the way from HEAT_REF_K to the part's maxTemp.
#define HEAT_WARN 0.60f       // the HUD heat bar turns red, the builder says "runs warm"
#define HEAT_CRIT 0.80f       // second warning stage
#define HEAT_TRIP 0.90f       // the equipment shuts itself off ("TOO HOT"): before it can explode
#define HEAT_RESUME 0.50f     // ... and starts again once it has cooled to here
// A radiator carries its coolW when the equipment it serves sits this far (K) above the surroundings;
// less than that it carries proportionally less (a conductance coolW / RAD_RATED_DT in W/K). The
// equipment's own heat is cut by the full coolW first (heat_equip_power); this conductance is what is
// left over, so an idle hot part still cools through them.
#define RAD_RATED_DT 300.0

// Cooling area of a part (m^2): (w + h) * w, own size. Cap: J/K, never under 1000.
double heat_part_area(const Part *p);
double heat_part_cap(const Part *p);

// What the craft's equipment is doing right now, worked out once per heat step.
typedef struct {
    int ok[3];       // this equipment kind is switched on and not idle (res_why says nothing is wrong)
    double scale;    // share of the equipment heat left after the radiators (0..1)
    double spareG;   // W/K of radiator conductance left over (all radiators, 0 when they are busy)
    double rawAll;   // W the equipment of all kinds would make, working or not (to share spareG out)
} Equip;

void heat_equip_begin(const Craft *c, Equip *e);
double heat_equip_w(const Equip *e, const Part *p);      // W this part makes now (0 = not working equipment)
double heat_equip_g(const Equip *e, const Part *p);      // W/K of spare radiator conductance on this part
double heat_equip_raw(const Part *p);                    // W it makes working with no radiators at all
double heat_trip_temp(const Part *p);                    // K at which its equipment shuts itself off
// Marks this equipment kind "TOO HOT" in c->resWhy (what res_step keeps while it is hot).
void heat_equip_trip(Craft *c, PartKind kind);

#endif
