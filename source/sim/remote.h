// remote.h - crafts of other players inside my World (docs/MULTIPLAYER.md). A remote craft
// (Craft.remote = its owner's player id) is only shown here: its owner's console runs the physics,
// this file moves the copy between the owner's messages. net_sync.c fills it. With no remote craft
// and World.net.player 0 (single player) nothing here does anything. Host-compilable.
#ifndef SKY_REMOTE_H
#define SKY_REMOTE_H

#include "world.h"

#define REMOTE_SNAP 50.0        // m: a bigger error than this jumps, a smaller one is blended out
#define REMOTE_TAU 0.07         // s: blend time constant (95 % gone after 0.2 s)
#define REMOTE_MAX_GUESS 3.0    // s: how far ahead of a pose the copy is guessed with its engine thrust
#define REMOTE_CAP 12           // crafts one player may own

// One physics step of a remote craft that is not parked / on rails (called by phys_tick).
void remote_step(World *w, int ci, double t, double dt);
// The same over a rails-warp step: from world time t0 to w->time.
void remote_coast(World *w, int ci, double t0);
// 1 = craft k (mine) is within NC_BUBBLE of another player's ship: it must stay in physics.
int remote_near(const World *w, int k);

// Owner's report, taken at world time t: position / speed relative to body soi, acceleration
// without gravity. landed / rails as the owner has it.
typedef struct {
    int soi, landed, rails, splashed;
    Vec2d r, v, acc;
    double rot, angv, t;
} RemotePose;
// Returns 1 if it was used, 0 = older than the newest one, or poses are on hold (a hit was
// predicted here, Craft.netHold).
int remote_pose(World *w, int ci, const RemotePose *p);
// The predicted state of a pose at world time t (used by remote_pose and tests).
void remote_predict(const RemotePose *p, double t, Vec2d *r, Vec2d *v, double *rot);

void world_trim_mine(World *w);   // farthest debris of mine goes until my share (net.cap) is kept
int world_count_mine(const World *w);              // live crafts I own (+ the dead active slot)
int world_find_uid(const World *w, int uid);       // slot of a live craft, -1 = none
// Add / replace a craft of player `owner` (its uid is kept). Full: the farthest debris of mine goes,
// else world.net.refused++ and -1.
int world_add_remote(World *w, const Craft *c, int owner);
// Put a new craft of mine into the running world (a launch). Never replaces another player's craft.
// Returns its slot, -1 = my 12 crafts are used up. The caller makes it active.
int world_add_craft_mine(World *w, const Craft *c);
// A remote craft becomes mine where it is shown (no jump) and starts simulating.
void world_take_over(World *w, int ci);
// My craft becomes player's. If I was flying it, active points at an empty slot afterwards.
void world_give_away(World *w, int ci, int player);
// 1 = every craft of mine can follow a time jump (parked, landed still, or able to coast).
int world_can_jump(const World *w);
// Move world time to t (forward or back) along orbits. A craft of mine that cannot coast there (it
// flies in air, or thrusts) makes it return 0 with nothing done; with force it keeps its place
// relative to its body instead.
int world_jump(World *w, double t, int force);
// Everything in range and finite, links valid, uids unique? NULL = fine, else what is wrong.
const char *world_check(const World *w);

#endif
