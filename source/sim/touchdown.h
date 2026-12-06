// touchdown.h - the TOO FAST warning: will the flown rocket hit the ground (or sea) harder than
// the part that touches first can take? Host-compilable.
#ifndef SKY_TOUCHDOWN_H
#define SKY_TOUCHDOWN_H

#include "world.h"

#define TD_BRAKE 0.85      // warn once braking with this share of the engines' spare power would not save it
#define TD_REACT 0.5       // s the player gets to react, while the engine is not pushing yet
#define TD_DEEP 3.0        // m of water that counts as sea; in shallower water the bed is what you hit
#define TD_NO_BRAKE_S 20.0 // s: with no engine able to hold it up, warn only this close to the ground
#define TD_LOOK_S 120.0    // s: how far ahead the fall is played
#define TD_EVERY 0.2       // s of game time between looks
#define TD_ON 2            // looks in a row that must agree before the warning shows ...
#define TD_OFF 3           // ... and before it goes away again

typedef struct {
    int warn;       // 1 = too fast
    double secs;    // s until touchdown, controls as they are
    double speed;   // m/s it would hit with (counted as collide.c counts a hit)
    double tol;     // m/s the first part to touch can take
} Touchdown;

// One look at craft ci. brake = the share used for the second, braking run (TD_BRAKE).
void touchdown_check(const World *w, int ci, double brake, Touchdown *out);

typedef struct {
    int on;                     // 1 = show it
    int uid, serial, count;
    double at, due;             // game time of the last look / of the next one
    Touchdown t;                // the last look that said too fast
} TouchdownWatch;

// Call every frame for the flown craft; looks every TD_EVERY seconds and holds the answer steady.
void touchdown_watch(TouchdownWatch *s, const World *w);
// Whole seconds left to show (1 or more), only while s->on.
int touchdown_secs(const TouchdownWatch *s, double now);

#endif
