// bodies.c - solar system data and analytic (on-rails) body positions.
// Scale: radii and orbit radii = real / 20. GM = real surface g * radius^2.
// SOI = a * (m/M)^0.4, clamped to >= 3 * radius (Phobos/Deimos would otherwise
// have an SOI smaller than the body itself). The SOI literals below were
// computed from that formula (tests/test_bodies.c re-checks them).
#include "bodies.h"
#include <stdint.h>
#include <string.h>

#define GMOF(g, r) ((g) * (r) * (r))

#define R_SUN      34.8e6
#define R_MERCURY  121985.0
#define R_VENUS    302590.0
#define R_EARTH    318550.0
#define R_MOON     86870.0
#define R_MARS     169475.0
#define R_PHOBOS   563.5
#define R_DEIMOS   310.0
#define R_JUPITER  3495550.0
#define R_IO       91080.0
#define R_EUROPA   78040.0
#define R_GANYMEDE 131705.0
#define R_CALLISTO 120515.0
#define R_SATURN   2911600.0
#define R_TITAN    128735.0
#define R_CERES    23485.0
#define R_VESTA    13135.0
#define R_EROS     421.0

#define C(r, g, b) { r, g, b }

// Field order: name, parent, radius, gm, orbitRadius, phase0, soi,
//   atmoHeight, rho0, scaleH, hasSurface, terrainAmp, craterAmt, seed,
//   surface, rock, deep, skyLow, skyHigh, mapColor
const Body g_bodies[BODY_COUNT] = {
    { "Sun", -1, R_SUN, GMOF(274.0, R_SUN), 0.0, 0.0, 1e300,
      0.0, 0.0, 1.0, 0, 0.0, 0.0, 0x5017u,
      C(255, 236, 170), C(255, 200, 90), C(255, 150, 40),
      C(0, 0, 0), C(0, 0, 0), C(255, 244, 200) },
    { "Mercury", BODY_SUN, R_MERCURY, GMOF(3.70, R_MERCURY), 2.8955e9, 2.0, 5619346.12,
      0.0, 0.0, 1.0, 1, 1500.0, 0.8, 0x3e7c01u,
      C(150, 140, 132), C(112, 104, 98), C(72, 66, 62),
      C(0, 0, 0), C(0, 0, 0), C(160, 150, 140) },
    { "Venus", BODY_SUN, R_VENUS, GMOF(8.87, R_VENUS), 5.4105e9, 5.33, 30812496.42,
      45000.0, 8.0, 6000.0, 1, 1000.0, 0.0, 0x7e4a52u,
      C(196, 150, 84), C(150, 108, 60), C(104, 72, 42),
      C(226, 186, 110), C(120, 90, 50), C(230, 200, 130) },
    { "Earth", BODY_SUN, R_EARTH, GMOF(9.81, R_EARTH), 7.48e9, 0.0, 46211244.88,
      30000.0, 1.225, 4400.0, 1, 1200.0, 0.0, 0xea271u,
      C(88, 138, 62), C(128, 100, 70), C(86, 66, 50),
      C(120, 176, 236), C(14, 24, 60), C(70, 130, 210) },
    { "Moon", BODY_EARTH, R_MOON, GMOF(1.62, R_MOON), 1.922e7, 2.3, 3307086.511,
      0.0, 0.0, 1.0, 1, 1500.0, 0.9, 0x300a1u,
      C(170, 170, 168), C(126, 126, 124), C(86, 86, 86),
      C(0, 0, 0), C(0, 0, 0), C(190, 190, 186) },
    { "Mars", BODY_SUN, R_MARS, GMOF(3.72, R_MARS), 1.1397e10, 0.77, 28835575.14,
      15000.0, 0.02, 3000.0, 1, 2500.0, 0.25, 0x3a125u,
      C(184, 92, 52), C(140, 66, 40), C(96, 46, 30),
      C(210, 160, 120), C(40, 24, 30), C(200, 100, 60) },
    { "Phobos", BODY_MARS, R_PHOBOS, GMOF(0.0057, R_PHOBOS), 468800.0, 0.5, 1690.5,
      0.0, 0.0, 1.0, 1, 60.0, 0.6, 0xf0b05u,
      C(120, 106, 96), C(92, 82, 74), C(64, 58, 52),
      C(0, 0, 0), C(0, 0, 0), C(130, 116, 104) },
    { "Deimos", BODY_MARS, R_DEIMOS, GMOF(0.003, R_DEIMOS), 1173150.0, 3.6, 930.0,
      0.0, 0.0, 1.0, 1, 40.0, 0.5, 0xde1305u,
      C(150, 136, 120), C(116, 104, 92), C(80, 72, 64),
      C(0, 0, 0), C(0, 0, 0), C(160, 146, 130) },
    { "Jupiter", BODY_SUN, R_JUPITER, GMOF(24.79, R_JUPITER), 3.8925e10, 1.69, 2368034507.0,
      120000.0, 2.0, 9000.0, 0, 0.0, 0.0, 0x10b17u,
      C(206, 170, 128), C(170, 120, 84), C(120, 80, 56),
      C(214, 180, 140), C(40, 30, 30), C(210, 176, 134) },
    { "Io", BODY_JUPITER, R_IO, GMOF(1.796, R_IO), 2.1085e7, 0.0, 398759.9476,
      0.0, 0.0, 1.0, 1, 1200.0, 0.15, 0x10u,
      C(226, 208, 84), C(196, 150, 50), C(140, 90, 40),
      C(0, 0, 0), C(0, 0, 0), C(232, 214, 96) },
    { "Europa", BODY_JUPITER, R_EUROPA, GMOF(1.315, R_EUROPA), 3.3552e7, 1.9, 495016.2972,
      0.0, 0.0, 1.0, 1, 400.0, 0.1, 0xe0e0u,
      C(230, 236, 244), C(176, 150, 128), C(120, 140, 170),
      C(0, 0, 0), C(0, 0, 0), C(222, 228, 238) },
    { "Ganymede", BODY_JUPITER, R_GANYMEDE, GMOF(1.428, R_GANYMEDE), 5.3521e7, 4.0, 1240435.786,
      0.0, 0.0, 1.0, 1, 1200.0, 0.5, 0x6a11u,
      C(150, 138, 122), C(112, 102, 92), C(76, 70, 64),
      C(0, 0, 0), C(0, 0, 0), C(156, 144, 128) },
    { "Callisto", BODY_JUPITER, R_CALLISTO, GMOF(1.235, R_CALLISTO), 9.4135e7, 5.2, 1917466.426,
      0.0, 0.0, 1.0, 1, 1500.0, 1.0, 0xca11u,
      C(92, 84, 76), C(66, 60, 54), C(44, 40, 36),
      C(0, 0, 0), C(0, 0, 0), C(100, 92, 84) },
    { "Saturn", BODY_SUN, R_SATURN, GMOF(10.44, R_SATURN), 7.1675e10, 4.1, 2665567284.0,
      120000.0, 1.2, 12000.0, 0, 0.0, 0.0, 0x5a7u,
      C(222, 198, 148), C(186, 156, 108), C(132, 104, 72),
      C(226, 202, 152), C(44, 37, 30), C(222, 200, 150) },
    { "Titan", BODY_SATURN, R_TITAN, GMOF(1.352, R_TITAN), 6.10935e7, 2.6, 2225140.43,
      60000.0, 5.4, 8000.0, 1, 900.0, 0.0, 0x717a2u,
      C(150, 106, 56), C(110, 76, 42), C(70, 48, 30),
      C(220, 148, 60), C(78, 46, 24), C(212, 158, 78) },
    // Asteroids (ASK-A1): small, airless, land-on-able. Ceres and Vesta in the main belt, Eros just
    // inside Mars's orbit (real mean distances / 20, circular).
    { "Ceres", BODY_SUN, R_CERES, GMOF(0.28, R_CERES), 2.0697e10, 0.2, 3828595.138,
      0.0, 0.0, 1.0, 1, 800.0, 0.8, 0xce4e5u,
      C(104, 100, 96), C(78, 74, 70), C(54, 52, 50),
      C(0, 0, 0), C(0, 0, 0), C(112, 108, 104) },
    { "Vesta", BODY_SUN, R_VESTA, GMOF(0.25, R_VESTA), 1.7667e10, 2.9, 1962091.489,
      0.0, 0.0, 1.0, 1, 1200.0, 0.7, 0x4e57au,
      C(158, 150, 138), C(120, 112, 102), C(84, 78, 72),
      C(0, 0, 0), C(0, 0, 0), C(166, 158, 146) },
    { "Eros", BODY_SUN, R_EROS, GMOF(0.0059, R_EROS), 1.0906e10, 4.4, 17261.09546,
      0.0, 0.0, 1.0, 1, 40.0, 0.5, 0xe2051u,
      C(170, 140, 100), C(130, 106, 76), C(90, 74, 54),
      C(0, 0, 0), C(0, 0, 0), C(178, 148, 108) },
};

void bodies_init(void) {
    // All derived data is precomputed into g_bodies (it is const). Nothing to do.
}

static double s_meanMotion[BODY_COUNT]; // rad/s, filled once (g_bodies is const)
static int s_mmReady;

static double mean_motion(int id) {
    if (!s_mmReady) {
        int i;
        for (i = 0; i < BODY_COUNT; i++) {
            const Body *b = &g_bodies[i];
            s_meanMotion[i] = (b->parent < 0 || b->orbitRadius <= 0.0)
                ? 0.0
                : sqrt(g_bodies[b->parent].gm / (b->orbitRadius * b->orbitRadius * b->orbitRadius));
        }
        s_mmReady = 1;
    }
    return s_meanMotion[id];
}

// One answer per body, kept while t is bit-for-bit the same (a frame asks for all 18 positions at one
// t several times). The value stored is what the walk below returns, so a hit is identical to a miss.
static struct { uint64_t tbits; Vec2d p; int ok; } s_posCache[BODY_COUNT];

Vec2d body_pos(int id, double t) {
    Vec2d p = v2d(0.0, 0.0);
    uint64_t tb;
    int id0 = id;
    if (id0 <= 0 || id0 >= BODY_COUNT) return p;
    memcpy(&tb, &t, sizeof tb);
    if (s_posCache[id0].ok && s_posCache[id0].tbits == tb) return s_posCache[id0].p;
    while (id > 0 && id < BODY_COUNT) {
        const Body *b = &g_bodies[id];
        double ang = b->phase0 + mean_motion(id) * t;
        p.x += b->orbitRadius * cos(ang);
        p.y += b->orbitRadius * sin(ang);
        id = b->parent;
    }
    s_posCache[id0].tbits = tb;
    s_posCache[id0].p = p;
    s_posCache[id0].ok = 1;
    return p;
}

Vec2d body_vel(int id, double t) {
    Vec2d v = v2d(0.0, 0.0);
    while (id > 0 && id < BODY_COUNT) {
        const Body *b = &g_bodies[id];
        double n = mean_motion(id);
        double ang = b->phase0 + n * t;
        double s = b->orbitRadius * n;
        v.x -= s * sin(ang);
        v.y += s * cos(ang);
        id = b->parent;
    }
    return v;
}

double body_period(int id) {
    double n;
    if (id <= 0 || id >= BODY_COUNT) return 0.0;
    n = mean_motion(id);
    return n > 0.0 ? SKY_TAU / n : 0.0;
}

int body_soi_at(Vec2d p, double t) {
    int cur = BODY_SUN;
    for (;;) {
        int i, next = -1;
        Vec2d cp = body_pos(cur, t);
        for (i = 1; i < BODY_COUNT; i++) {
            Vec2d d;
            if (g_bodies[i].parent != cur) continue;
            d = v2d_sub(p, v2d_add(cp, v2d_rot(v2d(g_bodies[i].orbitRadius, 0.0),
                                               g_bodies[i].phase0 + mean_motion(i) * t)));
            if (v2d_len2(d) < g_bodies[i].soi * g_bodies[i].soi) { next = i; break; }
        }
        if (next < 0) return cur;
        cur = next;
    }
}

double body_surface_g(int id) {
    if (id < 0 || id >= BODY_COUNT) return 0.0;
    return g_bodies[id].gm / (g_bodies[id].radius * g_bodies[id].radius);
}
