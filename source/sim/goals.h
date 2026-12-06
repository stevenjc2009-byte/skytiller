// goals.h - the goal list: orbit, land, flag, transmit, come home from and dock at each body, plus a
// splash down and a first climb above the air on Earth.
// Progress lives in World.goals[body] (one bit per GoalKind) so it is saved with the flight.
// Detection is event-driven (landing / splash / flag / dock hooks) plus one cheap test per world step.
// Only my own ships count (Craft.remote == 0). 16 bits per body: the save keeps kinds 8+ in a v8 block.
// Host-compilable.
#ifndef SKY_GOALS_H
#define SKY_GOALS_H

#include "world.h"

typedef enum {
    GOAL_ORBIT = 0, GOAL_LAND, GOAL_FLAG,
    GOAL_TRANSMIT,   // unmanned craft in a stable orbit with an open antenna and power
    GOAL_RETURN,     // back down on Earth after an orbit or a landing there
    GOAL_SPLASH,     // came to rest on Earth's sea
    GOAL_DOCK,       // docked while near this body
    GOAL_ALT,        // first time above Earth's air
    GOAL_DRIVE,      // drove DRIVE_GOAL_M on the ground with motor wheels (drive.c, NEW-8)
    GOAL_KINDS
} GoalKind;
#define GOALS_V4_MASK 7u   // the kinds a save older than v7 knows (orbit, land, flag)

// Bit mask of the kinds that can be achieved on `body` (no surface: no landing, no flag; only
// Earth has a sea and is home). 0 for a bad id.
unsigned goals_possible(int body);
// 1 if the goal is already ticked.
int goals_done(const World *w, int body, GoalKind kind);
// Ticks the goal (when it is possible there and not yet done), pushes EV_GOAL
// (part = body, size = kind) and returns 1; 0 if nothing changed.
int goals_mark(World *w, int body, GoalKind kind, int craftIdx);
// Once per world step: the active rocket in a stable orbit above atmosphere and terrain
// ticks GOAL_ORBIT for its body; any rocket of mine ticks GOAL_TRANSMIT and GOAL_ALT.
void goals_check_orbit(World *w);
// A rocket of mine came to rest: afloat = 1 on the sea, else on the ground. Ticks LAND or SPLASH, and
// on Earth RETURN for every body the craft has been to (Craft.been).
void goals_landed(World *w, int ci, int afloat);
// Multiplayer: my ship (parts of `player`) docked on the other player's craft ci and he flies now: DOCK for me
// too. 1 if it was ticked.
int goals_ride_docked(World *w, int ci, int player);
// Totals over every body: *done of *total goals.
void goals_count(const World *w, int *done, int *total);
// Short name: "ORBIT", "LAND", "FLAG", "SEND", "HOME", "SPLASH", "DOCK", "SPACE".
const char *goals_kind_name(GoalKind kind);

#endif
