// mnvplan.h - a list of planned burns, each on the path the one before leads to: on the orbit
// after it, inside the SOI it enters, or round the parent after it leaves. Host-compilable.
#ifndef SKY_MNVPLAN_H
#define SKY_MNVPLAN_H

#include "maneuver.h"

// Where a planned path is drawn: round body `from` + at (a body's place when it is entered).
typedef struct { int from; Vec2d at; } MnvFrame;

// Where a burn sits in the plan: the orbit it is made on, and the times it may have there.
typedef struct {
    int pass;         // the orbit is a pass at a body, entered at tIn
    double tIn, lo, hi;
    Orbit base;
    MnvFrame fr;
} MnvSeat;

// Last time a craft on o from t0 on is still on it: 1 s before it leaves the SOI or hits the
// ground, else 20 turns (open orbit of the Sun: 1e9 s).
double mnv_orbit_end(const Orbit *o, double t0);
// The seat of a burn round `body` that comes after a burn at tPrev (prediction p, drawn at fr).
// 0 = the path after that burn does not go there.
int mnv_seat(const MnvPredict *p, double tPrev, MnvFrame fr, int body, MnvSeat *s);
// A burn at time t that sat on `was` (NULL = new): its time on seat s. On a pass it keeps its
// place relative to the periapsis (the earlier burn made the craft arrive sooner or later).
double mnv_seat_time(const MnvSeat *s, const MnvSeat *was, double t);

#endif
