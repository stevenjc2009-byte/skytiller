// hud_nums.h - the numbers and texts behind the newer flight screen readouts (up / down speed,
// thrust to weight, delta-v left, burn countdown, TOO FAST). Host-compilable.
#ifndef SKY_HUD_NUMS_H
#define SKY_HUD_NUMS_H
#include "../sim/world.h"

#define HUDN_STILL 0.5      // m/s: slower than this up or down shows no arrow

// vUp m/s, + = rising. Returns +1 up, -1 down, 0 neither (empty buf), and "12 M/S" without a sign.
int hudn_vert(double vUp, char *buf, int n);
// Full-throttle thrust of the lit engines over the craft's weight where it is now; -1 = no engine
// lit with something to burn.
double hudn_twr(const World *w, const Craft *c);
// Vacuum delta-v left in the whole rocket, m/s; -1 = no rocket engine (jets only, or none).
double hudn_dv(const Craft *c);
void hudn_twr_text(double twr, char *buf, int n);   // "TWR 1.52", "TWR ---"
void hudn_dv_text(double dv, char *buf, int n);     // "DV 3400 M/S", "DV ---"
// s until the engine should be lit for a node at time t (burnTime: s at full throttle, may be
// infinite when there is not enough delta-v).
double hudn_burn_wait(double t, double burnTime, double now);
// wait: s until the engine should be lit (<= 0: now); left: m/s still to burn.
void hudn_burn_text(double wait, double left, char *buf, int n);   // "BURN IN 1M 05S", "BURN NOW 12 M/S"

#endif
