// heat_ambient.c - outside temperature (K) for every body: its own air / surface, colder
// farther from the Sun, hot on the day side and cold on the night side of an airless
// body, and sun versus shadow in space. Earth keeps its old 260 K (vacuum) .. 290 K
// (sea level) so re-entry heating there is unchanged.
#include <math.h>
#include "heat.h"
#include "bodies.h"

#define SHADOW_K 0.40     // shadow / night temperature as a fraction of the sunlit space value
#define DAY_K 1.50        // airless sub-solar surface temperature / sunlit space value
#define NEAR_SURFACE_M 2000.0   // airless body: low flight blends toward the ground's temperature

// Sea-level / ground air temperature (K) of the bodies that have air.
static double surface_air_temp(int body) {
    switch (body) {
    case BODY_VENUS: return 735.0;     // runaway greenhouse
    case BODY_EARTH: return 290.0;
    case BODY_MARS: return 210.0;
    case BODY_JUPITER: return 165.0;   // cloud-top level
    case BODY_SATURN: return 134.0;    // cloud-top level
    case BODY_TITAN: return 94.0;
    default: return 0.0;
    }
}

// Sunlit vacuum temperature at heliocentric distance d: 260 K at Earth's orbit, 1/sqrt(d).
static double sunlit_space_temp(double d) {
    double ref = g_bodies[BODY_EARTH].orbitRadius;
    if (d < g_bodies[BODY_SUN].radius) d = g_bodies[BODY_SUN].radius;
    return 260.0 * sqrt(ref / d);
}

double heat_ambient(int body, Vec2d bodyPos, Vec2d craftPos, double pfrac, int orbitAvg) {
    const Body *b = &g_bodies[body];
    double dSun = body == BODY_SUN ? v2d_len(craftPos) : v2d_len(bodyPos), lit = sunlit_space_temp(dSun), space = lit, shade;
    double airT = surface_air_temp(body);
    Vec2d rel = v2d_sub(craftPos, bodyPos);
    double r = v2d_len(rel), alt = r - b->radius;
    if (body != BODY_SUN && r > 0.0) {
        double bd = v2d_len(bodyPos);
        Vec2d u = bd > 0.0 ? v2d_scale(bodyPos, -1.0 / bd) : v2d(1.0, 0.0);   // toward the Sun
        double along = v2d_dot(rel, u), cosz = along / r;
        double perp = sqrt(fabs(r * r - along * along));
        int inShadow = along < 0.0 && perp < b->radius && alt > b->atmoHeight;   // vacuum only
        if (alt <= b->atmoHeight + NEAR_SURFACE_M) orbitAvg = 0;   // too low for an orbit average
        shade = lit * SHADOW_K;
        if (orbitAvg) {   // a whole orbit or more: weight by the share spent in shadow
            double f = r > b->radius ? asin(b->radius / r) / SKY_PI : 0.5;
            space = lit * (1.0 - f) + shade * f;
        } else if (inShadow) {
            space = shade;
        }
        if (airT > 0.0) {   // air: space value high up, the air's own temperature low down
            if (pfrac < 0.0) pfrac = 0.0;
            if (pfrac > 1.0) pfrac = 1.0;
            if (pfrac > 0.0) space = lit;   // in the air: no shadow cooling
            return space + (airT - space) * pfrac;
        }
        if (b->hasSurface && alt < NEAR_SURFACE_M && !orbitAvg) {   // airless ground: day vs night
            double s = 0.5 + 2.0 * cosz, g = 1.0 - (alt > 0.0 ? alt : 0.0) / NEAR_SURFACE_M, ground;
            if (s < 0.0) s = 0.0;
            if (s > 1.0) s = 1.0;
            ground = lit * SHADOW_K + (lit * DAY_K - lit * SHADOW_K) * s;
            return space + (ground - space) * g;
        }
    }
    return space;
}
