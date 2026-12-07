// test_audit_aueva.c - EVA / astronaut property audit (agent aueva): world full at 24 crafts, the jetpack with
// an empty tank, ladders whose host or part goes away, walking over the +-pi seam of every body with a surface,
// a dead astronaut, determinism. Crew conservation over random exit / board / transfer / undock is already
// in test_audit_aufiz.c; the hatch mirror of a turned pod is test_audit_auinv3.c.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/collide.h"
#include "sim/dock.h"
#include "sim/eva.h"
#include "sim/simint.h"

static World w;

static int fin2(Vec2d a) { return isfinite(a.x) && isfinite(a.y); }

// Crafts of a kind alive in w.
static int count_kind(int kind) { return tf_count(&w, kind); }

// ---------------------------------------------------------------- full world
// 24 slots all taken by crewed rockets and astronauts: getting out must say no and change nothing.
TEST(aueva_eva_refused_cleanly_when_the_world_is_full_of_crewed_craft) {
    Craft bp, copy;
    int i, seatsBefore, crewBefore, activeBefore;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    tf_spawn(&w, &bp);
    tf_place(&w, w.active, BODY_EARTH, 1.0, 300000.0, 0, 0.0, 0.0);
    copy = w.crafts[w.active];
    for (i = 1; i < WORLD_MAX_CRAFTS; i++) {
        int k = world_add_craft(&w, &copy);   // each one crewed like the first
        CHECK(k == i);
    }
    CHECK(count_kind(-1) == WORLD_MAX_CRAFTS);
    crewBefore = w.crafts[w.active].crew;
    activeBefore = w.active;
    CHECK(crewBefore > 0);
    crew_sync(&w.crafts[w.active]);
    seatsBefore = w.crafts[w.active].parts[0].seated;
    CHECK(world_eva(&w) == -1);
    CHECK(w.active == activeBefore);
    CHECK(w.crafts[w.active].crew == crewBefore);
    CHECK(w.crafts[w.active].parts[0].seated == seatsBefore);
    CHECK(count_kind(-1) == WORLD_MAX_CRAFTS);
    CHECK(count_kind(CRAFT_ASTRONAUT) == 0);
}

// Full of astronauts but one rocket: the astronaut slots are never evicted, so the exit is refused.
TEST(aueva_eva_refused_when_the_world_is_full_of_astronauts) {
    Craft bp;
    int i, rocket, crewBefore;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_EARTH, 1.0, 300000.0, 0, 0.0, 0.0);
    for (i = 1; i < WORLD_MAX_CRAFTS; i++) {
        Craft a;
        memset(&a, 0, sizeof a);
        a.alive = 1;
        a.kind = CRAFT_ASTRONAUT;
        a.nparts = 1;
        a.parts[0].def = P_ASTRONAUT;
        a.parts[0].parent = -1;
        a.parts[0].attach = ATT_ROOT;
        a.parts[0].stage = -1;
        craft_recompute(&a);
        a.pos = w.crafts[rocket].pos;
        a.soi = BODY_EARTH;
        CHECK(world_add_craft(&w, &a) == i);
    }
    crewBefore = w.crafts[rocket].crew;
    CHECK(world_eva(&w) == -1);
    CHECK(w.active == rocket && w.crafts[rocket].crew == crewBefore);
    CHECK(count_kind(CRAFT_ASTRONAUT) == WORLD_MAX_CRAFTS - 1);
}

// ---------------------------------------------------------------- jetpack
// Standing on the Moon and sliding at 3 m/s: with the jetpack button held but the tank empty he is
// planted like any standing astronaut (eva_ground brakes when the pack is not burning).
TEST(aueva_empty_jetpack_with_button_held_does_not_skate) {
    Craft bp;
    int rocket, a, i;
    double vt = 0.0;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_MOON, 0.7, 1.0, 1, 0.0, 0.0);
    tf_run(&w, 3.0);
    a = world_eva(&w);
    CHECK(a >= 0);
    if (a < 0) return;
    tf_run(&w, 8.0);
    CHECK(w.crafts[a].grounded);
    {
        Vec2d r = tf_rel_pos(&w, a), t = v2d(-r.y, r.x);
        t = v2d_norm(t);
        w.crafts[a].vel = v2d_add(w.crafts[a].vel, v2d_scale(t, 3.0));
    }
    w.crafts[a].evaFuel = 0.0f;
    w.crafts[a].throttle = 1.0f;
    for (i = 0; i < 120; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    {
        Vec2d r = tf_rel_pos(&w, a), v = tf_rel_vel(&w, a), t = v2d_norm(v2d(-r.y, r.x));
        vt = v2d_dot(v, t);
    }
    CHECK_MSG(fabs(vt) < 0.3, "empty pack, button held: still sliding at %.2f m/s after 2 s", vt);
}

// The pack pushes along his head, whatever way he is turned, and spends fuel in proportion.
TEST(aueva_jetpack_pushes_along_the_head_and_burns_fuel) {
    Craft bp;
    int rocket, a, i;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_EARTH, 1.0, 5.0e6, 0, 0.0, 0.0);
    a = world_eva(&w);
    CHECK(a >= 0);
    if (a < 0) return;
    {
        static const double rots[4] = { 0.0, 1.2, -2.0, 3.0 };
        int k;
        for (k = 0; k < 4; k++) {
            Craft *c = &w.crafts[a];
            Vec2d v0, v1, head;
            float f0;
            c->rot = rots[k];
            c->angv = 0.0;
            c->sas = 0;
            c->evaFuel = EVA_FUEL_S;
            v0 = tf_rel_vel(&w, a);
            f0 = c->evaFuel;
            c->throttle = 0.5f;
            for (i = 0; i < 60; i++) { c->rot = rots[k]; c->angv = 0.0; world_step(&w, TF_DT); w.nevents = 0; }
            c->throttle = 0.0f;
            v1 = v2d_sub(tf_rel_vel(&w, a), v0);
            head = v2d(-sin(rots[k]), cos(rots[k]));
            CHECK_MSG(v2d_dot(v1, head) > 0.9 * v2d_len(v1) && v2d_len(v1) > 0.5, "rot %.1f: dv (%.3f %.3f) not along the head (%.3f %.3f)",
                      rots[k], v1.x, v1.y, head.x, head.y);
            CHECK_MSG(fabs((double)(f0 - c->evaFuel) - 0.5) < 0.02, "rot %.1f: burnt %.3f s of fuel in 1 s at half throttle", rots[k],
                      (double)(f0 - c->evaFuel));
        }
    }
}

// ---------------------------------------------------------------- ladders
static int ladder_rig(int inSpace, int *rocketOut, int *lad) {
    Craft bp;
    int pod, tank, rocket, a;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, tank, ATT_BOTTOM, 0.0f, 0);
    *lad = blueprint_attach(&bp, P_LADDER, tank, ATT_SIDE_R, 0.0f, 0);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    if (inSpace) {
        tf_place(&w, rocket, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 0.0);
        w.crafts[rocket].sas = 0;
    }
    tf_run(&w, 0.5);
    a = world_eva(&w);
    if (a < 0) return -1;
    *rocketOut = rocket;
    *lad = tf_find(&w.crafts[rocket], P_LADDER);
    return a;
}

// Put the astronaut against the ladder and let him grab it.
static int grab(int a, int rocket, int lad) {
    Craft *r = &w.crafts[rocket];
    int i;
    w.active = a;
    w.crafts[a].pos = craft_local_to_world(r, v2f(r->parts[lad].x + 0.2f, r->parts[lad].y));
    w.crafts[a].vel = craft_point_vel(r, v2f(r->parts[lad].x, r->parts[lad].y));
    w.crafts[a].evaClimb = 1.0f;
    for (i = 0; i < 10 && !w.crafts[a].evaHost; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    w.crafts[a].evaClimb = 0.0f;
    return w.crafts[a].evaHost != 0;
}

// The host craft disappears (docked into another ship, evicted, destroyed): he lets go and drifts on
// with the speed he had, no NaN, nothing stuck.
TEST(aueva_ladder_host_gone_lets_go_and_coasts) {
    int rocket, lad, a, i;
    Vec2d p0, v0;
    a = ladder_rig(1, &rocket, &lad);
    CHECK(a >= 0);
    if (a < 0) return;
    CHECK(grab(a, rocket, lad));
    p0 = w.crafts[a].pos;
    v0 = w.crafts[a].vel;
    w.crafts[rocket].alive = 0;
    for (i = 0; i < 60; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[a].evaHost == 0);
    CHECK(fin2(w.crafts[a].pos) && fin2(w.crafts[a].vel));
    // one second of 200 km orbit: gravity turns the velocity by about 9 m/s, not more
    CHECK_MSG(v2d_len(v2d_sub(w.crafts[a].vel, v0)) < 12.0, "speed changed by %.3f m/s after the host vanished",
              v2d_len(v2d_sub(w.crafts[a].vel, v0)));
    CHECK_MSG(fabs(v2d_len(v2d_sub(w.crafts[a].pos, p0)) - v2d_len(v0)) < 15.0, "moved %.1f m in 1 s, was doing %.1f m/s",
              v2d_len(v2d_sub(w.crafts[a].pos, p0)), v2d_len(v0));
}

// The ladder part is shot off: the grip is let go, the state is clean, and the astronaut is not left
// pinned to the dead part (he keeps the speed of the ladder).
TEST(aueva_ladder_part_destroyed_clears_the_grip) {
    int rocket, lad, a, i;
    a = ladder_rig(1, &rocket, &lad);
    CHECK(a >= 0);
    if (a < 0) return;
    CHECK(grab(a, rocket, lad));
    w.crafts[rocket].parts[lad].state |= PS_DESTROYED;
    w.crafts[rocket].needSplit = 1;
    for (i = 0; i < 30; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[a].evaHost == 0);
    CHECK(eva_climbing(&w.crafts[a]) == 0);
    CHECK(fin2(w.crafts[a].pos) && fin2(w.crafts[a].vel));
    // the stale grip must not pull him back: the broken ladder is gone, so holding the pad up grabs nothing
    w.crafts[a].evaClimb = 1.0f;
    for (i = 0; i < 60; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[a].evaHost == 0);
}

// ---------------------------------------------------------------- walking over the seam
// On every body with a surface: walk right for 30 s starting just below angle +pi, then left back over
// the seam. Never NaN, never ungrounded for long, never sinking or hopping out of the terrain.
static void walk_seam(int body) {
    Craft bp;
    int rocket, a, i, dir, ungrounded = 0, bad = 0, steps = 0;
    double R = g_bodies[body].radius, maxDev = 0.0, startAng;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, body, SKY_PI - 20.0 / R, 1.0, 1, 0.0, 0.0);
    tf_run(&w, 3.0);
    a = world_eva(&w);
    CHECK_MSG(a >= 0, "body %d: no astronaut", body);
    if (a < 0) return;
    for (i = 0; i < 60 * 400 && !(w.crafts[a].grounded && w.crafts[a].restFrames > 30); i++) {   // the hatch drop is slow on a small body
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    CHECK_MSG(w.crafts[a].grounded, "body %d: still in the air after 400 s", body);
    startAng = atan2(tf_rel_pos(&w, a).y, tf_rel_pos(&w, a).x);
    for (dir = 1; dir >= -1; dir -= 2) {
        w.crafts[a].evaWalkDir = dir;
        for (i = 0; i < 60 * 30; i++) {
            Vec2d r;
            double ang, alt;
            world_step(&w, TF_DT);
            w.nevents = 0;
            if (!w.crafts[a].alive) { bad++; break; }
            r = tf_rel_pos(&w, a);
            if (!fin2(r) || !fin2(w.crafts[a].vel)) { bad++; break; }
            ang = atan2(r.y, r.x);
            alt = v2d_len(r) - R - terrain_surface(body, ang);
            if (fabs(alt - 0.0) > maxDev) maxDev = fabs(alt);
            steps++;
            if (!w.crafts[a].grounded) ungrounded++;
        }
    }
    (void)startAng;
    CHECK_MSG(!bad, "body %d: astronaut dead or NaN while walking over the seam", body);
    CHECK_MSG(ungrounded < steps / 50, "body %d: ungrounded %d of %d steps", body, ungrounded, steps);
    CHECK_MSG(maxDev < 60.0, "body %d: strayed %.1f m from the ground", body, maxDev);
    printf("  seam walk body %d: %d steps, ungrounded %d, max |alt| %.2f\n", body, steps, ungrounded, maxDev);
}

TEST(aueva_walk_over_the_pi_seam_on_every_surface_body) {
    int b;
    for (b = 1; b < BODY_COUNT; b++)
        if (g_bodies[b].hasSurface) walk_seam(b);
}

// ---------------------------------------------------------------- death
// A fatal fall: the astronaut is gone, the ship keeps its crew count, and getting out / boarding with
// the dead slot active changes nothing and does not crash.
TEST(aueva_dead_astronaut_leaves_the_crew_count_alone) {
    Craft bp;
    int rocket, a, i, crew;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_EARTH, 1.0, 300.0, 1, 0.0, 0.0);
    w.crafts[rocket].sas = 0;
    a = world_eva(&w);
    CHECK(a >= 0);
    if (a < 0) return;
    crew = w.crafts[rocket].crew;
    for (i = 0; i < 60 * 30 && w.crafts[a].alive; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK_MSG(!w.crafts[a].alive, "a 300 m fall did not kill him");
    CHECK(w.crafts[rocket].crew == crew);
    CHECK(world_board(&w) == 0);
    CHECK(world_eva(&w) == -1);
    CHECK(world_plant_flag(&w) == 0);
    for (i = 0; i < 60; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[rocket].crew == crew);
}

// ---------------------------------------------------------------- determinism
static void run_eva_script(Craft *out) {
    Craft bp;
    int rocket, a, i;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_place(&w, rocket, BODY_MOON, 2.0, 1.0, 1, 0.0, 0.0);
    tf_run(&w, 2.0);
    a = world_eva(&w);
    for (i = 0; i < 600; i++) {
        w.crafts[a].evaWalkDir = (i / 150) % 2 ? -1 : 1;
        w.crafts[a].throttle = (i % 200) > 150 ? 1.0f : 0.0f;
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    *out = w.crafts[a];
}

TEST(aueva_eva_walk_and_jetpack_are_deterministic) {
    static Craft x, y;
    run_eva_script(&x);
    run_eva_script(&y);
    CHECK(memcmp(&x.pos, &y.pos, sizeof x.pos) == 0);
    CHECK(memcmp(&x.vel, &y.vel, sizeof x.vel) == 0);
    CHECK(x.rot == y.rot && x.evaFuel == y.evaFuel);
}

// ---------------------------------------------------------------- standing on a ship
// Dropped onto the top of a landed ship (a tank 2x4 with a pod) he must come to rest on it: not sink
// into the hull, not bounce away, finite.
TEST(aueva_astronaut_dropped_on_a_landed_ship_stays_on_top) {
    Craft bp;
    int pod, tank, rocket, a, i, top;
    Craft *r;
    Vec2d rel;
    double topY, maxIn = 0.0;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, tank, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    rocket = tf_spawn(&w, &bp);
    tf_run(&w, 4.0);
    a = world_eva(&w);
    CHECK(a >= 0);
    if (a < 0) return;
    tf_run(&w, 5.0);   // the pass-through of a pair that has just split (NC_GRACE) must be over, and he is down
    r = &w.crafts[rocket];
    top = tf_find(r, P_POD1);
    topY = (double)r->parts[top].y + (double)g_parts[P_POD1].h * 0.5;
    // 1 m above the pod, over its middle, both at rest (Earth: the ship stands on its engine on the pad)
    w.crafts[a].pos = craft_local_to_world(r, v2f(r->parts[top].x, (float)(topY + 1.0)));
    w.crafts[a].vel = r->vel;
    w.crafts[a].rot = r->rot;
    w.crafts[a].angv = 0.0;
    w.crafts[a].evaGraceT = 0.0;
    for (i = 0; i < 60 * 8; i++) {
        double depth;
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (!w.crafts[a].alive) break;
        rel = v2d_rot(v2d_sub(w.crafts[a].pos, r->pos), -r->rot);
        depth = topY - ((double)rel.y + (double)r->com.y) + 0.5 * (double)g_parts[P_ASTRONAUT].h;   // > 0: feet below the pod top
        if (depth > maxIn) maxIn = depth;
    }
    printf("  on the ship: alive %d, deepest feet %.2f m below the pod top, grounded %d\n", w.crafts[a].alive, maxIn,
           w.crafts[a].grounded);
    CHECK(w.crafts[a].alive);
    CHECK(fin2(w.crafts[a].pos));
    CHECK_MSG(maxIn < 0.5, "sank %.2f m into the hull", maxIn);
}
