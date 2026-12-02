// transfer_int.h - internals shared by transfer*.c and autopilot*.c (not for UI code).
#ifndef SKY_TRANSFER_INT_H
#define SKY_TRANSFER_INT_H

#include "transfer.h"

// Prediction of where an orbit leads for one leg.
typedef struct {
    int valid;        // 0 = never gets there (no SOI exit, no reach of the target orbit)
    int inside;       // 1 = enters the target SOI (CHILD/SIBLING); PARENT: always 1 when valid
    double s;         // CHILD/SIBLING: signed periapsis at the target if inside, else signed
                      // closest distance (+ = passes counter-clockwise); PARENT: parent periapsis
    double tEnter;    // SOI entry (CHILD/SIBLING) / exit time (PARENT)
    double tPeri;     // periapsis time at the target (PARENT: around the parent)
    double rp;        // periapsis radius at the target / parent
    double vEnter;    // speed relative to the target at SOI entry (PARENT: at exit, parent frame)
    double tArr;      // time the craft reaches the target's orbit radius
    double dtheta;    // target angle minus craft angle at tArr (wrapped), rad
} TrPredict;

typedef TransferLeg TrLeg;

void tr_leg_setup(TrLeg *L, int kind, int src, int tgt, const Orbit *o0);
// Orbit after an impulse dv (SOI-relative vector) at time t on o0. Returns 0 if degenerate.
int tr_after_burn(const Orbit *o0, double t, Vec2d dv, Orbit *o1);
// Leaving the SOI of o1->body: parent-frame orbit o2 at exit time *te. Returns 0 if never.
int tr_exit(const Orbit *o1, double t1, Orbit *o2, double *te);
// Prediction for the leg from orbit o1 (valid from t1).
void tr_predict(const TrLeg *L, const Orbit *o1, double t1, TrPredict *pr);
// Prograde (dirSign) impulse at tb that just reaches the leg goal. Returns the dv (m/s)
// and the resulting orbit, or -1 when no dv up to L->dvMax reaches it.
double tr_solve_dv(const TrLeg *L, const Orbit *o0, double tb, Orbit *o1);
// Unit vector along the velocity on o at t (dirSign applied) and its craft heading.
Vec2d tr_burn_dir(const Orbit *o, double t, int dirSign, double *heading);
// Capture delta-v at the target periapsis rp to a circular orbit there.
double tr_capture_dv(int body, double rp, double vEnter, double rEnter);
// Days/hours/minutes text for a duration ("2D 4H", "3H 10M", "4M 05S").
void tr_fmt_time(char *out, int len, double sec);

#endif
