// test_com_shift.c - when a spinning craft's mass changes (fuel burnt, stage dropped) its
// centre of mass moves inside it; the new com must take the velocity of that body point
// (v + omega x d), or the craft gains / loses speed out of nothing.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/physics.h"

// Spinning ref2 rocket coasting 50 km above Earth (no air).
static int spinning_ref2(World *w, double angv) {
    Craft bp;
    int ci;
    tf_ref2(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, BODY_EARTH, 0.3, 50000.0, 0, 0.0, 1500.0);
    w->crafts[ci].angv = angv;
    w->crafts[ci].sas = 0;
    w->crafts[ci].throttle = 0.0f;
    return ci;
}

// craft_recompute after draining fuel: the com velocity equals the old velocity of the
// body point where the new com is. Before: the velocity was left unchanged.
TEST(com_shift_recompute_keeps_point_velocity) {
    static World w;
    Craft before;
    Vec2d want, moved;
    int ci = spinning_ref2(&w, 2.0), t;
    Craft *c = &w.crafts[ci];
    t = tf_find(c, P_TANK_2x8);
    CHECK(t >= 0);
    before = *c;
    c->parts[t].fuel *= 0.5f;
    craft_recompute(c);
    moved = v2d_sub(c->pos, before.pos);
    want = craft_point_vel(&before, c->com);
    printf("  com moved %.3f m, vel error %.6f m/s (uncorrected would be %.3f)\n", v2d_len(moved),
           v2d_len(v2d_sub(c->vel, want)), v2d_len(v2d_sub(before.vel, want)));
    CHECK_MSG(v2d_len(moved) > 0.5, "com moved only %.3f m", v2d_len(moved));
    CHECK_MSG(v2d_len(v2d_sub(c->vel, want)) < 1e-6, "vel error %.6f m/s",
              v2d_len(v2d_sub(c->vel, want)));
}

// One physics step of a spinning craft burning its engine: the com velocity changes by
// thrust + gravity + omega x (com shift from the fuel burnt), nothing else.
TEST(com_shift_burn_step_while_spinning) {
    static World w;
    Craft before;
    Vec2d dir, g, r, want, d;
    double R;
    int ci = spinning_ref2(&w, 3.0);
    Craft *c = &w.crafts[ci];
    world_stage(&w);   // first stage: the Heron lights
    c->throttle = 1.0f;
    before = *c;
    physics_step(&w, ci, w.time, TF_DT);
    CHECK(c->thrustNow > 0.0f);
    dir = v2d(-sin(before.rot), cos(before.rot));
    r = v2d_sub(c->pos, body_pos(c->soi, w.time + TF_DT));
    r = v2d_sub(r, v2d_scale(v2d_sub(c->vel, body_vel(c->soi, w.time + TF_DT)), TF_DT));
    R = v2d_len(r);
    g = v2d_scale(r, -g_bodies[c->soi].gm / (R * R * R));
    d = v2d_rot(v2d((double)c->com.x - (double)before.com.x, (double)c->com.y - (double)before.com.y),
                before.rot);
    want = v2d_sub(before.vel, body_vel(c->soi, w.time));
    want = v2d_add(want, v2d(-before.angv * d.y, before.angv * d.x));
    want = v2d_add(want, v2d_scale(v2d_add(g, v2d_scale(dir, (double)c->thrustNow / (double)c->mass)),
                                   TF_DT));
    want = v2d_add(want, body_vel(c->soi, w.time + TF_DT));
    printf("  burn step: com shift %.5f m, vel error %.6f m/s (omega x shift %.5f m/s)\n",
           v2d_len(d), v2d_len(v2d_sub(c->vel, want)), 3.0 * v2d_len(d));
    CHECK_MSG(v2d_len(d) > 1e-4, "com shift only %.6f m", v2d_len(d));
    CHECK_MSG(v2d_len(v2d_sub(c->vel, want)) < 1e-4, "vel error %.6f m/s",
              v2d_len(v2d_sub(c->vel, want)));
}

// A spinning craft that decouples: total linear momentum is the same before and after
// (the separation impulses are equal and opposite).
TEST(com_shift_spinning_decouple_keeps_momentum) {
    static World w;
    Vec2d p0, p1;
    double m0, m1 = 0.0;
    int ci = spinning_ref2(&w, 2.0), i, n = 0;
    p0 = v2d_scale(w.crafts[ci].vel, (double)w.crafts[ci].mass);
    m0 = (double)w.crafts[ci].mass;
    world_stage(&w);   // Heron
    world_stage(&w);   // lower decoupler
    p1 = v2d(0.0, 0.0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w.crafts[i].alive) {
            p1 = v2d_add(p1, v2d_scale(w.crafts[i].vel, (double)w.crafts[i].mass));
            m1 += (double)w.crafts[i].mass;
            n++;
        }
    printf("  decouple while spinning: %d crafts, mass %.1f -> %.1f kg, momentum error %.3f kg m/s "
           "(of %.0f)\n", n, m0, m1, v2d_len(v2d_sub(p1, p0)), v2d_len(p0));
    CHECK(n >= 2);
    CHECK_NEAR(m1, m0, 1.0);
    CHECK_MSG(v2d_len(v2d_sub(p1, p0)) < 1e-6 * v2d_len(p0) + 1.0, "momentum error %.3f",
              v2d_len(v2d_sub(p1, p0)));
}
