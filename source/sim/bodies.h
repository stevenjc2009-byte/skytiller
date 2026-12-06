// bodies.h - the solar system: static data + analytic (on-rails) positions.
// Host-compilable (no libctru).
#ifndef SKY_BODIES_H
#define SKY_BODIES_H

#include <stdint.h>
#include "../core/vec.h"

typedef enum {
    BODY_SUN = 0, BODY_MERCURY, BODY_VENUS, BODY_EARTH, BODY_MOON,
    BODY_MARS, BODY_PHOBOS, BODY_DEIMOS, BODY_JUPITER,
    BODY_IO, BODY_EUROPA, BODY_GANYMEDE, BODY_CALLISTO,
    BODY_SATURN, BODY_TITAN,   // new bodies go at the END: saves and the net store these numbers
    BODY_CERES, BODY_VESTA, BODY_EROS,   // asteroids (ASK-A1), round the Sun
    BODY_COUNT
} BodyId;

typedef struct { uint8_t r, g, b; } Rgb8;

typedef struct {
    const char *name;
    int parent;            // -1 for the Sun
    double radius;         // m (mean surface radius, terrain adds to it)
    double gm;             // m^3/s^2
    double orbitRadius;    // m, circular orbit around parent (0 for Sun)
    double phase0;         // rad, orbital angle at t = 0
    double soi;            // m, sphere of influence radius (huge for the Sun)
    // atmosphere (atmoHeight 0 => none)
    double atmoHeight;     // m above radius where density is cut to 0
    double rho0;           // kg/m^3 at radius
    double scaleH;         // m
    // surface
    int hasSurface;        // 0 => gas giant / star: crossing radius destroys craft
    double terrainAmp;     // m, peak-to-peak scale of hills
    double craterAmt;      // 0..1, crater density/depth (airless bodies)
    uint32_t seed;
    Rgb8 surface, rock, deep;      // top soil, mid, deep ground
    Rgb8 skyLow, skyHigh;          // sky colour at surface / top of atmosphere
    Rgb8 mapColor;                 // disc colour in map view
} Body;

extern const Body g_bodies[BODY_COUNT];

// Fill derived fields (soi) - call once at boot. Idempotent.
void bodies_init(void);

// Position / velocity of a body in the Sun-centred world frame at time t (s).
Vec2d body_pos(int id, double t);
Vec2d body_vel(int id, double t);

// Orbital period around parent (s). 0 for the Sun.
double body_period(int id);

// Which body's SOI contains world point p at time t (deepest child wins).
int body_soi_at(Vec2d p, double t);

// Surface gravity magnitude (m/s^2) at the mean radius.
double body_surface_g(int id);

#endif
