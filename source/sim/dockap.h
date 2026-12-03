// dockap.h - the docking autopilot ("DOCK" in the map's autopilot panel): flies the active
// craft A to dock with another craft B in orbit round the same body. Host-compilable.
//   far:   Lambert transfer (lambert.c) to a point in front of B's port, two course
//          corrections, engine burns with warp;
//   near:  velocity servo in B's port frame (route round B, funnel, closing speed ramp),
//          engine braking far out, RCS translation inside 160 m; docks through dock_check.
// ap_start_dock (autopilot.h) starts it; the Autopilot struct carries this state.
#ifndef SKY_DOCKAP_H
#define SKY_DOCKAP_H

#include "world.h"

typedef enum { DK_PLAN = 0, DK_BURN, DK_COAST, DK_CLOSE } DockSub;

typedef struct {
    int sub, bUid, pa, pb;        // DockSub, target uid, chosen free port of A / of B
    int gi, nMcc, pairs0;         // planner grid index, corrections done, docked pairs of A at start
    int corr, eng, burning;       // in B's docking funnel, main engine used (not RCS), burn running
    double bestCost, bestW, bestT, refW, refT;   // planner: best so far / centre of the fine grid
    Vec2d bestDv, dvVec;          // best plan's first burn / the burn being flown (SOI frame)
    double tArr, xh;              // transfer arrival time, standoff distance in front of B's port
    double burnStart, tMcc, tClose;
    double vArr, bestArr;         // planned relative speed on arrival at the standoff point (m/s) / of the best plan
    double mass0, massLast, tStart;   // start mass, last mass before docking (fuel stats)
} DockAp;

// NULL when craft ci can fly a docking run, else the reason (upper case, plain words).
const char *dockap_why_a(const World *w, int ci);
// NULL when craft b can be docked to by craft a, else the reason.
const char *dockap_why_b(const World *w, int a, int b);
// Choose A's and B's free ports that fit (same width) and are closest. 1 = found.
int dockap_pick_ports(const Craft *a, const Craft *b, int *pa, int *pb);

#endif
