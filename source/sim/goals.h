// goals.h - the goal list: reach a stable orbit, land, and plant a flag on each body.
// Progress lives in World.goals[body] (one bit per GoalKind) so it is saved with the flight.
// Detection is event-driven (landing / flag hooks) plus one cheap orbit test per world step.
// Host-compilable.
#ifndef SKY_GOALS_H
#define SKY_GOALS_H

#include "world.h"

typedef enum { GOAL_ORBIT = 0, GOAL_LAND, GOAL_FLAG, GOAL_KINDS } GoalKind;

// Bit mask of the kinds that can be achieved on `body` (the Sun and Jupiter have no
// surface: orbit only). 0 for a bad id.
unsigned goals_possible(int body);
// 1 if the goal is already ticked.
int goals_done(const World *w, int body, GoalKind kind);
// Ticks the goal (when it is possible there and not yet done), pushes EV_GOAL
// (part = body, size = kind) and returns 1; 0 if nothing changed.
int goals_mark(World *w, int body, GoalKind kind, int craftIdx);
// Once per world step: the active rocket in a stable orbit above atmosphere and terrain
// ticks GOAL_ORBIT for its body.
void goals_check_orbit(World *w);
// Totals over every body: *done of *total goals.
void goals_count(const World *w, int *done, int *total);
// Short name: "ORBIT", "LAND", "FLAG".
const char *goals_kind_name(GoalKind kind);

#endif
