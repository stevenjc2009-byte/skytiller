// heat_relax.c - see heat_relax.h. dT/dt = (Q - A h(T) (T - Ta)) / cap, solved in closed form.
#include <math.h>
#include "heat_relax.h"

#define SIGMA 5.67e-8   // W/(m^2 K^4)

// Exact for a constant h: T = Ta + (T0 - Ta) e^-x + Q/(A h) (1 - e^-x), x = A h dt / cap.
static double lin(double T0, double ta, double Q, double hA, double cap, double dt) {
    double x = hA / cap * dt;
    double e = exp(-x), r = ta + (T0 - ta) * e;
    if (Q > 0.0) {   // this form keeps a huge Q finite (no inf - inf, no inf * 0)
        double f = -expm1(-x);
        if (f > 0.0) r += (Q / hA) * f;
    }
    return r;
}

// Antiderivative of 1 / (u^4 - 1): g(u) = 1/4 ln|(u-1)/(u+1)| - 1/2 atan(u).
static double g_of(double u) {
    return 0.25 * log(fabs((u - 1.0) / (u + 1.0))) - 0.5 * atan(u);
}

// u(t) of du/dt' = -(u^4 - 1) (time scaled by k Te^3) from u0 after s scaled time: g(u) = g(u0) - s.
static double rad_u(double u0, double s) {
    double target, lo, hi;
    int i;
    if (u0 == 1.0 || s <= 0.0) return u0;
    target = g_of(u0) - s;
    if (u0 > 1.0) { lo = 1.0; hi = u0; } else { lo = u0; hi = 1.0; }
    for (i = 0; i < 200; i++) {
        double mid = 0.5 * (lo + hi);
        if (mid <= lo || mid >= hi) break;
        // above 1 g rises with u, below 1 it falls; either way "g(mid) > target" means mid is still short of the answer
        if (g_of(mid) > target) { if (u0 > 1.0) hi = mid; else lo = mid; }
        else { if (u0 > 1.0) lo = mid; else hi = mid; }
    }
    return 0.5 * (lo + hi);
}

// Temperature where the radiation law h = sigma (T+Ta)(T^2+Ta^2) meets the floor hmin.
static double crossover(double ta, double hmin) {
    double lo = 0.0, hi;
    int i;
    if (SIGMA * ta * ta * ta >= hmin) return 0.0;
    hi = cbrt(hmin / SIGMA) + 1.0;   // sigma T^3 <= h(T): h is already past hmin here
    for (i = 0; i < 80; i++) {
        double mid = 0.5 * (lo + hi);
        if (SIGMA * (mid + ta) * (mid * mid + ta * ta) < hmin) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

// Radiation regime from T0 for dt: Te^4 = Ta^4 + Q/(A sigma); also the time to cool down to Tx.
static double te_of(double ta, double Q, double A) {
    double te4 = ta * ta * ta * ta + (Q > 0.0 ? Q / (A * SIGMA) : 0.0), te = sqrt(sqrt(te4));
    return te < 1e-3 ? 1e-3 : te;
}

double heat_relax(double T0, double ta, double Q, double A, double cap, double hmin, int rad, double dt) {
    double hA = A * hmin, Tc, Te, kr, tc, r;
    if (!(dt > 0.0)) return T0;
    if (!(Q > 0.0)) Q = 0.0;   // also NaN
    if (!rad) return lin(T0, ta, Q, hA, cap, dt);
    Tc = crossover(ta, hmin);
    if (T0 <= Tc) {
        double Teq = ta + Q / hA;
        if (Teq <= Tc) return lin(T0, ta, Q, hA, cap, dt);
        tc = log((Teq - T0) / (Teq - Tc)) * cap / hA;   // time to climb to the crossover
        if (!(tc < dt)) return lin(T0, ta, Q, hA, cap, dt);
        T0 = Tc;
        dt -= tc;
    }
    Te = te_of(ta, Q, A);
    if (!isfinite(Te)) return Te;
    kr = A * SIGMA / cap * Te * Te * Te;   // scaled rate: s = kr * t
    if (T0 > Tc && Te < Tc && T0 > Te) {   // cooling through the crossover: radiation down to Tc, then exponential
        tc = (g_of(T0 / Te) - g_of(Tc / Te)) / kr;
        if (tc < dt) return lin(Tc, ta, Q, hA, cap, dt - tc);
    }
    r = Te * rad_u(T0 / Te, kr * dt);
    return r;
}

double heat_relax_reach(double T0, double Tx, double tamb, double Q, double A, double cap, double hmin, int rad, double dt) {
    double lo = 0.0, hi = dt;
    int i;
    if (T0 >= Tx) return 0.0;
    if (heat_relax(T0, tamb, Q, A, cap, hmin, rad, dt) < Tx) return dt;
    for (i = 0; i < 100; i++) {
        double mid = 0.5 * (lo + hi);
        if (mid <= lo || mid >= hi) break;
        if (heat_relax(T0, tamb, Q, A, cap, hmin, rad, mid) < Tx) lo = mid; else hi = mid;
    }
    return hi;
}
