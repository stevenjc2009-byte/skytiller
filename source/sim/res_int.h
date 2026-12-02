// res_int.h - internals shared by resources.c, res_step.c and res_rcs.c. Not for UI code.
#ifndef SKY_RES_INT_H
#define SKY_RES_INT_H

#include "resources.h"

#define RES_DEPLOY_TIME 1.5f      // s for a solar wing / array / drill to open or close
#define RES_CMD_IDLE_FRAC 0.1     // command parts draw 10% of their wheel rate when idle
#define RES_WHEEL_TYPICAL 0.25    // builder estimate: wheels turning at 25% on average
#define RES_FUELCELL_KG_PER_EC 0.01   // kg liquid propellant burnt per EC a fuel cell makes
#define RES_CONV_ORE_KGS 4.0      // kg/s ore a running refinery takes in
#define RES_CONV_FUEL_FRAC 0.8    // of it: 80% liquid propellant, 20% monopropellant
#define RES_WING_Q_MAX 3000.0     // Pa: an open Sun Wing snaps above this dynamic pressure
#define RES_ARRAY_Q_MAX 1200.0    // Pa: an open Sun Array (weaker) snaps above this
#define RES_EARTH_DIST 7.48e9     // m: sunlight strength 1 at Earth's orbit radius

// Sum and capacity of one content over the craft's alive parts. PC_FUEL counts liquid
// tanks only (SRB solid fuel belongs to its SRB).
void res_pool_get(const Craft *c, PartContent pc, double *amt, double *cap);
// Add delta (may be negative) to that pool, clamped to 0..cap, spread so every part of the
// pool ends at the same fill fraction. Returns the amount really added.
double res_pool_add(Craft *c, PartContent pc, double delta);
// 1 if part p counts in pool pc.
int res_in_pool(const Part *p, PartContent pc);
// Solar output factor (0..1) of part p in full sun for a Sun direction sunLocal in the
// craft frame (unit vector); 0 for a closed deployable.
float res_panel_factor(const Part *p, Vec2d sunLocal);
// Sum |ecRate| of the alive command parts and their wheel torque.
void res_cmd_rates(const Craft *c, double *ecFull, double *torque);

#endif
