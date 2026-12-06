// drive.h - rover motor wheels (NEW-7) and the DRIVE goal (NEW-8). A motor wheel is a PK_WHEEL with
// PartDef.driveF > 0: on the ground it pushes along the ground while the player drives (Craft.driveInput),
// using -ecRate EC/s each at full drive. No charge, or its brakes on (PS_DEPLOYED): no push.
// Host-compilable.
#ifndef SKY_DRIVE_H
#define SKY_DRIVE_H

#include "world.h"

#define DRIVE_VTOP 8.0       // m/s along the ground: the motor gives no more push at this speed
#define DRIVE_FADE 2.0       // m/s: the push fades out over the last this much below DRIVE_VTOP
#define DRIVE_GRIP 0.3       // a motor pushes with at most this share of the weight on its tyre: no wheelies
#define DRIVE_GOAL_M 1000.0  // m driven on one body for its DRIVE goal

// 1 if p is a motor wheel that is not broken.
int drive_motor(const Part *p);
// 1 if the craft has a motor wheel that is not broken.
int drive_has_motor(const Craft *c);
// The drive this step, -1..1 (+1 = to the right of the ground's up, like EVA walking): the player's
// input, 0 with no motor wheel or no charge. Physics keeps it in Craft.driveNow for the contacts.
float drive_amount(const Craft *c);
// 1 if the circle pad drives this craft now: a motor wheel touched the ground in the last step.
int drive_on_ground(const Craft *c);
// Push (N) of motor wheel p along "right" of the ground, the craft going vRight m/s that way.
// Full push up to DRIVE_FADE below DRIVE_VTOP, none at it, holding back past it (downhill);
// pushing against the way it goes: full push.
double drive_push(const Craft *c, const Part *p, double vRight);
// After the physics step of craft ci: touch = motor tyres on the ground in it, v = its speed over the
// ground body (m/s). Uses the charge, counts the way driven and ticks GOAL_DRIVE at DRIVE_GOAL_M.
void drive_after_step(World *w, int ci, int touch, Vec2d v, double dt);

#endif
