// test_craft.c - mass, centre of mass, inertia, fuel groups, part removal.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"

// Acorn Pod (700 kg, w x 1.4 from the catalogue) on a full Tank 2x4 (800 + 4000 kg, 2 x 4).
TEST(craft_mass_com_inertia) {
    Craft bp, c;
    int pod, tank;
    double mp = 700.0, mt = 4800.0, yp, yt, com, I, pw = (double)g_parts[P_POD1].w;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    CHECK(tank == 1);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    yp = (double)c.parts[0].y;
    yt = (double)c.parts[1].y;
    CHECK_NEAR(yp - yt, 2.7, 1e-4); // stacked: half heights 0.7 + 2.0
    CHECK_NEAR(c.parts[0].x, 0.0, 1e-6);
    CHECK_NEAR(c.parts[1].x, 0.0, 1e-6);
    CHECK_NEAR(c.mass, 5500.0, 0.01);
    com = (mp * yp + mt * yt) / (mp + mt);
    CHECK_NEAR(c.com.y, com, 1e-3);
    CHECK_NEAR(c.com.x, 0.0, 1e-6);
    I = mp * ((pw * pw + 1.4 * 1.4) / 12.0 + (yp - com) * (yp - com)) +
        mt * ((2.0 * 2.0 + 4.0 * 4.0) / 12.0 + (yt - com) * (yt - com));
    CHECK_NEAR(c.inertia, I, I * 1e-4);
    // the half extent reaches the farthest corner: the pod top (pw / 2, yp + 0.7)
    CHECK_NEAR(c.halfExtent, sqrt(pw * pw * 0.25 + (yp + 0.7 - com) * (yp + 0.7 - com)), 1e-3);
    CHECK(sqrt(pw * pw * 0.25 + (yp + 0.7 - com) * (yp + 0.7 - com)) >
          sqrt(1.0 + (com - yt + 2.0) * (com - yt + 2.0)));
    printf("  pod+tank: mass %.0f kg, com.y %.3f m, inertia %.0f kg m^2\n", (double)c.mass,
           (double)c.com.y, (double)c.inertia);
}

TEST(craft_fuel_groups_split_at_decouplers) {
    Craft bp, c;
    float f, cap;
    int i, upper = -1, lower = -1, pod, t1, t2;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    for (i = 0; i < c.nparts; i++) {
        if (c.parts[i].def == P_TANK_2x4) upper = i;
        if (c.parts[i].def == P_TANK_2x8) lower = i;
    }
    CHECK(upper >= 0 && lower >= 0);
    craft_fuel_group(&c, upper, &f, &cap);
    CHECK_NEAR(cap, 4000.0, 0.01);
    CHECK_NEAR(f, 4000.0, 0.01);
    craft_fuel_group(&c, lower, &f, &cap);
    CHECK_NEAR(cap, 8000.0, 0.01);
    // the Lumen engine draws from the upper group, the Heron from the lower
    craft_fuel_group(&c, tf_find(&c, P_ENG_LUMEN), &f, &cap);
    CHECK_NEAR(cap, 4000.0, 0.01);
    craft_fuel_group(&c, tf_find(&c, P_ENG_HERON), &f, &cap);
    CHECK_NEAR(cap, 8000.0, 0.01);
    // two tanks stacked with no decoupler share one group
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_PROBE);
    t1 = blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    t2 = blueprint_attach(&bp, P_TANK_2x4, t1, ATT_BOTTOM, 0.0f, 0);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    craft_fuel_group(&c, t1, &f, &cap);
    CHECK_NEAR(cap, 2000.0 + 4000.0, 0.01);
    craft_fuel_group(&c, t2, &f, &cap);
    CHECK_NEAR(cap, 6000.0, 0.01);
}

TEST(craft_recompute_keeps_world_positions) {
    Craft bp, c;
    Vec2d before, after;
    int pod, tank, np;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    c.rot = 0.4;
    before = craft_local_to_world(&c, v2f(c.parts[pod].x, c.parts[pod].y));
    np = c.nparts;
    c.parts[tank].state |= PS_DESTROYED;
    CHECK(craft_recompute(&c) == np - 1);
    after = craft_local_to_world(&c, v2f(c.parts[0].x, c.parts[0].y));
    CHECK(c.parts[0].def == P_POD1);
    CHECK_NEAR(c.mass, 700.0, 0.01);
    CHECK_NEAR(v2d_len(v2d_sub(after, before)), 0.0, 1e-6);
    CHECK_NEAR(v2d_len(v2d_sub(c.pos, before)), 0.0, 1e-6); // com is now the pod centre
    CHECK(craft_has_command(&c));
}

// Every kind of leg, wherever it is dropped on a tank: the hinge hub lies on the tank's side and reaches
// into it (2026-12-02: one big leg, never a bar or a gap between tank and leg).
TEST(craft_leg_hub_on_hull) {
    static const int legs[6] = { P_LEGS, P_LEGS_S, P_LEGS_L, P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_XL };
    static const int tanks[3] = { P_TANK_2x2, P_TANK_2x8, P_TANK_1x2 };
    int g, t, k, s, placed = 0;
    for (g = 0; g < 6; g++)
        for (t = 0; t < 3; t++)
            for (k = -4; k <= 4; k++)
                for (s = 0; s < 2; s++) {
                    Craft c;
                    Vec2f h;
                    const PartDef *d = &g_parts[legs[g]];
                    float half = g_parts[tanks[t]].h * 0.5f, hub = LEG_HUB * d->w, hw = g_parts[tanks[t]].w * 0.5f;
                    int r, l;
                    memset(&c, 0, sizeof c);
                    r = blueprint_place_root(&c, tanks[t]);
                    l = blueprint_attach(&c, legs[g], r, s ? ATT_SIDE_L : ATT_SIDE_R, half * (float)k / 4.0f, 0);
                    CHECK(l > 0);
                    if (l <= 0) continue;
                    placed++;
                    for (int pass = 0; pass < 2; pass++) {   // as placed, and after a relayout
                        h = part_leg_hinge(&c.parts[l]);
                        CHECK_MSG(h.y - hub >= -half - 1e-3f || hub > half, "leg %d tank %d k %d hub hangs off the bottom", g, t, k);
                        CHECK(h.y + hub <= half + 1e-3f || hub > half);
                        CHECK(fabsf(h.x) - hub < hw - 0.1f * d->w);          // into the hull
                        CHECK(fabsf(h.x) < hw + 0.5f * d->w);
                        blueprint_layout(&c);
                    }
                }
    CHECK(placed == 6 * 3 * 9 * 2);
}

// Landing legs ease out and in: the foot follows smoothstep of the deploy fraction, so it
// starts and stops gently (a linear ramp jerked at both ends), still reaches the same
// fully-deployed spot, and moves monotonically.
TEST(craft_leg_foot_deploy_is_eased) {
    // One-piece leg: hinge LEG_HINGE*h above the part bottom, swings LEG_SWING outward from straight up.
    Part p;
    const PartDef *d = &g_parts[P_LEGS];
    float L = d->h * (1.0f - LEG_HINGE - LEG_TIP), prev;
    float Lo = L * (1.0f + LEG_REACH);   // fully out the leg is longer than stowed
    Vec2f h, f;
    int i;
    memset(&p, 0, sizeof p);
    p.def = P_LEGS;
    h = part_leg_hinge(&p);
    CHECK_NEAR(h.y, -d->h * 0.5f + d->h * LEG_HINGE, 1e-6);
    p.anim = 0.0f;
    f = part_leg_foot(&p);
    CHECK_NEAR(f.x, h.x, 1e-6);                                     // stowed: straight up
    CHECK_NEAR(f.y, h.y + L, 1e-6);
    CHECK(part_leg_foot(&p).y > p.y - d->h * 0.5f);                  // and above the part bottom
    p.anim = 1.0f;
    f = part_leg_foot(&p);
    CHECK_NEAR(f.x, h.x + Lo * sinf(LEG_SWING), 1e-5);              // full reach: outward and down
    CHECK_NEAR(f.y, h.y + Lo * cosf(LEG_SWING), 1e-5);
    CHECK((p.y - g_parts[p.def].h * 0.5f) - part_leg_foot(&p).y > 0.9f);                                // foot ends ~1 m below the part
    p.flip = 1;
    CHECK_NEAR(part_leg_hinge(&p).x, -h.x, 1e-6);                   // hub sinks into the hull on its own side
    CHECK_NEAR(part_leg_foot(&p).x, -h.x - Lo * sinf(LEG_SWING), 1e-5);  // mirrored leg swings left
    p.flip = 0;
    p.anim = 0.5f;
    f = part_leg_foot(&p);
    CHECK_NEAR(atan2f(f.x - h.x, f.y - h.y), LEG_SWING * 0.5f, 1e-4);   // eased curve symmetric at the middle
    p.anim = 0.05f;
    CHECK(part_leg_foot(&p).x - h.x < 0.06f);                       // slow start (linear would be ~0.18)
    p.anim = 0.95f;
    CHECK(part_leg_foot(&p).y - (h.y + Lo * cosf(LEG_SWING)) < 0.1f);   // slow finish (linear ~0.3)
    prev = h.y + L + 1e-3f;
    for (i = 0; i <= 20; i++) {
        p.anim = (float)i / 20.0f;
        CHECK(part_leg_foot(&p).y <= prev + 1e-6f);
        prev = part_leg_foot(&p).y;
    }
}
