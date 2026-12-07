// terrain.c - deterministic wrap-around ground height per body.
// Periodic value noise in angle space: every octave has an integer number of
// cells around the body, so height(ang) == height(ang + 2*pi) exactly.
// Octave wavelengths are real metres (120 km, 20 km, 2 km, 200 m, 25 m), with a
// low "continent" octave modulating the hills (plains vs hilly regions).
// Titan has long dunes: gentle up the wind side, steep down the far side, in fields with
// flat ground between them.
// Airless bodies get craters at three cell scales (rim + bowl, C1 profile).
// Earth has an exactly flat launch pad around TERRAIN_PAD_ANGLE.
// Lookups go through a lazy tile cache (see "Height cache" below): exact noise samples
// every <= TC_SPACING m, cubic Hermite in between (height + slope at both ends).
#include <string.h>
#include "terrain.h"
#include "bodies.h"
#include "../core/mathx.h"
#include "launchsite.h"

#define T_OCT 5
#define T_CRS 3
#define PAD_BLEND 200.0
#define INV_TAU (1.0 / 6.28318530717958647692)

static const double k_octLen[T_OCT] = { 120000.0, 20000.0, 2000.0, 200.0, 25.0 };
static const double k_octAmp[T_OCT] = { 0.5, 0.3, 0.08, 0.008, 0.0015 };
static const double k_crLen[T_CRS] = { 8000.0, 1200.0, 150.0 };
static const double k_crProb[T_CRS] = { 0.55, 0.5, 0.45 };
#define CRATER_DEPTH 0.3  // bowl depth / crater radius at craterAmt 1
#define CRATER_RIM 0.25   // rim height / bowl depth
// Earth sea level: ~36 % of the ground lies below it; the pad (-255 m) stands 45 m above
// it with the nearest coast ~2 km away.
#define EARTH_SEA_LEVEL (-300.0)
// Titan's dunes: ridge to ridge (m), tallest crest (m), share of a dune that is the gentle side.
#define DUNE_LEN 460.0
#define DUNE_H 34.0
#define DUNE_RISE 0.68
#define TC_SPACING 1.0    // m: widest gap between exact cache samples
#define TC_TILE_LG 4      // 16 sample gaps per cache tile
#define TC_SLOTS_LG 8     // 256 tiles held (direct mapped): 256 * 148 B = 37 KB
#define TC_SLOTS (1 << TC_SLOTS_LG)

typedef struct {
    int on;               // has any relief at all
    int n[T_OCT];         // cells around the body per octave
    double amp[T_OCT];    // metres
    uint32_t salt[T_OCT];
    int ncr;              // crater scales in use (0 if no craters)
    int crN[T_CRS];
    double crCell[T_CRS]; // metres per crater cell
    uint32_t crThr[T_CRS]; // crater present if cell hash < threshold
    uint32_t crSalt[T_CRS];
    double crDepth;       // depth factor * craterAmt
    int duneN;            // dunes around the body (0 if none)
    uint32_t duneSalt;
    int shadeN;
    uint32_t shadeSalt;
    uint32_t tcN;         // cache samples around the body (power of two)
} TerrCfg;

static TerrCfg s_cfg[BODY_COUNT];
static int s_ready;
static double s_padH[TERRAIN_MAX_PADS], s_padDh; // raw Earth height at each pad centre (constant)
static int s_padDone[TERRAIN_MAX_PADS];
static int s_pads = 1;         // pads in use (multiplayer turns the others on)
static int s_noStrip;          // 1 = the ground as it was before the runway (terrain_strip_rise)
static int s_sites;            // 1 = sites ground (launchsite.h): one flat strip carries all the berths

static int cells_for(double circ, double len) {
    double n = floor(circ / len + 0.5);
    if (n < 3.0) n = 3.0;
    if (n > 2.0e9) n = 2.0e9;
    return (int)n;
}

static void terrain_setup(void) {
    int b, k;
    for (b = 0; b < BODY_COUNT; b++) {
        const Body *bd = &g_bodies[b];
        TerrCfg *c = &s_cfg[b];
        double circ = SKY_TAU * bd->radius;
        uint32_t seed = hash32(bd->seed + 0x51u * (uint32_t)b);
        for (k = 0; k < T_OCT; k++) {
            c->n[k] = cells_for(circ, k_octLen[k]);
            c->amp[k] = bd->terrainAmp * k_octAmp[k];
            c->salt[k] = hash32(seed + 0x9e3779b9u * (uint32_t)(k + 1));
        }
        c->ncr = (bd->hasSurface && bd->craterAmt > 0.0) ? T_CRS : 0;
        for (k = 0; k < T_CRS; k++) {
            c->crN[k] = cells_for(circ, k_crLen[k]);
            c->crCell[k] = circ / c->crN[k];
            c->crThr[k] = (uint32_t)(4294967295.0 * k_crProb[k] * (bd->craterAmt > 1.0 ? 1.0 : bd->craterAmt));
            c->crSalt[k] = hash32(seed ^ (0x85ebca6bu * (uint32_t)(k + 7)));
        }
        c->crDepth = CRATER_DEPTH * bd->craterAmt;
        c->on = bd->hasSurface && (bd->terrainAmp > 0.0 || c->ncr > 0);
        c->duneN = b == BODY_TITAN ? cells_for(circ, DUNE_LEN) : 0;
        c->duneSalt = hash32(seed ^ 0xd1u);
        c->shadeN = cells_for(circ, 3000.0);
        c->shadeSalt = hash32(seed ^ 0x27d4eb2fu);
        c->tcN = 1u << TC_TILE_LG;
        while ((double)c->tcN * TC_SPACING < circ && c->tcN < (1u << 30)) c->tcN <<= 1;
    }
    s_ready = 1;
}

// Periodic value noise at a01 in [0,1): returns value in [-1,1], *d = dv/da01.
static double vnoise(double a01, int n, uint32_t salt, double *d) {
    double u = a01 * n, f, s, v0, v1;
    int i0 = (int)u, i1;
    f = u - i0;
    if (i0 >= n) i0 -= n;
    i1 = i0 + 1 == n ? 0 : i0 + 1;
    // signed 32-bit hash -> [-1, 1) with a single int->double conversion
    v0 = (double)(int32_t)hash32((uint32_t)i0 + salt) * (1.0 / 2147483648.0);
    v1 = (double)(int32_t)hash32((uint32_t)i1 + salt) * (1.0 / 2147483648.0);
    s = smooth01(f);
    *d = (v1 - v0) * smooth01_d(f) * n;
    return v0 + (v1 - v0) * s;
}

// Crater contribution of one scale. Returns metres, *d = dh/da01.
static double crater(const TerrCfg *c, int k, double a01, double *d) {
    double u = a01 * c->crN[k], f, cen, rc, rm, x, dx, sgn, D, Hr;
    int i = (int)u;
    uint32_t h;
    *d = 0.0;
    f = u - i;
    if (i >= c->crN[k]) i -= c->crN[k];
    h = hash32((uint32_t)i + c->crSalt[k]);
    if (h >= c->crThr[k]) return 0.0;
    h = hash32(h);
    cen = 0.35 + 0.3 * (double)(h & 0xffffu) * (1.0 / 65536.0); // centre in the cell (cell units)
    rc = 0.05 + 0.10 * (double)(h >> 16) * (1.0 / 65536.0);     // radius (cell units); rim reaches 2*rc
    dx = f - cen;
    sgn = dx < 0.0 ? -1.0 : 1.0;
    x = dx * sgn / rc;
    if (x >= 2.0) return 0.0;
    rm = rc * c->crCell[k];
    D = c->crDepth * rm;
    Hr = CRATER_RIM * D;
    // d/da01 of x = sgn / rc * crN
    if (x < 1.0) {
        *d = (D + Hr) * smooth01_d(x) * sgn / rc * c->crN[k];
        return -D + (D + Hr) * smooth01(x);
    }
    *d = -Hr * smooth01_d(x - 1.0) * sgn / rc * c->crN[k];
    return Hr * (1.0 - smooth01(x - 1.0));
}

// Dune height (m) at a01, *d = dh/da01. Zero, with zero slope, at both feet of every dune and
// outside the dune fields (about 60 % of the ground).
static double dune(const TerrCfg *c, double a01, double *d) {
    double u = a01 * c->duneN, f, dv, v, w, dw, x, dx, amp, p, dp;
    int i = (int)u;
    *d = 0.0;
    v = (vnoise(a01, c->n[1], c->duneSalt, &dv) + 0.25) * 1.6;
    if (v <= 0.0) return 0.0;
    w = v >= 1.0 ? 1.0 : smooth01(v);
    dw = v >= 1.0 ? 0.0 : smooth01_d(v) * dv * 1.6;
    f = u - i;
    if (i >= c->duneN) i -= c->duneN;
    amp = DUNE_H * (0.35 + 0.65 * hash_unit(hash32((uint32_t)i + c->duneSalt)));
    x = f < DUNE_RISE ? f / DUNE_RISE : (1.0 - f) / (1.0 - DUNE_RISE);
    dx = f < DUNE_RISE ? 1.0 / DUNE_RISE : -1.0 / (1.0 - DUNE_RISE);
    p = amp * smooth01(x);
    dp = amp * smooth01_d(x) * dx * c->duneN;
    *d = p * dw + dp * w;
    return p * w;
}

// Unpadded height at a01, slope in m per unit a01.
static double raw_height(const TerrCfg *c, double a01, double *dh) {
    double d0, d1, d2, d3, d4, v0, v1, v2, m, dm, h, s, cd;
    int k;
    v0 = vnoise(a01, c->n[0], c->salt[0], &d0);
    v1 = vnoise(a01, c->n[1], c->salt[1], &d1);
    v2 = vnoise(a01, c->n[2], c->salt[2], &d2);
    // continent value modulates the 20 km and 2 km hills: plains <-> hill country
    m = 0.4 + 0.3 * (v0 + 1.0);
    dm = 0.3 * d0;
    h = c->amp[0] * v0 + m * (c->amp[1] * v1 + c->amp[2] * v2);
    s = c->amp[0] * d0 + dm * (c->amp[1] * v1 + c->amp[2] * v2) + m * (c->amp[1] * d1 + c->amp[2] * d2);
    h += c->amp[3] * vnoise(a01, c->n[3], c->salt[3], &d3);
    h += c->amp[4] * vnoise(a01, c->n[4], c->salt[4], &d4);
    s += c->amp[3] * d3 + c->amp[4] * d4;
    for (k = 0; k < c->ncr; k++) {
        h += crater(c, k, a01, &cd);
        s += cd;
    }
    if (c->duneN) {
        h += dune(c, a01, &cd);
        s += cd;
    }
    *dh = s;
    return h;
}

static double to01(double ang) {
    double a = ang * INV_TAU;
    a -= floor(a);
    return a >= 1.0 ? 0.0 : a;
}

// ---- Height cache ----
// The ground is sampled exactly at a01 = g / tcN (g integer, spacing <= TC_SPACING m) and
// read back by cubic Hermite interpolation from the height and slope at both ends. Samples
// live in 16-gap tiles, filled lazily one sample at a time, in a small direct-mapped table
// (a tile pushed out is simply recomputed when needed). Error vs the noise: < 1 cm
// (tests/test_terrain_cache.c), C1 continuous like the noise itself.
typedef struct {
    uint32_t key;              // (tile << 5 | body) + 1, 0 = empty
    uint32_t mask;             // bit j: sample j filled
    float h[(1 << TC_TILE_LG) + 1];   // m
    float d[(1 << TC_TILE_LG) + 1];   // m per sample gap
} TcSlot;

_Static_assert(BODY_COUNT <= 32, "the cache key holds the body in 5 bits");
static TcSlot s_tc[TC_SLOTS];
static int s_tcOff;            // test hook: 1 = bypass the cache (before/after benchmark)

static void tc_fill(const TerrCfg *c, TcSlot *s, uint32_t base, int j) {
    double dh;
    uint32_t g = (base + (uint32_t)j) & (c->tcN - 1u);
    s->h[j] = (float)raw_height(c, (double)g / (double)c->tcN, &dh);
    s->d[j] = (float)(dh / (double)c->tcN);
    s->mask |= 1u << j;
}

static double cached_height(int body, const TerrCfg *c, double a01, double *dh) {
    double u = a01 * (double)c->tcN, t, t2, t3, p0, p1, m0, m1;
    uint32_t i = (uint32_t)u, tile, key, base;
    int j;
    TcSlot *s;
    if (i >= c->tcN) i = c->tcN - 1u;
    t = u - (double)i;
    tile = i >> TC_TILE_LG;
    j = (int)(i & ((1u << TC_TILE_LG) - 1u));
    key = ((tile << 5) | (uint32_t)body) + 1u;
    s = &s_tc[(key * 2654435761u) >> (32 - TC_SLOTS_LG)];
    if (s->key != key) { s->key = key; s->mask = 0; }
    base = tile << TC_TILE_LG;
    if (!(s->mask & (1u << j))) tc_fill(c, s, base, j);
    if (!(s->mask & (1u << (j + 1)))) tc_fill(c, s, base, j + 1);
    p0 = (double)s->h[j]; p1 = (double)s->h[j + 1];
    m0 = (double)s->d[j]; m1 = (double)s->d[j + 1];
    t2 = t * t; t3 = t2 * t;
    *dh = ((6.0 * t2 - 6.0 * t) * (p0 - p1) + (3.0 * t2 - 4.0 * t + 1.0) * m0 + (3.0 * t2 - 2.0 * t) * m1)
          * (double)c->tcN;
    return p0 + (2.0 * t3 - 3.0 * t2) * (p0 - p1) + (t3 - 2.0 * t2 + t) * m0 + (t3 - t2) * m1;
}

double terrain_height_slope(int body, double ang, double *slope) {
    const TerrCfg *c;
    double a01, h, dh;
    if (!s_ready) terrain_setup();
    if (body < 0 || body >= BODY_COUNT || !s_cfg[body].on) {
        if (slope) *slope = 0.0;
        return 0.0;
    }
    c = &s_cfg[body];
    a01 = to01(ang);
    h = s_tcOff ? raw_height(c, a01, &dh) : cached_height(body, c, a01, &dh);
    if (body == BODY_EARTH) {
        double circ = SKY_TAU * g_bodies[body].radius;
        for (int pad = 0, npad = s_sites ? 1 : s_pads; pad < npad; pad++) {   // sites ground: ONE strip from pad 0
            double pad01 = terrain_pad_angle(pad) * INV_TAU;
            double da = a01 - pad01, dist, sgn;
            if (da >= 0.5) da -= 1.0;
            if (da < -0.5) da += 1.0;
            sgn = da < 0.0 ? -1.0 : 1.0;
            dist = da * sgn * circ; // metres of arc from pad centre
            double half = pad == 0 && sgn < 0.0 && !s_noStrip ? TERRAIN_STRIP_LEN : TERRAIN_PAD_HALFWIDTH;   // the runway
            if (s_sites && pad == 0 && sgn > 0.0) half = launchsite_flat_end();   // ... and past the last berth
            if (dist < half + PAD_BLEND) {
                double hp, t = (dist - half) / PAD_BLEND, w, dw;
                if (!s_padDone[pad]) { s_padH[pad] = raw_height(c, pad01, &s_padDh); s_padDone[pad] = 1; }
                hp = s_padH[pad];
                if (t <= 0.0) { w = 0.0; dw = 0.0; }
                else { w = smooth01(t); dw = smooth01_d(t) / PAD_BLEND * circ * sgn; }
                dh = dh * w + (h - hp) * dw;
                h = hp + (h - hp) * w;
                break;   // the flattened zones of the pads never overlap
            }
        }
    }
    if (slope) *slope = dh * INV_TAU;
    return h;
}

double terrain_pad_angle(int pad) {
    if (s_sites) {   // a berth of the launch sites (launchsite.h)
        if (pad > LAUNCHSITE_BERTHS - 1) pad = LAUNCHSITE_BERTHS - 1;
        return pad <= 0 ? TERRAIN_PAD_ANGLE : TERRAIN_PAD_ANGLE + (double)pad * LAUNCHSITE_PITCH / g_bodies[BODY_EARTH].radius;
    }
    if (pad > TERRAIN_MAX_PADS - 1) pad = TERRAIN_MAX_PADS - 1;
    return pad <= 0 ? TERRAIN_PAD_ANGLE : TERRAIN_PAD_ANGLE + (double)pad * TERRAIN_PAD2_ARC / g_bodies[BODY_EARTH].radius;
}

int terrain_pads(void) { return s_sites ? LAUNCHSITE_BERTHS : s_pads; }

int terrain_sites(void) { return s_sites; }

void terrain_set_pads(int n) {
    s_sites = 0;
    s_pads = n < 1 ? 1 : n > TERRAIN_MAX_PADS ? TERRAIN_MAX_PADS : n;
    memset(s_tc, 0, sizeof s_tc);   // the cache holds the raw noise, but a clean start costs nothing
    memset(s_padDone, 0, sizeof s_padDone);
}

void terrain_set_sites(int on) {
    if (!on) { terrain_set_pads(1); return; }
    s_sites = 1;
    s_pads = 1;
    memset(s_tc, 0, sizeof s_tc);
    memset(s_padDone, 0, sizeof s_padDone);
}

double terrain_height(int body, double ang) {
    return terrain_height_slope(body, ang, 0);
}

double terrain_strip_rise(double ang) {
    double now = terrain_height(BODY_EARTH, ang), before;
    s_noStrip = 1;
    before = terrain_height(BODY_EARTH, ang);
    s_noStrip = 0;
    return now - before;
}

double terrain_sea_level(int body) {
    return body == BODY_EARTH ? EARTH_SEA_LEVEL : TERRAIN_NO_SEA;
}

int terrain_sea_at(int body, double ang) {
    double sea = terrain_sea_level(body);
    return sea > TERRAIN_NO_SEA && terrain_height(body, ang) < sea;
}

double terrain_surface(int body, double ang) {
    double h = terrain_height(body, ang), sea = terrain_sea_level(body);
    return h > sea ? h : sea;
}

float terrain_shade(int body, double ang, double depth) {
    const TerrCfg *c;
    double d, t, tri, sp;
    double a01;
    if (!s_ready) terrain_setup();
    if (body < 0 || body >= BODY_COUNT) return 0.5f;
    c = &s_cfg[body];
    a01 = to01(ang);
    if (depth < 0.0) depth = 0.0;
    // Strata: bands every ~35 m of depth, warped sideways by slow noise.
    t = depth * (1.0 / 35.0) + 0.8 * vnoise(a01, c->shadeN, c->shadeSalt, &d);
    t -= floor(t);
    tri = t < 0.5 ? t * 2.0 : 2.0 - t * 2.0;
    // Top-soil speckle (per ~25 m cell) fades out in the first few metres.
    sp = hash_unit(hash32((uint32_t)(int)(a01 * c->n[4]) + c->shadeSalt));
    if (depth < 4.0) tri = lerpd(0.4 + 0.6 * sp, tri, depth * 0.25);
    return (float)(0.3 + 0.7 * tri);
}

// Test hook (not in terrain.h): the uncached noise height (m, no launch pad), *dh m/rad.
double terrain_debug_exact(int body, double ang, double *dh);
double terrain_debug_exact(int body, double ang, double *dh) {
    double h, d;
    if (!s_ready) terrain_setup();
    if (body < 0 || body >= BODY_COUNT || !s_cfg[body].on) { *dh = 0.0; return 0.0; }
    h = raw_height(&s_cfg[body], to01(ang), &d);
    *dh = d * INV_TAU;
    return h;
}

// Test hook: 0 = bypass the height cache (exact noise every call), 1 = use it (default).
void terrain_debug_use_cache(int on);
void terrain_debug_use_cache(int on) { s_tcOff = !on; }

// Test hook: cache samples around the body (power of two).
unsigned terrain_debug_cache_n(int body);
unsigned terrain_debug_cache_n(int body) {
    if (!s_ready) terrain_setup();
    return (body >= 0 && body < BODY_COUNT) ? (unsigned)s_cfg[body].tcN : 0u;
}

// Test hook (not in terrain.h): summed crater contribution (m) at ang.
double terrain_debug_crater(int body, double ang);
double terrain_debug_crater(int body, double ang) {
    double sum = 0.0, d;
    int k;
    if (!s_ready) terrain_setup();
    if (body < 0 || body >= BODY_COUNT) return 0.0;
    for (k = 0; k < s_cfg[body].ncr; k++) sum += crater(&s_cfg[body], k, to01(ang), &d);
    return sum;
}
