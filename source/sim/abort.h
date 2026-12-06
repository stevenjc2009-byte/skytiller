// abort.h - ABORT (FLY-3): the pod is fired away from a failing rocket through the separator that
// holds it (a decoupler below it, or a side separator beside it). Host-compilable.
#ifndef SKY_ABORT_H
#define SKY_ABORT_H

#include "world.h"

#define ABORT_KICK 30.0           // m/s the pod gets, mostly along its nose, partly to the side
#define ABORT_IMPULSE 150.0e3     // N s at most: a heavy top half is kicked more gently
#define ABORT_SIDE 0.45           // rad between the nose and the kick

// Why ABORT can do nothing now (plain words for the player), or NULL when it can.
const char *abort_why(const Craft *c);
// Fire it: the nearest separator lets go, what stays behind cuts its throttle, unlit boosters on the
// pod's side light, every chute there is armed (it opens by itself once the pod falls slowly enough).
// Returns the craft index that now holds the pod, or -1 (nothing done).
int abort_fire(World *w, int ci);
// The boosters ABORT lit (kept in their state as PS_ARMED) let go once burnt out, with whatever hangs
// on them. One that carries a pod, or the last parachute, stays. world.c calls this every physics step.
void abort_drop_spent(World *w, int ci);

#endif
