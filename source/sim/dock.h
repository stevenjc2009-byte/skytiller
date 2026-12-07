// dock.h - docking ports (GAME-3): two crafts whose free ports meet slowly and face to face
// become ONE craft; undocking splits them again; crew move between the pods of a craft.
// Host-compilable.
//
// A port's docking face is its free stack node (top first, else bottom); a port that is
// already docked (Part.dockWith) is not free. The joined craft keeps the active craft's frame:
// the other craft's parts are copied in, turned 180 deg (Part.inv) when the two ports met
// nose to nose. Mass, centre of mass and inertia are recomputed; linear and angular momentum
// are conserved. Engines do not draw fuel across a docked pair (sim_label mode 1 ignores the link);
// the player can move fuel over it (dock_fuel.h).
#ifndef SKY_DOCK_H
#define SKY_DOCK_H

#include "world.h"

#define DOCK_DIST 0.5        // m: largest gap between the two faces along the port axis
#define DOCK_LATERAL 0.25    // m: largest sideways offset of the two port centres
#define DOCK_COS 0.9659      // cos(15 deg): the faces must point at each other this closely
#define DOCK_SPEED 1.0       // m/s: largest relative speed of the two faces
#define DOCK_PUSH 0.4        // m/s: separation speed an undock gives the two crafts
#define DOCK_LOCK_S 3.0f     // s after an undock before either craft may dock again
#define DOCK_RANGE 2000.0    // m: rendezvous readout range (HUD)
#define DOCK_BUBBLE 200.0    // m: a craft with a free port this close to the active one stays
                             // in physics (not on rails), so both drift the same way

// Docking face of port i in the craft frame: centre point and outward unit normal (+-y).
// Returns 0 if part i is not a free docking port.
int dock_face(const Craft *c, int i, Vec2f *pt, Vec2f *n);
// 1 if port i hangs under a stack (only its top node is used): its face points down, so the
// art (face at the image top) is drawn turned 180 deg.
int dock_face_down(const Craft *c, int i);
// 1 if part i of c is a docking port joined to another port.
int dock_is_docked(const Craft *c, int i);
// Number of docked port pairs in the craft.
int dock_pairs(const Craft *c);

// Check the active craft against every other craft and dock the first pair of free ports
// that meet the limits above. Called by phys_tick. Returns the index of the craft that was
// absorbed (now dead), -1 if nothing docked.
int dock_check(World *w);
// 1 if craft i (not the active one) should be stepped by physics instead of rails: it and the
// active craft both have a free port and are within DOCK_BUBBLE. A conic on rails and the
// physics integrator differ by about 0.07 m/s, which would slide the ports apart sideways.
int dock_keep_physics(const World *w, int i);
// Join craft b into craft a at ports pa (of a) and pb (of b) without checking the limits
// (dock_check has done that). Returns 1 on success, 0 if the parts do not fit (CRAFT_MAX_PARTS).
int dock_merge(World *w, int a, int pa, int b, int pb);
// Undock port `port` of craft ci (-1 = the first docked port): the pair lets go, the craft
// splits in two (world_split) and the halves drift apart at DOCK_PUSH. Returns the index of
// the craft the far half became, -1 if nothing was docked / nothing came apart, DOCK_NO_ROOM if the
// world has no slot for the far half (nothing is changed then: the pair stays docked).
int world_undock(World *w, int ci, int port);
#define DOCK_NO_ROOM (-2)
// Repair the dock links of a craft that was loaded from a save: a link must join two docking ports
// that point at each other (never itself). A bad link is cleared; the craft is then marked for a
// split, because it may have been held together by that link alone. Returns the links cleared.
int dock_fix_links(Craft *c);

// ---- crew per pod (dock_crew.c) ----
// Make the pods' Part.seated add up to c->crew (fill free seats in part order, trim from
// the last pods). Craft.crew is the authority; seated is just where they sit.
void crew_sync(Craft *c);
// Crew in pod i (after crew_sync).
int crew_in_pod(const Craft *c, int i);
// Move one crew member out of pod `from` (-1 or empty: the first occupied pod) into the next
// pod with a free seat. Returns the destination pod index, -1 if no move was possible.
int world_crew_transfer(World *w, int ci, int from);
// Pod an astronaut leaves from: `part` if it holds crew, else the first occupied pod (-1 none).
int crew_exit_pod(Craft *c, int part);
// Seat one more crew member, in pod `part` if it has a free seat, else the first free seat.
void crew_seat_add(Craft *c, int part);

#endif
