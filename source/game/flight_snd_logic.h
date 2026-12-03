// flight_snd_logic.h - which flight sounds one step makes, and how loud (no 3DS code, host-tested).
// flight_snd.c feeds it and plays what comes back.
#ifndef SKY_FLIGHT_SND_LOGIC_H
#define SKY_FLIGHT_SND_LOGIC_H

#include "../core/snd_logic.h"
#include "../sim/world.h"

typedef struct {
    float gain[SND_FX_COUNT];   // 0 = not played this step
    float engGain, engRate;     // engine loop
} FlightSnd;

// What the sounds remember from the step before.
typedef struct {
    int uid;         // craft the touchdown watch is on (0 = none)
    int touching;
    float down;      // speed towards the ground (m/s)
    SndFuel fuel;
} FlightSndMem;

#define FSND_BIG 4.0f      // m: an explosion this size is a big one
#define FSND_BIG_N 3       // and so are this many in one step

// Where the sound is heard: body + position from its middle, and how much air there is (0..1).
typedef struct {
    int body;
    Vec2d rel;
    float air;
} FlightEar;

// The world has just been stepped. `own` = the craft watched (-1 none), staged = a stage fired.
void flight_snd_collect(const World *w, const FlightEar *ear, int own, int staged, FlightSndMem *mem, FlightSnd *out);

#endif
