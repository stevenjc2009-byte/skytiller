// test_warp_sun.c - power over a long time-warp step: sunlight counts for the whole step,
// not only for the spot where the step ends.
#include "test_resources_util.h"
#include "sim/orbit.h"
#include "sim/world_int.h"

#define MERC_R (g_bodies[BODY_MERCURY].radius + 60000.0)

// A probe with a solar drum, one battery and a lamp, coasting round Mercury. It starts
// `lead` seconds before it reaches angle `edge` (measured from the Sun direction).
static int orbiter(World *w, double edge, double lead) {
    Craft bp;
    Craft *c;
    double r = MERC_R, gm = g_bodies[BODY_MERCURY].gm, om = sqrt(gm / (r * r * r)), a;
    Vec2d s, rel, vel;
    int ci, lamp;
    mk(&bp, P_PROBE);
    add(&bp, P_SOLAR_DRUM, 0.0f, -0.8f, 0);
    add(&bp, P_BATT_PACK, 0.6f, 0.0f, 0);
    lamp = add(&bp, P_LIGHT_L, -0.6f, 0.0f, 1);
    bp.parts[lamp].state |= PS_DEPLOYED;
    ci = put(w, &bp);
    c = &w->crafts[ci];
    c->soi = BODY_MERCURY;
    s = v2d_norm(v2d_sub(body_pos(BODY_SUN, 0.0), body_pos(BODY_MERCURY, 0.0)));
    a = edge - om * lead;
    rel = v2d_scale(v2d_rot(s, a), r);
    vel = v2d_scale(v2d_perp(v2d_norm(rel)), sqrt(gm / r));
    c->pos = v2d_add(body_pos(BODY_MERCURY, 0.0), rel);
    c->vel = v2d_add(body_vel(BODY_MERCURY, 0.0), vel);
    orbit_from_state(&c->orbit, BODY_MERCURY, gm, rel, vel, 0.0);
    c->onRails = 1;
    return ci;
}

// Battery charge after `secs` on rails taken in `steps` equal warp steps.
static double charge_after(double edge, double lead, double secs, int steps, double start) {
    static World w;
    int ci = orbiter(&w, edge, lead), k;
    double have = pool(&w.crafts[ci], 0), h = secs / steps;
    res_pool_add(&w.crafts[ci], PC_EC, start - have);
    for (k = 0; k < steps; k++) {
        double t0 = w.time;
        w.time = t0 + h;
        world_move_rails(&w, ci, t0);
    }
    return pool(&w.crafts[ci], 0);
}

TEST(warpsun_long_step_matches_short_steps) {
    double th = asin(g_bodies[BODY_MERCURY].radius / MERC_R), in = SKY_PI - th, out = SKY_PI + th;
    double secs = 1000.0 / 6.0;                       // one frame at 10000x
    double cap, start, fine, coarse;
    static World w;
    int ci = orbiter(&w, in, 70.0);
    res_pool_get(&w.crafts[ci], PC_EC, &start, &cap);
    printf("  radius %.0f m: period %.0f s, shadow %.0f s", MERC_R,
           2.0 * SKY_PI / sqrt(g_bodies[BODY_MERCURY].gm / (MERC_R * MERC_R * MERC_R)),
           2.0 * th / sqrt(g_bodies[BODY_MERCURY].gm / (MERC_R * MERC_R * MERC_R)));
    puts("");
    // sunlit for 70 s, then in the shadow
    fine = charge_after(in, 70.0, secs, 1000, cap);
    coarse = charge_after(in, 70.0, secs, 1, cap);
    printf("  into shade: short steps %.1f, one step %.1f of %.1f EC\n", fine, coarse, cap);
    CHECK_NEAR(coarse, fine, 0.04 * cap);
    // in the shadow for 155 s, then sunlit
    start = 0.5 * cap;
    fine = charge_after(out, 155.0, secs, 1000, start);
    coarse = charge_after(out, 155.0, secs, 1, start);
    printf("  out of shade: short steps %.1f, one step %.1f of %.1f EC\n", fine, coarse, cap);
    CHECK_NEAR(coarse, fine, 0.04 * cap);
}
