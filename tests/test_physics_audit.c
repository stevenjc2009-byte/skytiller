// test_physics_audit.c - gravity, crash damage, wheel strength and jetpack in plain numbers (2026-12-02 audit).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/resources.h"
#include "sim/physics.h"
#include "sim/simint.h"

static World s_w;

static int one_part(int def) {
    Craft bp;
    int ci;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, def);
    ci = tf_spawn(&s_w, &bp);
    craft_recompute(&s_w.crafts[ci]);
    return ci;
}

// Real surface gravity of every body (m/s^2), and a pod dropped for 1 s falls at GM / r^2.
TEST(audit_gravity_every_body) {
    static const struct { int body; double g; } k[] = {
        {BODY_MERCURY, 3.70}, {BODY_MOON, 1.62}, {BODY_PHOBOS, 0.0057}, {BODY_DEIMOS, 0.0030}, {BODY_IO, 1.796},
        {BODY_EUROPA, 1.314}, {BODY_GANYMEDE, 1.428}, {BODY_CALLISTO, 1.235}, {BODY_EARTH, 9.81}, {BODY_VENUS, 8.87},
        {BODY_MARS, 3.72}, {BODY_TITAN, 1.352}};
    unsigned i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        const Body *b = &g_bodies[k[i].body];
        int ci = one_part(P_POD1);
        double top = b->radius < 3000.0 ? 300.0 : 3000.0, r, a;
        CHECK_NEAR(b->gm / (b->radius * b->radius), k[i].g, 0.02 * k[i].g);
        if (k[i].body == BODY_EARTH || k[i].body == BODY_VENUS || k[i].body == BODY_MARS || k[i].body == BODY_TITAN) top = 200000.0;   // above the air
        tf_place(&s_w, ci, k[i].body, 0.5, top, 0, 0.0, 0.0);
        r = v2d_len(tf_rel_pos(&s_w, ci));
        tf_run(&s_w, 1.0);
        a = v2d_len(tf_rel_vel(&s_w, ci));
        CHECK_MSG(fabs(a - b->gm / (r * r)) < 0.01 * a, "%s: fell at %.5f, GM/r^2 %.5f", b->name, a, b->gm / (r * r));
    }
}

// Pod on a 2x1 tank dropped flat on the pad at v m/s. Returns 1 if the pod lives.
static int drop_stack(double v, int *ex, double *spin, double *up) {
    Craft bp;
    int ci, i, p, k;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x1, p, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&s_w, &bp);
    craft_recompute(&s_w.crafts[ci]);
    tf_place(&s_w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, (double)s_w.crafts[ci].halfExtent + 0.1, 1, -v, 0.0);
    s_w.crafts[ci].sas = 0;
    *ex = 0;
    *spin = *up = 0.0;
    for (i = 0; i < 60 * 3; i++) {
        world_step(&s_w, TF_DT);
        for (k = 0; k < s_w.nevents; k++)
            if (s_w.events[k].type == EV_EXPLODE) (*ex)++;
        s_w.nevents = 0;
        if (*ex && s_w.crafts[ci].alive) {
            double vu = v2d_dot(tf_rel_vel(&s_w, ci), v2d_norm(tf_rel_pos(&s_w, ci)));
            if (fabs(s_w.crafts[ci].angv) > *spin) *spin = fabs(s_w.crafts[ci].angv);
            if (vu > *up) *up = vu;
        }
    }
    return s_w.crafts[ci].alive && tf_find(&s_w.crafts[ci], P_POD1) >= 0;
}

// A part that breaks takes part of the hit: a pod on a tank outlives a hit that breaks the tank, is not
// spun or thrown up by it, and still dies in a hard one. Before 2026-12-02 the pod died too.
TEST(audit_crash_eats_from_the_bottom) {
    int ex, alive;
    double spin, up;
    alive = drop_stack(7.0, &ex, &spin, &up);
    printf("  7 m/s: %d broke, pod %s, spin %.2f rad/s, up %.2f m/s\n", ex, alive ? "lives" : "lost", spin, up);
    CHECK(ex == 1);
    CHECK(alive);
    CHECK(spin < 0.3);
    CHECK(up < 2.5);   // the pod falls the tank's height on and bounces
    alive = drop_stack(20.0, &ex, &spin, &up);
    CHECK(ex == 2 && !alive);
}

// Reaction wheels: 4-7 N*m per kg of pod or probe (a sane 6), was 11-40.
TEST(audit_wheel_torque_per_mass) {
    int id, n = 0;
    for (id = 0; id < P_COUNT; id++) {
        const PartDef *d = &g_parts[id];
        double k;
        if (d->torque <= 0.0f || !part_buildable(id)) continue;
        k = (double)(d->torque / d->dryMass);
        n++;
        CHECK_MSG(k > 4.0 && k < 7.0, "%s: %.1f N*m per kg", d->name, k);
    }
    CHECK(n == 10);   // 9 before the rover cab (2026-12-07, 5.0 N*m per kg)
}

// The stick spins a small craft up to 1.5 rad/s and no faster; a faster spin is still stopped.
TEST(audit_stick_turn_rate_is_capped) {
    int ci = one_part(P_POD1);
    Craft *c = &s_w.crafts[ci];
    tf_place(&s_w, ci, BODY_EARTH, 0.7, 300000.0, 0, 0.0,
             sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3e5)));
    c->angv = 0.0;
    c->sas = 0;
    c->rotInput = 1.0f;
    tf_run(&s_w, 3.0);
    printf("  Acorn, 3 s of stick: %.2f rad/s\n", c->angv);
    CHECK(c->angv > 1.4 && c->angv < 1.55);
    c->rotInput = -1.0f;
    tf_run(&s_w, 3.0);
    CHECK(c->angv < -1.4 && c->angv > -1.55);
    c->angv = 6.0;
    c->rotInput = 1.0f;
    tf_run(&s_w, 0.5);
    CHECK_NEAR(c->angv, 6.0, 0.05);   // no more wheel that way
    c->rotInput = -1.0f;
    tf_run(&s_w, 0.1);
    CHECK_MSG(c->angv < 5.0, "spin %.2f", c->angv);   // 20 rad/s^2 the other way
}

// Jetpack: about 4 m/s^2 for 13.5 s (54 m/s in all), was 6.7 m/s^2 for 8 s.
TEST(audit_jetpack_strength) {
    Craft bp;
    int ci, as;
    Vec2d v0, v1;
    double a;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_MOON, 0.7, 40000.0, 0, 0.0, 0.0);
    as = world_eva(&s_w);
    CHECK(as >= 0);
    if (as < 0) return;
    v0 = tf_rel_vel(&s_w, as);
    world_step(&s_w, TF_DT);
    v0 = v2d_sub(tf_rel_vel(&s_w, as), v0);   // gravity alone
    s_w.crafts[as].throttle = 1.0f;
    v1 = tf_rel_vel(&s_w, as);
    world_step(&s_w, TF_DT);
    v1 = v2d_sub(tf_rel_vel(&s_w, as), v1);
    a = v2d_len(v2d_sub(v1, v0)) / TF_DT;
    printf("  jetpack %.2f m/s^2\n", a);
    CHECK_NEAR(a, 4.0, 0.2);
    CHECK_NEAR((double)(EVA_THRUST * EVA_FUEL_S) / (double)s_w.crafts[as].mass, 54.0, 3.0);
}
