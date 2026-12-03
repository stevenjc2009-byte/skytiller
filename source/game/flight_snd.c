// flight_snd.c - the sounds of a flight: engines, staging, explosions, parachutes, touchdown,
// docking, the low fuel beep. Called once per world step; which sound and how loud is in
// flight_snd_logic.c, playing it in platform/audio.c.
#include "flight.h"
#include "flight_snd_logic.h"
#include "hud_bottom_int.h"
#include "../platform/audio.h"
#include "../sim/atmo.h"
#include "../sim/bodies.h"

#define FUEL_EVERY 15   // steps between two looks at the fuel

static FlightSndMem s_mem;
static int s_serial, s_count;

void flight_snd_step(const World *w) {
    FlightSnd s;
    FlightEar ear = { 0, { 0.0, 0.0 }, 0.0f };
    int own = flight_cam_index();
    if (audio_why_not()) return;
    if (s_serial != w->serial) {   // another world: nothing carries over
        s_serial = w->serial;
        s_mem = (FlightSndMem){ 0 };
    }
    if (own >= 0) {
        ear.body = w->crafts[own].soi;
        ear.rel = v2d_sub(w->crafts[own].pos, body_pos(ear.body, w->time));
    } else if (g_fl.camSoi1 > 0) {   // everything lost: heard from where the view is held
        ear.body = g_fl.camSoi1 - 1;
        ear.rel = g_fl.camRel;
    } else return;
    ear.air = (float)atmo_pressure_frac(ear.body, v2d_len(ear.rel) - g_bodies[ear.body].radius);
    flight_snd_collect(w, &ear, own, g_fl.stagedFlag, &s_mem, &s);
    g_fl.stagedFlag = 0;
    for (int i = 0; i < SND_FX_COUNT; i++)
        if (s.gain[i] > 0.0f) audio_play(i, s.gain[i]);
    audio_engine(s.engGain, s.engRate);
    if (own >= 0 && own == w->active && ++s_count >= FUEL_EVERY) {
        s_count = 0;
        if (snd_fuel_step(&s_mem.fuel, w->crafts[own].uid, hud_fuel_frac(&w->crafts[own]))) audio_play(SND_BEEP, 1.0f);
    }
}
