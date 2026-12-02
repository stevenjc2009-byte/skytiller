// test_flight.c - whole flights: reference rocket to orbit, re-entry, separation.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"

TEST(flight_ref2_reaches_orbit) {
    static World w;
    Craft bp;
    double pe;
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    pe = tf_ascend(&w, 32000.0, 900.0);
    printf("  ref2 ascent: periapsis %.0f m, t %.0f s, crafts %d, maxG %.2f\n", pe, w.time,
           tf_count(&w, -1), (double)w.crafts[w.active].maxG);
    CHECK_MSG(pe > 30000.0, "periapsis %.0f m", pe);
    CHECK(w.crafts[w.active].alive && !w.crafts[w.active].destroyedFlag);
}

// Capsule (Canopy / Acorn Pod / optional Shield 2m) on a 35 x 15 km orbit, at apoapsis,
// shield-first. Returns 1 if the pod survived; *shieldOk = shield still there.
static int reentry(int withShield, float *podT, float *shT, int *shieldOk, double *landV) {
    static World w;
    Craft bp;
    const Body *e = &g_bodies[BODY_EARTH];
    double ra = e->radius + 35000.0, rp = e->radius + 15000.0, a = 0.5 * (ra + rp);
    double vap = sqrt(e->gm * (2.0 / ra - 1.0 / a)), t;
    int pod, ci, staged = 0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    if (withShield) blueprint_attach(&bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, SKY_PI * 0.5, 35000.0, 0, 0.0, -vap);
    w.crafts[ci].rot = SKY_PI * 0.5; // velocity is +x: nose -x = retrograde, shield first
    *podT = *shT = 0.0f;
    for (t = 0.0; t < 1500.0 && w.crafts[ci].alive; t += TF_DT) {
        Craft *c = &w.crafts[ci];
        int i;
        Vec2d vv = v2d_norm(tf_rel_vel(&w, ci));
        if (!staged && c->altitude < 9000.0f) { world_stage(&w); staged = 1; }
        tf_steer(c, atan2(vv.x, -vv.y)); // the pilot holds retrograde (shield first)
        world_step(&w, TF_DT);
        w.nevents = 0;
        for (i = 0; i < c->nparts; i++) {
            if (c->parts[i].def == P_POD1 && c->parts[i].temp > *podT) *podT = c->parts[i].temp;
            if (c->parts[i].def == P_HEATSHIELD_2 && c->parts[i].temp > *shT)
                *shT = c->parts[i].temp;
        }
        if (c->grounded) break;
        *landV = v2d_len(tf_rel_vel(&w, ci));
    }
    *shieldOk = tf_find(&w.crafts[ci], P_HEATSHIELD_2) >= 0;
    return w.crafts[ci].alive && tf_find(&w.crafts[ci], P_POD1) >= 0;
}

TEST(flight_reentry_shield_decides_survival) {
    float podT, shT;
    int shieldOk, ok;
    double landV = 0.0;
    ok = reentry(1, &podT, &shT, &shieldOk, &landV);
    printf("  shielded re-entry: pod peak %.0f K, shield peak %.0f K, touchdown %.1f m/s\n",
           (double)podT, (double)shT, landV);
    CHECK_MSG(ok, "pod lost");
    CHECK_MSG(shieldOk, "shield burnt");
    CHECK_MSG(shT > 700.0f, "shield only reached %.0f K", (double)shT);
    ok = reentry(0, &podT, &shT, &shieldOk, &landV);
    printf("  unshielded re-entry: pod peak %.0f K, pod survived %d\n", (double)podT, ok);
    CHECK_MSG(!ok, "pod without a shield survived (peak %.0f K)", (double)podT);
}
