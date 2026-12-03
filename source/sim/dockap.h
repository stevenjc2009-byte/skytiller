// dockap.h - the docking autopilot ("DOCK" in the map's autopilot panel): flies the active
// craft A to dock with another craft B in orbit round the same body. Host-compilable.
//   far:   Lambert transfer (lambert.c) to a point in front of B's port, two course
//          corrections, engine burns with warp; looks up to 24 orbits ahead for a way over;
//   near:  velocity servo in B's port frame (route round B, funnel, closing speed ramp),
//          engine braking far out, RCS translation inside 160 m; docks through dock_check.
//          No thrusters (or no RCS fuel left): wheels and short engine bursts (dockap_norcs.c).
// ap_start_dock (autopilot.h) starts it; the Autopilot struct carries this state.
#ifndef SKY_DOCKAP_H
#define SKY_DOCKAP_H

#include "world.h"

#define DOCK_MAX_RUN 72000.0   // s: a run gives up after 20 h of game time

typedef enum { DK_PLAN = 0, DK_BURN, DK_COAST, DK_CLOSE } DockSub;

typedef struct {
    int sub, bUid, pa, pb;        // DockSub, target uid, chosen free port of A / of B
    int gi, nMcc, pairs0;         // planner grid index, corrections done, docked pairs of A at start
    int block;                    // planner: the orbit of waiting being searched (0 = the next one)
    int corr, eng, burning;       // in B's docking funnel, main engine used (not RCS), burn running
    double bestCost, bestW, bestT, refW, refT;   // planner: best so far / centre of the fine grid
    Vec2d bestDv, dvVec;          // best plan's first burn / the burn being flown (SOI frame)
    double tArr, xh;              // transfer arrival time, standoff distance in front of B's port
    double burnStart, tMcc, tClose;
    double vArr, bestArr;         // planned relative speed on arrival at the standoff point (m/s) / of the best plan
    double mass0, massLast, tStart;   // start mass, last mass before docking (fuel stats)
    // without thrusters (dockap_norcs.c): flying that way, its near part running, what it is doing,
    // push stage (0 none, 1 turning, 2 burning), arrival time grid; arrival time, best of the grid
    int noRcs, nr, nrMode, nrBurn, nrGrid;
    double nrArr, nrBestT, nrCost;
    Vec2d nrTo, nrDir;            // waiting point (from B, SOI axes), direction of the push
} DockAp;

// NULL when craft ci can fly a docking run, else the reason (upper case, plain words).
const char *dockap_why_a(const World *w, int ci);
// NULL when craft b can be docked to by craft a, else the reason.
const char *dockap_why_b(const World *w, int a, int b);
// 1 = the thrusters can push every way and have fuel.
int dockap_rcs_ok(const Craft *c);
// NULL when the craft can dock without thrusters (wheels, engine fuel), else the reason.
const char *dockap_why_norcs(const Craft *c);
// Choose A's and B's free ports that fit (same width) and are closest. 1 = found.
int dockap_pick_ports(const Craft *a, const Craft *b, int *pa, int *pb);

#endif
