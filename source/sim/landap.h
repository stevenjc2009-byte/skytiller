// landap.h - the autopilot's landing run (ap_start_land): state. Host-compilable.
//   autopilot_land.c: may it land (plain reasons), where to leave orbit, the burn, the coast;
//   autopilot_down.c: the braking burn, the fall through air, the last burn, the touchdown.
#ifndef SKY_LANDAP_H
#define SKY_LANDAP_H

#include "../core/vec.h"

typedef enum { LD_PLAN = 0, LD_BURN, LD_COAST, LD_BRAKE, LD_ENTRY, LD_DOWN, LD_REST } LandSub;

typedef struct {
    int on;              // 1 = this run is a landing
    int sub;             // LandSub
    int air;             // 0 none, 1 thin (Mars: engine landing), 2 thick
    int capsule;         // thick air: the shield and the chutes do it, the stages under them go
    int powered;         // an engine does the last part
    int scan, haveSite, lit;   // plan step; landing place chosen; the last burn has started
    double rLow;         // m from the centre: lowest point of the new orbit / height the braking starts
    double vKeep;        // m/s of sideways speed the braking leaves
    double bestCost, bestT, bestDv;   // best de-orbit burn so far: cost, time, size (m/s, backward)
    double tBurn, siteAng, tTouch, tFoot, cda;   // burn centre; landing angle; first contact; last contact; drag area / mass (m^2/kg)
} LandAp;

#endif
