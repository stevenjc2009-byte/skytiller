// heat_relax.h - exact temperature update of one part over a time step (no Euler, any dt).
#ifndef SKY_HEAT_RELAX_H
#define SKY_HEAT_RELAX_H

// Heat balance cap * dT/dt = Q - A * h(T) * (T - tamb), with the source Q (W) held constant over
// the step and h(T) = hmin (W/m^2 K), or, when rad != 0, max(hmin, sigma (T+tamb)(T^2+tamb^2)): the
// radiation law near the Sun. Returns the temperature (K) after dt seconds, in closed form:
//   rad == 0: exponential (exact),
//   rad != 0: exponential below the crossover temperature, the implicit solution of
//             dT/dt = -k (T^4 - Te^4) above it (solved by bisection on a monotone function).
// Both are unconditionally stable and split-invariant: relaxing 60 x 1 s gives the same T as 1 x 60 s
// (up to rounding), for any dt up to 1e300. dt <= 0 returns T0. Never NaN for finite inputs.
double heat_relax(double T0, double tamb, double Q, double A, double cap, double hmin, int rad, double dt);

// Time (s) in 0..dt at which the part first reaches temperature Tx under the same constant source
// (Tx must lie between T0 and the value at dt; returns dt when it never gets there, 0 when T0 >= Tx).
double heat_relax_reach(double T0, double Tx, double tamb, double Q, double A, double cap, double hmin, int rad, double dt);

#endif
