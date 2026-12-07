// test_craftday.c - how bright a craft is drawn (render/craftdraw_day.c, pure): the tint of the craft follows the
// SAME smooth curve as the ground, and never jumps between two frames at the day / night line or at the edge of a
// planet's shadow. (saw the ship flicker black / normal / black on launch; the old rule was a hard 0 / 1 step on
// "the Sun is hidden", which dropped the tint from 0.83 grey to 0.45 at the terminator in one frame.)
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "core/mathx.h"
#include "sim/bodies.h"
#include "sim/resources.h"
#include "render/planetdraw_int.h"   // pd_day_factor (defined in planetdraw_geom.c, included by test_render.c)
#include "render/craftdraw_day.c"

// ---- the OLD rule, verbatim (craftdraw_dep.c before 2026-12-07): a hard 0 / 1 on "the Sun is hidden" ----
static float old_hi(float v) { float t = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; return t * t * (3.0f - 2.0f * t); }
static float old_day(int soi, Vec2d pos, double t) {
    Vec2d up, sun;
    double r;
    float lit, surf;
    if (soi <= BODY_SUN || soi >= BODY_COUNT) return 1.0f;
    lit = res_sunlight(soi, pos, t) > 0.0 ? 1.0f : 0.0f;
    if (lit <= 0.0f) return 0.0f;
    up = v2d_sub(pos, body_pos(soi, t));
    r = v2d_len(up);
    if (r < 1.0) return lit;
    up = v2d_scale(up, 1.0 / r);
    sun = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), pos));
    surf = pd_day_factor(v2d_dot(up, sun));
    return surf + (1.0f - surf) * old_hi((float)((r - g_bodies[soi].radius) / (g_bodies[soi].radius * 0.3)));
}

static float tint_of(float day) { return 0.45f + 0.55f * day; }   // craftdraw.c part_tint: grey level of the craft

#define SWEEP_N 20000
typedef float (*DayFn)(int soi, Vec2d pos, double t);
static float new_day(int soi, Vec2d pos, double t) { return cd_day_calc(soi, pos, t); }

// Walks a craft round a body at fixed altitude from the sub-solar point (sign +1 / -1 = which way round) to the
// anti-solar point in SWEEP_N steps. Returns the biggest one-step change of the tint; *incr = the biggest rise.
static double sweep(DayFn fn, int soi, double alt, double t, int sign, double *incr, double *dlen) {
    Vec2d bp = body_pos(soi, t), sd = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), bp));
    double r = g_bodies[soi].radius + alt, big = 0.0, up = 0.0, prev = 0.0;
    for (int i = 0; i <= SWEEP_N; i++) {
        double phi = 3.14159265358979 * (double)i / (double)SWEEP_N;
        Vec2d pos = v2d_add(bp, v2d_scale(v2d_rot(sd, (double)sign * phi), r));
        double tn = (double)tint_of(fn(soi, pos, t));
        if (i > 0) {
            double d = tn - prev;
            if (fabs(d) > big) big = fabs(d);
            if (d > up) up = d;
        }
        prev = tn;
    }
    if (incr) *incr = up;
    if (dlen) *dlen = 3.14159265358979 * r / (double)SWEEP_N;
    return big;
}

// What one step of length dl may change the tint by, from the slopes of the three smooth pieces (terminator ramp
// 3.75 per unit of cos, shadow edge 0.75 / w, terminator-plane ramp 1.5 / w), 10 % spare.
// The soft edge is written out here (0.25 % of the radius) and not read from CD_SHADOW_EDGE: a shrunk edge must fail.
static double step_bound_soft(int soi, double dl) { return 2.25 * dl / (g_bodies[soi].radius * 0.0025) * 1.1 + 2e-6; }
static double step_bound(int soi, double dl, double alt) {
    double R = g_bodies[soi].radius;
    return 0.55 * (3.75 * dl / (R + alt)) * 1.1 + 0.55 * step_bound_soft(soi, dl) + 1e-5;
}
static float soft_as_day(int soi, Vec2d pos, double t) { return (cd_sun_soft(soi, pos, t) - 0.45f) / 0.55f; }   // tint_of() = soft

TEST(craftday_tint_never_jumps_and_never_rises_toward_night) {
    const double times[2] = { 1.234e7, 8.7e7 };
    for (int ti = 0; ti < 2; ti++)
    for (int soi = 1; soi < BODY_COUNT; soi++) {
        const double t = times[ti];
        double R = g_bodies[soi].radius, alts[7] = { 0.0, 50.0, R * 0.001, R * 0.01, R * 0.1, R * 0.5, R * 2.0 };
        for (int a = 0; a < 7; a++)
            for (int sign = -1; sign <= 1; sign += 2) {
                double incr, dl, big = sweep(new_day, soi, alts[a], t, sign, &incr, &dl);
                double bound = step_bound(soi, dl, alts[a]);
                CHECK_MSG(big <= bound, "%s alt %.0f: step %.4f > bound %.4f", g_bodies[soi].name, alts[a], big, bound);
                // going from the sunny side round to the night side the tint only gets darker (a planet's own
                // shadow; the Moon also has the Earth's, which this fixed time may cross: only planets here)
                if (g_bodies[soi].parent == BODY_SUN)
                    CHECK_MSG(incr <= 1e-6, "%s alt %.0f: tint rose by %.6f toward night", g_bodies[soi].name, alts[a], incr);
                // the shadow factor alone, steps of a few metres at the edge and across the terminator plane
                big = sweep(soft_as_day, soi, alts[a], t, sign, NULL, &dl);
                CHECK_MSG(big <= step_bound_soft(soi, dl), "%s alt %.0f: shadow step %.4f > %.4f", g_bodies[soi].name,
                          alts[a], big, step_bound_soft(soi, dl));
            }
    }
}

// A check that cannot go red proves nothing: the same walk with the OLD rule must break the bound (Earth on the
// ground: 0.83 -> 0.45 at the terminator; high up in orbit: 1.0 -> 0.45 at the shadow edge).
TEST(craftday_old_hard_step_would_fail_the_same_check) {
    const double t = 1.234e7;
    double alt[2] = { 0.0, g_bodies[BODY_EARTH].radius * 0.5 };
    for (int a = 0; a < 2; a++) {
        double dl, big = sweep(old_day, BODY_EARTH, alt[a], t, 1, NULL, &dl), bound = step_bound(BODY_EARTH, dl, alt[a]);
        CHECK_MSG(big > 3.0 * bound, "old rule: step %.4f is not over the bound %.4f (alt %.0f)", big, bound, alt[a]);
        CHECK_MSG(big > 0.2, "old rule: step only %.4f", big);
    }
}

// Away from every edge the new tint is the old one exactly (bit for bit); where the sim says the Sun is hidden by a
// margin, the craft is dark at the shadow and never brighter than the ground there.
TEST(craftday_equals_old_rule_outside_the_soft_edge) {
    unsigned s = 12345u;
    long lit = 0, dark = 0, same = 0;
    for (int i = 0; i < 400000; i++) {
        s = s * 1664525u + 1013904223u; double u0 = (double)(s >> 8) / 16777216.0;
        s = s * 1664525u + 1013904223u; double u1 = (double)(s >> 8) / 16777216.0;
        s = s * 1664525u + 1013904223u; double u2 = (double)(s >> 8) / 16777216.0;
        s = s * 1664525u + 1013904223u; double u3 = (double)(s >> 8) / 16777216.0;
        int soi = 1 + (int)(u0 * (BODY_COUNT - 1));
        double R, t = u1 * 3e8, alt;
        R = g_bodies[soi].radius;
        alt = u2 < 0.3 ? u2 * 5000.0 : R * (u2 * u2 * 6.0);
        Vec2d pos = v2d_add(body_pos(soi, t), v2d(cos(u3 * 6.2831853) * (R + alt), sin(u3 * 6.2831853) * (R + alt)));
        float soft = cd_sun_soft(soi, pos, t), nw = cd_day_calc(soi, pos, t), od = old_day(soi, pos, t);
        CHECK(nw >= 0.0f && nw <= 1.0f && soft >= 0.0f && soft <= 1.0f);
        if (res_sunlight(soi, pos, t) > 0.0 && soft == 1.0f) {
            lit++;
            if (memcmp(&nw, &od, sizeof nw) == 0) same++;
        }
        if (soft == 0.0f) {
            dark++;
            CHECK(res_sunlight(soi, pos, t) == 0.0);   // fully soft-dark only where the sim also has the Sun hidden
        }
        if (res_sunlight(soi, pos, t) > 0.0) CHECK(soft > 0.0f);   // the sim has light: never fully dark here
    }
    CHECK_MSG(same == lit && lit > 1000 && dark > 1000, "lit %ld identical %ld dark %ld", lit, same, dark);
}

TEST(craftday_not_a_body_is_full_day) {
    Vec2d p = v2d(1e9, -2e9);
    CHECK(cd_day_calc(-1, p, 5.0) == 1.0f);
    CHECK(cd_day_calc(BODY_SUN, p, 5.0) == 1.0f);
    CHECK(cd_day_calc(BODY_COUNT, p, 5.0) == 1.0f);
    CHECK(cd_sun_soft(-1, p, 5.0) == 1.0f);
}

// On the ground the craft is lit by the SAME curve as the ground under it (pd_lit / pd_day_factor): no shadow rule of
// its own there; high up (2 radii) only the shadow of the body is left.
TEST(craftday_ground_follows_the_ground_curve) {
    const double t = 4.0e7;
    for (int soi = 1; soi < BODY_COUNT; soi++) {
        Vec2d bp = body_pos(soi, t), sd = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), bp));
        double R = g_bodies[soi].radius;
        for (int i = 0; i <= 720; i++) {
            double phi = 3.14159265358979 * 2.0 * (double)i / 720.0, d = cos(phi);
            Vec2d pos = v2d_add(bp, v2d_scale(v2d_rot(sd, phi), R));
            Vec2d sc = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), pos));   // the sun as the craft sees it (parallax)
            d = v2d_dot(v2d_norm(v2d_sub(pos, bp)), sc);
            CHECK_NEAR(cd_day_calc(soi, pos, t), pd_day_factor(d), 1e-5);
            pos = v2d_add(bp, v2d_scale(v2d_rot(sd, phi), R * 3.0));
            CHECK_NEAR(cd_day_calc(soi, pos, t), cd_sun_soft(soi, pos, t), 1e-6);
        }
    }
}
