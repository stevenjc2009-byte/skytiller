// test_launchday.c - the craft's brightness during a LAUNCH (render/craftdraw_day.c, pure): a rocket rising
// straight up from a pad near the day / night line, at 60 frames a second, bouncing a metre on the pad at
// ignition. 12-07 (v0.3.1 on a real 3DS): "the ship draws black, normal, black for a moment at launch".
// test_craftday.c walks round the body at a fixed height; this one walks UP, the path a launch takes.
#include <math.h>
#include "t.h"
#include "core/mathx.h"
#include "sim/bodies.h"
#include "sim/resources.h"
#include "render/planetdraw_int.h"
#include "render/craftdraw_day.h"

// The rule in v0.3.1 (craftdraw_dep.c cd_day before 0de8070), copied: a hard 0 / 1 on "the Sun is hidden".
static float lday_old(int soi, Vec2d pos, double t) {
    Vec2d up, sun;
    double r, a;
    float surf, hi;
    if (soi <= BODY_SUN || soi >= BODY_COUNT) return 1.0f;
    if (!(res_sunlight(soi, pos, t) > 0.0)) return 0.0f;
    up = v2d_sub(pos, body_pos(soi, t));
    r = v2d_len(up);
    if (r < 1.0) return 1.0f;
    up = v2d_scale(up, 1.0 / r);
    sun = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), pos));
    surf = pd_day_factor(v2d_dot(up, sun));
    a = (r - g_bodies[soi].radius) / (g_bodies[soi].radius * 0.3);
    hi = (float)(a < 0.0 ? 0.0 : a > 1.0 ? 1.0 : a);
    hi = hi * hi * (3.0f - 2.0f * hi);
    return surf + (1.0f - surf) * hi;
}

static float lday_new(int soi, Vec2d pos, double t) { return cd_day_calc(soi, pos, t); }
typedef float (*LDayFn)(int, Vec2d, double);

#define LFPS 60.0
#define LFRAMES 900   // 15 s: past 1.5 km at 15 m/s^2
#define LPAD_FRAMES 45

typedef struct { double step; int flips; int bad; } LaunchRes;

// One launch from ground angle phi (radians from the sub-solar point), pad height h0 metres. The first
// LPAD_FRAMES the rocket bounces on the pad (+-1 m at 7 Hz), then rises at 15 m/s^2.
// step = biggest frame-to-frame change of the drawn grey (craftdraw.c part_tint: 0.45 + 0.55 day);
// flips = how often a big step (> 0.1) goes the other way to the one before (dark, light, dark = 1).
static LaunchRes launch(LDayFn fn, int soi, double t0, double phi, double h0) {
    LaunchRes r = { 0.0, 0, 0 };
    double R = g_bodies[soi].radius, prev = 0.0;
    int lastSign = 0;
    for (int f = 0; f <= LFRAMES; f++) {
        double t = t0 + f / LFPS, h, tint;
        Vec2d bp = body_pos(soi, t), sd = v2d_norm(v2d_sub(body_pos(BODY_SUN, t), bp)), pos;
        float d;
        if (f < LPAD_FRAMES) h = h0 + sin(f / LFPS * 2.0 * 3.14159265358979 * 7.0);
        else { double s = (f - LPAD_FRAMES) / LFPS; h = h0 + 7.5 * s * s; }
        pos = v2d_add(bp, v2d_scale(v2d_rot(sd, phi), R + h));
        d = fn(soi, pos, t);
        if (!(d >= 0.0f && d <= 1.0f)) r.bad++;   // NaN or out of range: the (uint32_t) cast would be garbage
        tint = 0.45 + 0.55 * (double)d;
        if (f > 0) {
            double s = tint - prev;
            if (fabs(s) > r.step) r.step = fabs(s);
            if (fabs(s) > 0.1) {
                int sg = s > 0.0 ? 1 : -1;
                if (lastSign && sg != lastSign) r.flips++;
                lastSign = sg;
            }
        }
        prev = tint;
    }
    return r;
}

// Pads from 3 deg on the day side to 3 deg on the night side of the line, every 0.01 deg, both ways round.
static void sweep_launches(LDayFn fn, double h0, double *worst, int *flips, int *bad) {
    const double t0 = 1.234e7;
    *worst = 0.0; *flips = 0; *bad = 0;
    for (int sign = -1; sign <= 1; sign += 2)
        for (int i = -300; i <= 300; i++) {
            double phi = sign * (3.14159265358979 * 0.5 + (double)i * 0.01 * 3.14159265358979 / 180.0);
            LaunchRes r = launch(fn, BODY_EARTH, t0, phi, h0);
            if (r.step > *worst) *worst = r.step;
            *flips += r.flips;
            *bad += r.bad;
        }
}

// The drawn craft never changes by more than 1 % grey between two frames of a launch, wherever the pad is.
TEST(launchday_no_brightness_jump_rising_through_the_terminator) {
    const double pads[3] = { 0.0, 5.0, 60.0 };
    for (int k = 0; k < 3; k++) {
        double worst; int flips, bad;
        sweep_launches(lday_new, pads[k], &worst, &flips, &bad);
        CHECK_MSG(bad == 0, "pad %.0f m: %d frames with day out of 0..1", pads[k], bad);
        CHECK_MSG(worst < 0.01, "pad %.0f m: frame step %.4f grey", pads[k], worst);
        CHECK_MSG(flips == 0, "pad %.0f m: %d dark/light reversals", pads[k], flips);
    }
}

// The same launches on the v0.3.1 rule must go red: a 0.3+ grey drop in one frame, and on the bouncing pad
// dark / normal / dark reversals (the flicker saw). A check that cannot fail proves nothing.
TEST(launchday_old_rule_flickers_on_the_same_launches) {
    double worst; int flips, bad;
    sweep_launches(lday_old, 5.0, &worst, &flips, &bad);
    CHECK_MSG(worst > 0.3, "old rule: worst frame step only %.4f", worst);
    CHECK_MSG(flips > 0, "old rule: no dark/light reversal on the bouncing pad (%d)", flips);
}
