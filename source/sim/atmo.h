// atmo.h - atmosphere model. Host-compilable.
#ifndef SKY_ATMO_H
#define SKY_ATMO_H

// Air density (kg/m^3) at altitude h (m above mean radius) of body. 0 above atmoHeight.
double atmo_density(int body, double h);

// Pressure fraction 0..1 relative to sea level (used to blend engine Isp and flame shape).
double atmo_pressure_frac(int body, double h);

// Sky colour blend factor 0 (surface colour) .. 1 (space) for rendering.
float atmo_sky_t(int body, double h);

#endif
