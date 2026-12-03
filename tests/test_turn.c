// test_turn.c - how fast crafts of many masses turn 90 degrees on their wheels (FLY-2):
// heavy ones in a usable time, small ones as before, and no overshoot or wobble.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/physics.h"
#include "sim/resources.h"
#include "sim/res_int.h"

static World s_w;

// Pod + n tanks of a kind far above Earth, fuel full. Returns the craft index.
static int tower(int pod, int tank, int n) {
    Craft bp;
    int p, i, ci;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, pod);
    for (i = 0; i < n; i++) p = blueprint_attach(&bp, tank, p, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_EARTH, 1.0, 1500000.0, 0, 0.0, 0.0);   // straight out: the target heading stays put
    return ci;
}

typedef struct { double t, over, rest; } Turn;   // time to get and stay within 2 deg, overshoot (rad), last spin

// SAS turns the nose from 90 degrees off to straight out from the planet.
static Turn turn90(int ci, double dir) {
    Craft *c = &s_w.crafts[ci];
    Turn r = { -1.0, 0.0, 0.0 };
    double t0 = s_w.time;
    c->sas = 1;
    c->sasMode = SAS_RADIAL_OUT;
    c->rot = wrap_angle(res_sas_target(c, s_w.time) + dir * 0.5 * SKY_PI);
    c->angv = 0.0;
    while (s_w.time - t0 < 150.0) {
        double e;
        world_step(&s_w, TF_DT);
        s_w.nevents = 0;
        res_pool_add(c, PC_EC, 1e6);   // charge kept full: this is about the turn
        e = wrap_angle(c->rot - res_sas_target(c, s_w.time)) * dir;
        if (-e > r.over) r.over = -e;
        if (fabs(e) > 2.0 * SKY_PI / 180.0) r.t = -1.0;
        else if (r.t < 0.0) r.t = s_w.time - t0;
    }
    r.rest = fabs(c->angv);
    return r;
}

TEST(turn_heavy_crafts_in_a_usable_time) {
    static const struct { int pod, tank, n; } k[] = {
        { P_POD1, P_TANK_1x1, 1 }, { P_POD1, P_TANK_2x4, 1 }, { P_POD1, P_TANK_2x8, 1 },
        { P_POD3, P_TANK_3x4, 1 }, { P_POD3, P_TANK_3x8, 1 }, { P_POD3, P_TANK_3x8, 2 },
        { P_POD3, P_TANK_3x8, 3 }, { P_POD1, P_TANK_3x8, 3 }, { P_POD3, P_TANK_3x8, 5 },
    };
    int i, d;
    for (i = 0; i < (int)(sizeof k / sizeof k[0]); i++) {
        int ci = tower(k[i].pod, k[i].tank, k[i].n);
        const Craft *c = &s_w.crafts[ci];
        double m = (double)c->mass, I = (double)c->inertia, acc = physics_wheel_torque(c) / I, part = 0.0;
        for (d = 0; d < c->nparts; d++) part += (double)g_parts[c->parts[d].def].torque;
        for (d = -1; d <= 1; d += 2) {
            Turn r = turn90(ci, (double)d);
            if (d > 0) printf("  %6.1f t  wheel acc %.4f (parts alone %.4f) rad/s2: 90 deg in %5.1f s, overshoot %.3f deg, spin left %.6f\n",
                              m / 1000.0, acc, part / I, r.t, r.over * 57.2958, r.rest);
            CHECK_MSG(r.t > 0.0 && r.t <= 30.0, "%.1f t: %.1f s for 90 degrees", m / 1000.0, r.t);
            CHECK_MSG(r.over < 0.5 / 57.2958, "%.1f t: overshoot %.2f deg", m / 1000.0, r.over * 57.2958);
            CHECK_MSG(r.rest < 0.002, "%.1f t: still turning %.5f rad/s", m / 1000.0, r.rest);
        }
        // a craft whose own wheels are strong enough gets exactly its own torque
        if (part / I >= WHEEL_MIN_ACC) CHECK(physics_wheel_torque(c) == part);
        else CHECK_NEAR(acc, WHEEL_MIN_ACC, 1e-9);
    }
}

// The boost does not cost a heavy craft more charge per second than its wheels are rated for.
TEST(turn_heavy_craft_power_is_unchanged) {
    int ci = tower(P_POD3, P_TANK_3x8, 5);
    Craft *c = &s_w.crafts[ci];
    ResTotals a, b;
    ResBuildStats s;
    c->sas = 0;
    c->rotInput = 1.0f;
    res_totals(c, &a);
    tf_run(&s_w, 2.0);
    res_totals(c, &b);
    res_build_stats(c, &s);
    CHECK_MSG(a.ec - b.ec > 0.2f, "no charge used (%.3f)", (double)(a.ec - b.ec));
    CHECK_MSG(a.ec - b.ec <= 2.05f * s.ecUseMax, "%.3f EC in 2 s, rated %.3f EC/s", (double)(a.ec - b.ec),
              (double)s.ecUseMax);
}
