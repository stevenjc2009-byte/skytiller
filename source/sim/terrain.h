// terrain.h - deterministic, wrap-around surface height for each body.
// Host-compilable.
#ifndef SKY_TERRAIN_H
#define SKY_TERRAIN_H

// Height of the ground above body radius (m) at polar angle `ang` (rad, measured
// CCW from the body's +x axis in the world frame; bodies do not rotate).
// Continuous and periodic in ang. Must be cheap: called for every part corner
// every physics step and ~100-300 times per frame for drawing.
double terrain_height(int body, double ang);

// Same as terrain_height but also returns d(height)/d(ang) via *slope (m/rad).
double terrain_height_slope(int body, double ang, double *slope);

// Ground colour shade 0..1 (0 = darker band, 1 = lighter) for visual variation
// at this angle and depth below the surface (m). Pure function, cheap.
float terrain_shade(int body, double ang, double depth);

// ---- Oceans: only Earth has a sea (a flat sea level over the noise terrain) ----
#define TERRAIN_NO_SEA (-1.0e30)
// Sea level (m above the body radius), TERRAIN_NO_SEA on a body without oceans.
double terrain_sea_level(int body);
// 1 if the sea covers the ground at angle ang (ground below sea level).
int terrain_sea_at(int body, double ang);
// What a craft meets first coming down: max(ground, sea level), m above the radius.
double terrain_surface(int body, double ang);

// The launch pad angle on Earth (flat pad 2*TERRAIN_PAD_HALFWIDTH = 80 m wide is carved into the terrain).
#define TERRAIN_PAD_ANGLE (3.14159265358979323846 * 0.5)
#define TERRAIN_PAD_HALFWIDTH 40.0
// The runway: on the side planes take off (-angle from pad 0, away from pads 1..3) the pad's flat ground
// runs on to this many metres from its centre, then blends back over the same 200 m.
#define TERRAIN_STRIP_LEN 1200.0
// How far the runway raised the ground at angle ang of Earth (m; below 0 = it cut the ground down).
// Used to move ships that older saves left standing where the runway now is.
double terrain_strip_rise(double ang);
// More pads (multiplayer only): each 600 m of arc along +angle from the one before. The flat zones (pad +
// 200 m blend each side) are 480 m wide together, so they never overlap. All four stand on dry land.
#define TERRAIN_PAD2_ARC 600.0
#define TERRAIN_MAX_PADS 4
// Pads in use (1..4, default 1). Setting it rebuilds the terrain cache; with 1 the ground is exactly
// what it was before the second pad existed. pad 0..3 index; the angle of pads 1..3 is defined even when
// they are off (but their ground is not flattened then).
void terrain_set_pads(int n);
int terrain_pads(void);
double terrain_pad_angle(int pad);
// Sites ground (launchsite.h): one flat strip from the runway to past the last of 5 berths 100 m apart.
// terrain_pads() is then 5 and terrain_pad_angle(b) the angle of berth b. terrain_set_pads() turns it off.
void terrain_set_sites(int on);
int terrain_sites(void);                  // 1 = sites ground

#endif
