// jet.h - air-breathing jet engines (FEAT-1): PK_ENGINE parts with PartDef.jetMach > 0.
// They burn the liquid propellant (at Isp 3000 s, so very little of it), need air and
// spool up and down. Host-compilable.
#ifndef SKY_JET_H
#define SKY_JET_H

#include "parts.h"

#define JET_SOUND 300.0       // m/s: one speed of sound for every air (no temperature model)
#define JET_MIN_P 0.03        // pressure fraction where a jet starves (~15 km up on Earth)
#define JET_SPOOL_UP 3.0f     // s from idle to full
#define JET_SPOOL_DOWN 1.5f   // s from full to idle

// Share of rated thrust the air allows at pressure fraction pfrac (0..1) and airspeed vAir
// (m/s): falls with thinner air, rises a little with ram air up to Mach 1, then falls to 0 at
// d->jetMach. 1 for a rocket engine (jetMach 0).
double jet_air_factor(const PartDef *d, double pfrac, double vAir);

// Moves a jet's spool (0..1) toward target in dt seconds; returns the new spool.
float jet_spool(float spool, float target, double dt);

#endif
