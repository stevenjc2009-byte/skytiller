// atmo.c - exponential atmosphere, rho = rho0 * exp(-h / H), faded smoothly to exactly
// 0 over the top quarter of atmoHeight (unchanged below that, so ascent and re-entry
// tuning stand). A plain cut left Earth at 0.0013 kg/m3 at 30 km, so drag and
// heating switched on in one step.
#include "atmo.h"
#include "bodies.h"

static const Body *atmo_body(int body) {
    if (body < 0 || body >= BODY_COUNT) return 0;
    if (g_bodies[body].atmoHeight <= 0.0 || g_bodies[body].rho0 <= 0.0) return 0;
    return &g_bodies[body];
}

// exp(-h/H) times a smoothstep fade from 1 at 0.75 top to 0 at the top: value and
// slope are continuous at both ends.
static double taper(const Body *b, double h) {
    double e = exp(-h / b->scaleH), u = (h - 0.75 * b->atmoHeight) / (0.25 * b->atmoHeight);
    if (u <= 0.0) return e;
    if (u >= 1.0) return 0.0;
    return e * (1.0 - u * u * (3.0 - 2.0 * u));
}

double atmo_density(int body, double h) {
    const Body *b = atmo_body(body);
    if (!b || h >= b->atmoHeight) return 0.0;
    if (h < -b->atmoHeight) h = -b->atmoHeight; // deep valleys / below datum: bounded
    return b->rho0 * taper(b, h);
}

double atmo_pressure_frac(int body, double h) {
    const Body *b = atmo_body(body);
    double f;
    if (!b || h >= b->atmoHeight) return 0.0;
    if (h <= 0.0) return 1.0;
    f = taper(b, h);
    return f > 1.0 ? 1.0 : f;
}

float atmo_sky_t(int body, double h) {
    const Body *b = atmo_body(body);
    double x;
    if (!b) return 1.0f;
    x = h / b->atmoHeight;
    if (x <= 0.0) return 0.0f;
    if (x >= 1.0) return 1.0f;
    // Rises quickly low down (air thins fastest there), then levels off toward space.
    return (float)sqrt(x);
}
