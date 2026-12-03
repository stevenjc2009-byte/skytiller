// tutor_step.h - the guided first flight (GAME-1): which step the player is at. Looks at the
// flight only and changes nothing, so it can never get stuck: every frame the step is worked out
// anew from what the rocket is doing. Drawing and buttons: tutorial.c. Host-compilable.
#ifndef SKY_TUTOR_STEP_H
#define SKY_TUTOR_STEP_H

#include "../sim/world.h"

#define TUTOR_NAME "STARTER ROCKET"
#define TUTOR_AP 50000.0      // m: engine off when the orbit's top is this high
#define TUTOR_PE 12000.0      // m: coming home, engine off when the orbit's bottom is this low
#define TUTOR_LINES 4
#define TUTOR_LINE_LEN 20     // characters that fit in the panel, + the 0

// The rocket the tutorial flies. One place to change it: capsule with chute and heat shield on
// top of two stages that reach Earth orbit. Returns 0, -1 if the parts do not fit.
int tutor_rocket(Craft *bp);

typedef enum {
    TS_HIDDEN = 0,   // nothing to say right now (the ship is gone, another body)
    TS_OTHER,        // flying something else (astronaut, another ship)
    TS_THROTTLE, TS_LAUNCH, TS_CLIMB, TS_TURN, TS_THROTTLE_UP, TS_NEXT_STAGE, TS_CUT, TS_PROGRADE, TS_WARP,
    TS_COAST, TS_WARP_DOWN, TS_BURN_THR, TS_BURN,
    TS_ORBIT, TS_RETRO, TS_DOWN_THR, TS_DOWN, TS_DROP, TS_SHIELD, TS_FALL_WARP, TS_FALL, TS_CHUTE, TS_CHUTE_WAIT, TS_FLOAT,
    TS_DONE, TS_STUCK,
    TS_COUNT
} TutorStep;

typedef enum { TA_NONE = 0, TA_SLIDER_UP, TA_SLIDER_DOWN, TA_STAGE, TA_PROGRADE, TA_RETRO, TA_WARP_UP, TA_WARP_DOWN,
               TA_PAD_RIGHT, TA_PAD_LEFT } TutorArrow;

typedef enum { TP_UP = 0, TP_ORBIT, TP_DOWN, TP_END } TutorPhase;

typedef struct {
    int on;             // 0 = no tutorial running
    int uid;            // the starter rocket
    TutorPhase phase;
    int coast, burn;    // on the way up: engine was cut / the burn at the top has begun
    int inOrbit;        // reached orbit on this flight
    int dry;            // the fuel ran out on the way up
    float t;            // s in TS_ORBIT / TS_DONE
    TutorStep step;
    TutorArrow arrow;
    double lastTime;    // world time at the last update (going back = a quickload)
    double tilt, want;  // TS_TURN: degrees to the right of straight up, now and wanted
} Tutor;

void tutor_start(Tutor *t, const World *w);      // the active craft is the starter rocket on the pad
void tutor_update(Tutor *t, const World *w, float dt);
// Title and lines of the panel for the step t is at. Returns the number of lines (0 = draw nothing).
int tutor_text(const Tutor *t, const char **title, char line[TUTOR_LINES][TUTOR_LINE_LEN]);

#endif
