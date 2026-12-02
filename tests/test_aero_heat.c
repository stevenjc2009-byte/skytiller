// test_aero_heat.c - direct checks of aero_compute (drag direction / size, occlusion,
// chute drag) and heat_step / heat_cool_rails (heating on, cooling toward ambient, burn-up).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/aero.h"
#include "sim/heat.h"

// Single part craft (root only), upright (rot 0), com at the part centre.
static void one_part(World *w, int def, int *ci) {
    Craft bp;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, def);
    *ci = tf_spawn(w, &bp);
    w->crafts[*ci].rot = 0.0;
}

// Drag points against the motion and is 0.5 * rho * v^2 * cd * w * w (frontal area w*w) for a
// lone part meeting the flow head-on; it scales with v^2 and rho, and is zero in vacuum.
TEST(aero_drag_direction_and_size) {
    static World w;
    AeroOut a, a2, a3, a0;
    Craft *c;
    int ci;
    double want;
    one_part(&w, P_TANK_2x4, &ci);
    c = &w.crafts[ci];
    aero_compute(c, v2d(0.0, 100.0), 1.0, &a);          // climbing straight up
    want = 0.5 * 1.0 * 100.0 * 100.0 * (double)g_parts[P_TANK_2x4].cd *
           (double)g_parts[P_TANK_2x4].w * (double)g_parts[P_TANK_2x4].w;
    printf("  tank 2x4 up at 100 m/s, rho 1: drag (%.1f, %.1f) N, want %.1f N\n", a.force.x,
           a.force.y, want);
    CHECK(a.force.y < 0.0);
    CHECK_NEAR(a.force.x, 0.0, 1e-6 * want);
    CHECK_NEAR(-a.force.y, want, 0.01 * want);
    CHECK_NEAR(c->parts[0].exposed, 1.0, 1e-6);
    aero_compute(c, v2d(0.0, 200.0), 1.0, &a2);
    aero_compute(c, v2d(0.0, 100.0), 0.5, &a3);
    CHECK_NEAR(a2.force.y / a.force.y, 4.0, 1e-6);       // v^2
    CHECK_NEAR(a3.force.y / a.force.y, 0.5, 1e-6);       // rho
    aero_compute(c, v2d(0.0, 100.0), 0.0, &a0);
    CHECK(a0.force.x == 0.0 && a0.force.y == 0.0 && a0.torque == 0.0);
    aero_compute(c, v2d(70.0, -70.0), 1.0, &a);          // any direction: still opposes it
    CHECK(v2d_dot(a.force, v2d(70.0, -70.0)) < 0.0);
}

// A nose cone in front of a tank of the same width hides the tank from the flow, and the
// stack has less drag than the bare tank.
TEST(aero_occlusion_hides_downstream_part) {
    static World w;
    Craft bp;
    AeroOut stack, bare;
    int nose, ci, tank;
    blueprint_clear(&bp);
    nose = blueprint_place_root(&bp, P_NOSE_2);
    blueprint_attach(&bp, P_TANK_2x4, nose, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    w.crafts[ci].rot = 0.0;
    aero_compute(&w.crafts[ci], v2d(0.0, 300.0), 0.5, &stack);
    tank = tf_find(&w.crafts[ci], P_TANK_2x4);
    printf("  nose exposed %.3f, tank exposed %.3f, stack drag %.0f N\n",
           (double)w.crafts[ci].parts[tf_find(&w.crafts[ci], P_NOSE_2)].exposed,
           (double)w.crafts[ci].parts[tank].exposed, -stack.force.y);
    CHECK_NEAR(w.crafts[ci].parts[tf_find(&w.crafts[ci], P_NOSE_2)].exposed, 1.0, 1e-6);
    CHECK(w.crafts[ci].parts[tank].exposed < 0.01f);
    CHECK(stack.damp > 0.0);                            // parts off the com damp the spin
    one_part(&w, P_TANK_2x4, &ci);
    aero_compute(&w.crafts[ci], v2d(0.0, 300.0), 0.5, &bare);
    CHECK_MSG(-stack.force.y < -bare.force.y, "stack %.0f N >= bare tank %.0f N", -stack.force.y,
              -bare.force.y);
}

// An open (fully deployed) chute multiplies the drag of a falling pod many times over.
TEST(aero_open_chute_drag) {
    static World w;
    Craft bp;
    AeroOut shut, open;
    int pod, ci, ch;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    ci = tf_spawn(&w, &bp);
    w.crafts[ci].rot = 0.0;
    aero_compute(&w.crafts[ci], v2d(0.0, -50.0), 1.2, &shut);
    ch = tf_find(&w.crafts[ci], P_CHUTE);
    w.crafts[ci].parts[ch].state |= PS_ACTIVE | PS_CHUTE_FULL;
    w.crafts[ci].parts[ch].anim = 1.0f;
    aero_compute(&w.crafts[ci], v2d(0.0, -50.0), 1.2, &open);
    printf("  pod falling 50 m/s: drag %.0f N shut, %.0f N chute open\n", shut.force.y, open.force.y);
    CHECK(shut.force.y > 0.0);
    CHECK(open.force.y > 10.0 * shut.force.y);
    CHECK_NEAR(open.force.y - shut.force.y, 0.5 * 1.2 * 50.0 * 50.0 * (double)g_parts[P_CHUTE].area,
               0.01 * open.force.y);
}

// heat_step: below 800 m/s no heating and a hot part cools toward the 290 K sea-level air;
// above 1300 m/s the flux is K * sqrt(rho) * v^3 and the part heats up; shielded parts get
// nothing; a part past maxTemp burns up.
TEST(heat_step_heats_and_cools) {
    static World w;
    Craft *c;
    Part *p;
    int ci, i;
    double t0, flux;
    one_part(&w, P_TANK_2x4, &ci);
    c = &w.crafts[ci];
    p = &c->parts[0];
    p->exposed = 1.0f;
    p->temp = 600.0f;
    heat_step(&w, ci, 500.0, 1.0, 1.0, 1.0);             // slow, in air: cooling only
    printf("  slow: flux %.1f, 600 K -> %.1f K\n", (double)p->heatFlux, (double)p->temp);
    CHECK(p->heatFlux == 0.0f);
    CHECK(p->temp < 600.0f && p->temp > 290.0f);
    for (i = 0; i < 100000 && p->temp > 291.0f; i++) heat_step(&w, ci, 0.0, 1.0, 1.0, 1.0);
    CHECK_NEAR(p->temp, 290.0, 1.5);                    // settles at ambient, no undershoot
    t0 = p->temp;
    heat_step(&w, ci, 2000.0, 0.01, 0.1, 0.1);
    flux = (double)g_heatK * sqrt(0.01) * 2000.0 * 2000.0 * 2000.0;
    printf("  2000 m/s, rho 0.01: flux %.0f W/m2 (want %.0f), %.1f K -> %.1f K\n",
           (double)p->heatFlux, flux, t0, (double)p->temp);
    CHECK_NEAR(p->heatFlux, flux, 1e-4 * flux);
    CHECK((double)p->temp > t0 + 1.0);
    p->state |= PS_SHIELDED;
    heat_step(&w, ci, 2000.0, 0.01, 0.1, 0.1);
    CHECK(p->heatFlux == 0.0f);
    p->state &= (uint8_t)~PS_SHIELDED;
    p->temp = g_parts[p->def].maxTemp - 1.0f;
    w.nevents = 0;
    heat_step(&w, ci, 3000.0, 0.5, 1.0, 1.0);
    CHECK(p->state & PS_DESTROYED);
    CHECK(tf_events(&w, EV_BURNUP, 1) == 1);
}

// heat_cool_rails: exact exponential cooling toward 260 K, never past it, in any step size.
TEST(heat_cool_rails_toward_space) {
    static World w;
    Part *p;
    int ci;
    double a, b;
    one_part(&w, P_TANK_2x4, &ci);
    p = &w.crafts[ci].parts[0];
    p->temp = 900.0f;
    p->heatFlux = 5.0f;
    heat_cool_rails(&w, ci, 60.0);
    a = p->temp;
    heat_cool_rails(&w, ci, 60.0);
    b = p->temp;
    printf("  rails cooling 900 K: %.1f K after 60 s, %.1f K after 120 s\n", a, b);
    CHECK(a < 900.0 && a > 260.0);
    CHECK(b < a && b > 260.0);
    CHECK_NEAR((b - 260.0) / (a - 260.0), (a - 260.0) / (900.0 - 260.0), 1e-3);   // exponential
    CHECK(p->heatFlux == 0.0f);
    heat_cool_rails(&w, ci, 1.0e7);
    CHECK_NEAR(p->temp, 260.0, 0.01);
    p->temp = 100.0f;                                   // colder than space: warms up to it
    heat_cool_rails(&w, ci, 1.0e7);
    CHECK_NEAR(p->temp, 260.0, 0.01);
}

// A resized tank heats by its own size: twice as tall = the same nose area but twice the dry mass
// (heat store), so the same flux raises it about half as much; twice as wide = 4x the nose area
// and 4x the mass, so about the same.
TEST(heat_step_uses_part_size) {
    static World w;
    float rise[3];
    for (int k = 0; k < 3; k++) {
        int ci;
        one_part(&w, P_TANK_2x4, &ci);
        Part *p = &w.crafts[ci].parts[0];
        if (k == 1) part_set_size(p, 2.0f, 8.0f);
        if (k == 2) part_set_size(p, 3.0f, 4.0f);
        p->exposed = 1.0f;
        p->temp = 290.0f;
        heat_step(&w, ci, 2000.0, 0.01, 0.0, 0.1);
        rise[k] = p->temp - 290.0f;
    }
    printf("  rise: 2x4 %.3f K, 2x8 %.3f K, 3x4 %.3f K\n", (double)rise[0], (double)rise[1], (double)rise[2]);
    CHECK(rise[0] > 0.1f);
    CHECK_MSG(rise[1] < rise[0] * 0.6f, "taller tank heats %.3f vs %.3f", (double)rise[1], (double)rise[0]);
    CHECK(rise[2] > rise[0] * 0.5f && rise[2] < rise[0] * 1.5f);
}
