// test_eva_pad.c - getting out of a ship that stands on the pad (or any ground): the astronaut
// appears at the pod's hatch (beside the pod, at the pod's height) and falls from there; he is not
// teleported down to the ground. (2026-12-06: "kick you out right at the door of the pod,
// and you should fall from there".) Owner lane-e.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/collide.h"
#include "sim/eva.h"
#include "sim/simint.h"

// Hatch point of the pod `pod` of craft c, world frame (eva_hatch_local).
static Vec2d hatch_point(const Craft *c, int pod) { return craft_local_to_world(c, eva_hatch_local(c, pod)); }

// A rocket whose stack is as wide as its pod all the way down (pod, tank 1x4, small engine): the
// hatch is then right at the pod's side.
static void narrow_rocket(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Distance from world point q to the rectangle of part p of craft c (0 = inside).
static double part_dist(const Craft *c, const Part *p, Vec2d q) {
    Vec2d rel = v2d_rot(v2d_sub(q, c->pos), -c->rot);
    double lx = rel.x + (double)(c->com.x - p->x), ly = rel.y + (double)(c->com.y - p->y);
    double ex = fabs(lx) - (double)part_w(p) * 0.5, ey = fabs(ly) - (double)part_h(p) * 0.5;
    if (ex < 0.0) ex = 0.0;
    if (ey < 0.0) ey = 0.0;
    return sqrt(ex * ex + ey * ey);
}

static double alt_of(const World *w, int ci) {
    Vec2d r = tf_rel_pos(w, ci);
    return collide_altitude(w->crafts[ci].soi, r);
}

// Run until the astronaut is grounded (or `max` steps); returns the step count.
static int fall_until_down(World *w, int astro, int max) {
    int i;
    for (i = 0; i < max && !w->crafts[astro].grounded; i++) { world_step(w, TF_DT); w->nevents = 0; }
    return i;
}

// Surface gravity of the body the craft stands on.
static double surf_g(const World *w, int ci) {
    const Body *b = &g_bodies[w->crafts[ci].soi];
    return b->gm / (b->radius * b->radius);
}

// Stand the rocket on `body` (Earth: the pad) and let it settle.
static int stand(World *w, const Craft *bp, int body) {
    int r = tf_spawn(w, bp);
    if (body != BODY_EARTH) tf_place(w, r, body, 0.7, (double)w->crafts[r].halfExtent + 0.3, 1, 0.0, 0.0);
    tf_run(w, 3.0);
    return r;
}

// Step out and check where he appears. `narrow`: the hatch is right at the pod's side. `minAlt`: the
// hatch is at least this high above the ground. Returns the astronaut (-1 = none).
static int check_spawn(World *w, int rocket, int narrow, double minAlt, const char *what) {
    Craft *c = &w->crafts[rocket];
    const Part *pp;
    Vec2d h, av, rv;
    Vec2f l;
    double d, alt;
    int pod = world_pod_nth(c, 0), astro, i;
    CHECK(c->grounded);
    if (pod < 0) { CHECK(pod >= 0); return -1; }
    pp = &c->parts[pod];
    h = hatch_point(c, pod);
    astro = world_eva(w);
    CHECK(astro >= 0);
    if (astro < 0) return -1;
    c = &w->crafts[rocket];
    d = v2d_len(v2d_sub(w->crafts[astro].pos, h));
    alt = alt_of(w, astro);
    {   // where he is, in the rocket's own frame (independent of eva_hatch_local)
        Vec2d rel = v2d_rot(v2d_sub(w->crafts[astro].pos, c->pos), -c->rot);
        l = v2f((float)rel.x + c->com.x, (float)rel.y + c->com.y);
    }
    printf("  EVA pad (%s): %.3f m from the hatch point, %.2f m above the ground, %.2f m right of the pod "
           "centre, %.3f m off the pod's height\n", what, d, alt, (double)(l.x - pp->x), (double)(l.y - pp->y));
    CHECK_MSG(d < 0.05, "spawned %.3f m from the hatch point", d);
    CHECK_MSG(fabsf(l.y - pp->y) < 0.05f, "spawned %.3f m off the pod's height", (double)(l.y - pp->y));
    CHECK_MSG(l.x > pp->x + part_w(pp) * 0.5f + 0.25f, "spawned inside / above the pod, x %.3f", (double)(l.x - pp->x));
    // independent of eva_hatch_local: never further out than the push-out limit (2 m) + gap + his half width
    CHECK_MSG(l.x < pp->x + part_w(pp) * 0.5f + 2.5f, "spawned %.3f m from the pod's side: not at the door",
              (double)(l.x - pp->x - part_w(pp) * 0.5f));
    if (narrow)   // the pod's side, not floating off: astronaut half width + a gap
        CHECK_MSG(l.x < pp->x + part_w(pp) * 0.5f + 0.5f, "spawned %.3f m from the pod's side",
                  (double)(l.x - pp->x - part_w(pp) * 0.5f));
    CHECK_MSG(alt > minAlt, "spawn only %.2f m above the ground: not at the pod's door", alt);
    CHECK(!w->crafts[astro].grounded);
    for (i = 0; i < c->nparts; i++)   // not inside any part of the ship
        if (!(c->parts[i].state & PS_DESTROYED))
            CHECK_MSG(part_dist(c, &c->parts[i], w->crafts[astro].pos) > 0.0, "spawned inside part %d", i);
    av = v2d_sub(w->crafts[astro].vel, c->vel);
    rv = tf_rel_vel(w, astro);
    CHECK_MSG(v2d_len(av) < 0.05, "starts %.3f m/s off the ship's velocity", v2d_len(av));
    CHECK_MSG(v2d_len(rv) < 0.5, "starts with %.3f m/s relative to the ground", v2d_len(rv));
    return astro;
}

// He falls from the hatch and ends standing on the ground, outside the ship.
static void check_fall(World *w, int rocket, int astro, const char *what) {
    Craft *c = &w->crafts[rocket], *a;
    int n, i;
    double alt, h0 = alt_of(w, astro), g = surf_g(w, rocket);
    double tFree = sqrt(2.0 * (h0 - 0.7) / g), tFall;
    n = fall_until_down(w, astro, 60 * 20);
    a = &w->crafts[astro];
    tFall = n * TF_DT;
    alt = alt_of(w, astro);
    printf("  EVA pad fall (%s): %.1f m up, down after %.2f s (free fall %.2f s), alive %d, alt %.2f m\n",
           what, h0, tFall, tFree, a->alive, alt);
    CHECK(a->alive);
    CHECK_MSG(a->grounded, "still not on the ground after %.1f s", tFall);
    CHECK_MSG(tFall > 0.8 * tFree, "down after %.2f s: not a fall from the pod (free fall %.2f s)", tFall, tFree);
    CHECK_MSG(tFall < 1.2 * tFree + 0.3, "fall took %.2f s (free fall %.2f s): caught on the hull?", tFall, tFree);
    CHECK_MSG(alt > 0.3 && alt < 1.3, "standing altitude %.2f m", alt);   // feet on the terrain
    for (i = 0; i < c->nparts; i++)
        if (!(c->parts[i].state & PS_DESTROYED))
            CHECK_MSG(part_dist(c, &c->parts[i], a->pos) > 0.0, "inside part %d", i);
    tf_run(w, 4.0);   // and he stays standing (a hop on the Moon is slow)
    printf("  EVA pad fall after 4 s: alive %d grounded %d alt %.2f\n", a->alive, a->grounded, alt_of(w, astro));
    CHECK(a->alive && a->grounded);
}

TEST(eva_pad_tall_rocket_appears_at_hatch) {
    static World w;
    Craft bp;
    narrow_rocket(&bp);
    check_spawn(&w, stand(&w, &bp, BODY_EARTH), 1, 5.0, "tall narrow stack");
}

TEST(eva_pad_wide_stack_hatch_clears_the_hull) {
    static World w;
    Craft bp;
    tf_ref2(&bp);   // pod 1.2 m wide on a 2 m heat shield / tank, a fin out to 1.5 m
    check_spawn(&w, stand(&w, &bp, BODY_EARTH), 0, 5.0, "wide stack");
}

// The wide stack on the Moon: dropped from the door right at the pod's skin he would land on the
// heat shield's ledge and never reach the ground; the hatch moves out past the hull so he does.
TEST(eva_moon_wide_stack_falls_past_the_hull_to_the_ground) {
    static World w;
    Craft bp;
    int rocket, astro;
    tf_ref2(&bp);
    rocket = stand(&w, &bp, BODY_MOON);
    astro = check_spawn(&w, rocket, 0, 3.0, "Moon, wide stack");
    if (astro >= 0) check_fall(&w, rocket, astro, "Moon, wide stack");
}

// A short stack on Earth: a fall he survives (impact below the suit's 8 m/s).
TEST(eva_pad_falls_and_stands_on_the_ground) {
    static World w;
    Craft bp;
    int pod, rocket, astro;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_1x1, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    rocket = stand(&w, &bp, BODY_EARTH);
    astro = check_spawn(&w, rocket, 1, 1.2, "Earth, short stack");
    if (astro >= 0) check_fall(&w, rocket, astro, "Earth, short stack");
}

// The tall stack on the Moon: the same fall in 1.6 m/s^2, survived.
TEST(eva_moon_tall_rocket_falls_and_stands_on_the_ground) {
    static World w;
    Craft bp;
    int rocket, astro;
    narrow_rocket(&bp);
    rocket = stand(&w, &bp, BODY_MOON);
    astro = check_spawn(&w, rocket, 1, 5.0, "Moon, tall narrow stack");
    if (astro >= 0) check_fall(&w, rocket, astro, "Moon, tall narrow stack");
}

// The tall stack on Earth: he leaves the hatch and drops under full gravity (no teleport, no float).
// What the landing does to him (the suit tolerates 8 m/s, a 7 m fall hits at 11) is physics, printed.
TEST(eva_pad_tall_rocket_drops_in_free_fall) {
    static World w;
    Craft bp;
    int rocket, astro, i;
    double g, h0, vUp, t = 0.5;
    Vec2d up;
    narrow_rocket(&bp);
    rocket = stand(&w, &bp, BODY_EARTH);
    g = surf_g(&w, rocket);
    astro = check_spawn(&w, rocket, 1, 5.0, "tall narrow stack, drop");
    if (astro < 0) return;
    h0 = alt_of(&w, astro);
    for (i = 0; i < (int)(t / TF_DT + 0.5); i++) { world_step(&w, TF_DT); w.nevents = 0; }
    up = v2d_norm(tf_rel_pos(&w, astro));
    vUp = v2d_dot(tf_rel_vel(&w, astro), up);
    printf("  EVA pad drop: after %.1f s vertical speed %.2f m/s (g t = %.2f), fell %.2f m (g t^2/2 = %.2f)\n", t,
           vUp, -g * t, h0 - alt_of(&w, astro), 0.5 * g * t * t);
    CHECK_MSG(fabs(vUp + g * t) < 0.15 * g * t, "vertical speed %.2f m/s after %.1f s", vUp, t);
    CHECK_MSG(fabs((h0 - alt_of(&w, astro)) - 0.5 * g * t * t) < 0.2 * 0.5 * g * t * t, "fell %.2f m", h0 - alt_of(&w, astro));
    CHECK(!w.crafts[astro].grounded);
    for (i = 0; i < 60 * 6 && w.crafts[astro].alive && !w.crafts[astro].grounded; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    printf("  EVA pad drop: 7 m fall on Earth ends alive=%d\n", w.crafts[astro].alive);
}

// Fall until grounded / dead / `max` steps; returns the hardest speed (m/s, relative to the body).
static double fall_peak_speed(World *w, int astro, int max) {
    double peak = 0.0;
    int i;
    for (i = 0; i < max && w->crafts[astro].alive && !w->crafts[astro].grounded; i++) {
        double s = v2d_len(tf_rel_vel(w, astro));
        if (s > peak) peak = s;
        world_step(w, TF_DT);
        w->nevents = 0;
    }
    return peak;
}

///lead 2026-12-07: the drop from the hatch must not kill him (the suit tolerates 8 m/s, a 7 m
// fall hits at 11) - but only that first fall. Later falls still do.
TEST(eva_hatch_drop_7m_on_earth_leaves_him_alive) {
    static World w;
    Craft bp;
    int rocket, astro;
    double peak;
    narrow_rocket(&bp);
    rocket = stand(&w, &bp, BODY_EARTH);
    astro = check_spawn(&w, rocket, 1, 5.0, "hatch drop alive");
    if (astro < 0) return;
    peak = fall_peak_speed(&w, astro, 60 * 8);
    printf("  EVA hatch drop: hardest speed %.2f m/s (suit tolerance %.1f), alive %d grounded %d\n", peak,
           (double)g_parts[P_ASTRONAUT].crashTol, w.crafts[astro].alive, w.crafts[astro].grounded);
    CHECK_MSG(peak > (double)g_parts[P_ASTRONAUT].crashTol + 1.0, "drop too gentle to prove anything: %.2f m/s", peak);
    CHECK(w.crafts[astro].alive);
    CHECK(w.crafts[astro].grounded);
}

TEST(eva_later_20m_free_fall_still_kills_him) {
    static World w;
    Craft bp;
    int rocket, astro;
    double ang, peak;
    narrow_rocket(&bp);
    rocket = stand(&w, &bp, BODY_EARTH);
    astro = check_spawn(&w, rocket, 1, 5.0, "later fall");
    if (astro < 0) return;
    fall_peak_speed(&w, astro, 60 * 8);
    CHECK(w.crafts[astro].alive && w.crafts[astro].grounded);
    tf_run(&w, 1.0);
    CHECK(w.crafts[astro].alive);
    ang = atan2(tf_rel_pos(&w, astro).y, tf_rel_pos(&w, astro).x);
    tf_place(&w, astro, BODY_EARTH, ang, 20.0, 1, 0.0, 0.0);   // a second fall, from 20 m, later
    peak = fall_peak_speed(&w, astro, 60 * 8);
    printf("  EVA later fall: hardest speed %.2f m/s, alive %d\n", peak, w.crafts[astro].alive);
    CHECK(peak > 15.0);
    CHECK(!w.crafts[astro].alive);
}

TEST(eva_hatch_grace_runs_out_after_a_few_seconds_in_the_air) {
    static World w;
    Craft bp;
    int rocket, astro;
    double ang, peak;
    narrow_rocket(&bp);
    rocket = stand(&w, &bp, BODY_EARTH);
    astro = check_spawn(&w, rocket, 1, 5.0, "grace timer");
    if (astro < 0) return;
    ang = atan2(tf_rel_pos(&w, astro).y, tf_rel_pos(&w, astro).x);
    tf_place(&w, astro, BODY_EARTH, ang, 1500.0, 1, 0.0, 0.0);   // never touches the ground first
    tf_run(&w, 9.0);
    CHECK(w.crafts[astro].alive && !w.crafts[astro].grounded);
    ang = atan2(tf_rel_pos(&w, astro).y, tf_rel_pos(&w, astro).x);
    tf_place(&w, astro, BODY_EARTH, ang, 20.0, 1, 0.0, 0.0);
    peak = fall_peak_speed(&w, astro, 60 * 8);
    printf("  EVA grace timer: 9 s after the hatch, a 20 m fall hits at %.2f m/s, alive %d\n", peak, w.crafts[astro].alive);
    CHECK(!w.crafts[astro].alive);
}

TEST(eva_low_pod_hatch_still_reaches_ground) {
    // a pod that stands on the pad (hatch about at ground level): out and standing at once, and the
    // board / walk tests of the old behaviour still hold.
    static World w;
    Craft bp;
    int rocket, astro, pod;
    Vec2d h;
    blueprint_clear(&bp);
    blueprint_attach(&bp, P_CHUTE, blueprint_place_root(&bp, P_POD1), ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    pod = world_pod_nth(&w.crafts[rocket], 0);
    h = hatch_point(&w.crafts[rocket], pod);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    printf("  EVA low pod: spawn %.3f m from hatch, alt %.2f m\n",
           v2d_len(v2d_sub(w.crafts[astro].pos, h)), alt_of(&w, astro));
    CHECK(v2d_len(v2d_sub(w.crafts[astro].pos, h)) < 0.9);
    tf_run(&w, 1.0);
    CHECK(w.crafts[astro].alive && w.crafts[astro].grounded);
}

// The hatch sits past the widest part under the pod (about 2 m out on the reference rocket): he can
// still turn round and climb straight back in.
TEST(eva_in_space_can_board_straight_away) {
    static World w;
    Craft bp;
    int rocket, astro, ok;
    tf_ref2(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 7800.0);
    tf_run(&w, 0.5);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    ok = world_board(&w);
    CHECK_MSG(ok == 1, "could not board straight after stepping out");
    CHECK(w.active == rocket && w.crafts[rocket].crew == 1);
}

TEST(eva_in_space_spawns_at_hatch_with_ship_velocity) {
    static World w;
    Craft bp;
    int rocket, astro, pod;
    Vec2d h;
    tf_ref2(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 7800.0);
    tf_run(&w, 0.5);
    pod = world_pod_nth(&w.crafts[rocket], 0);
    h = hatch_point(&w.crafts[rocket], pod);
    astro = world_eva(&w);
    CHECK(astro >= 0);
    if (astro < 0) return;
    CHECK_MSG(v2d_len(v2d_sub(w.crafts[astro].pos, h)) < 0.05, "off the hatch by %.3f m",
              v2d_len(v2d_sub(w.crafts[astro].pos, h)));
    CHECK(v2d_len(v2d_sub(w.crafts[astro].vel, w.crafts[rocket].vel)) < 0.05);
}
