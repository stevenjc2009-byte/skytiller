// test_ladder.c - an EVA astronaut can grab a ladder part of another craft, climb along its
// axis, hold still on it, let go with the jetpack, and ignores ladders it does not touch.
#include <math.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/collide.h"
#include "sim/terrain.h"

typedef struct { int rocket, astro, lad; } LadRig;

// Pod / tank 2x4 / Lumen with a ladder on the tank's right side, plus an astronaut out of the pod.
static float s_off;   // ladder attach offset on the tank (m from its centre; -1 = flush with the bottom)

static int rig(World *w, LadRig *g, int ladderDef, int inSpace, double rot) {
    Craft bp;
    Craft *r;
    int pod, tank;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, tank, ATT_BOTTOM, 0.0f, 0);
    g->lad = blueprint_attach(&bp, ladderDef, tank, ATT_SIDE_R, s_off, 0);
    s_off = 0.0f;
    blueprint_autostage(&bp);
    if (g->lad < 0) return 0;
    g->rocket = tf_spawn(w, &bp);
    r = &w->crafts[g->rocket];
    if (inSpace) {
        tf_place(w, g->rocket, BODY_EARTH, 1.0, 200000.0, 0, 0.0, 0.0);
        r->sas = 0;
        r->rot = rot;
    }
    tf_run(w, 0.5);
    g->astro = world_eva(w);
    if (g->astro < 0) return 0;
    r = &w->crafts[g->rocket];
    g->lad = tf_find(r, ladderDef);
    return g->lad >= 0;
}

// Local (rocket frame) position of world point q.
static Vec2d local_of(const Craft *c, Vec2d q) {
    Vec2d rel = v2d_rot(v2d_sub(q, c->pos), -c->rot);
    return v2d((double)c->com.x + rel.x, (double)c->com.y + rel.y);
}

// Put the astronaut on the ladder at axis offset s (m from centre), nudged `side` m out.
static void put_on_ladder(World *w, LadRig *g, double s, double side) {
    Craft *r = &w->crafts[g->rocket], *a = &w->crafts[g->astro];
    const Part *p = &r->parts[g->lad];
    Vec2f l = v2f(p->x + (float)side, p->y + (float)s);
    a->pos = craft_local_to_world(r, l);
    a->vel = craft_point_vel(r, l);
    a->rot = r->rot;
    a->angv = r->angv;
    a->grounded = 0;
    a->evaHost = 0;
}

TEST(ladder_climb_up_stops_at_top) {
    static World w;
    LadRig g;
    Craft *r, *a;
    const Part *p;
    double h, y0, y1, ly, alt0 = 0.0;
    int i, grabbed = 0;
    if (!rig(&w, &g, P_LADDER, 0, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    p = &r->parts[g.lad];
    h = (double)g_parts[P_LADDER].h;
    put_on_ladder(&w, &g, -h * 0.5 + 0.1, 0.1);
    y0 = local_of(r, a->pos).y;
    a->evaClimb = 1.0f;
    for (i = 0; i < 60 * 6; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (a->evaHost && !grabbed) alt0 = a->altitude;
        if (a->evaHost) grabbed = 1;
    }
    y1 = local_of(r, a->pos).y;
    ly = y1 - (double)p->y;
    CHECK(grabbed);
    // the HUD altitude follows the climb (it stayed frozen at the grab height, 2026-12-01)
    CHECK_MSG((double)a->altitude - alt0 > 1.4, "altitude %.2f -> %.2f while climbing", alt0, (double)a->altitude);
    CHECK_MSG(y1 - y0 > 1.5, "climbed only %.3f m", y1 - y0);
    CHECK_MSG(ly <= h * 0.5 + 0.01, "overshot the top: %.3f > %.3f", ly, h * 0.5);
    CHECK_MSG(ly > h * 0.5 - 0.05, "did not reach the top: %.3f", ly);
    CHECK(a->evaHost != 0);   // still holding on at the top
}

TEST(ladder_holds_position_10s) {
    static World w;
    LadRig g;
    Craft *r, *a;
    Vec2d l0, l1;
    int i;
    if (!rig(&w, &g, P_LADDER, 0, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    put_on_ladder(&w, &g, 0.0, 0.1);
    a->evaClimb = 1.0f;
    world_step(&w, TF_DT);       // grab
    CHECK(a->evaHost != 0);
    a->evaClimb = 0.0f;
    l0 = local_of(r, a->pos);
    for (i = 0; i < 600; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    l1 = local_of(r, a->pos);
    CHECK_MSG(fabs(l1.y - l0.y) < 0.01 && fabs(l1.x - l0.x) < 0.01,
              "slid %.4f, %.4f m in 10 s", l1.x - l0.x, l1.y - l0.y);
    CHECK(a->evaHost != 0);
}

TEST(ladder_let_go_falls) {
    static World w;
    LadRig g;
    Craft *a;
    double alt0, alt1;
    int i;
    if (!rig(&w, &g, P_LADDER, 0, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    a = &w.crafts[g.astro];
    put_on_ladder(&w, &g, 0.5, 0.1);
    a->evaClimb = 1.0f;
    world_step(&w, TF_DT);
    CHECK(a->evaHost != 0);
    a->evaClimb = 0.0f;
    alt0 = collide_altitude(a->soi, tf_rel_pos(&w, g.astro));
    a->throttle = 1.0f;          // jetpack on: lets go
    world_step(&w, TF_DT);
    a->throttle = 0.0f;
    CHECK(a->evaHost == 0);
    for (i = 0; i < 30; i++) {   // freefall for 0.5 s with no input
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    alt1 = collide_altitude(a->soi, tf_rel_pos(&w, g.astro));
    CHECK(a->evaHost == 0);
    CHECK_MSG(alt0 - alt1 > 0.4, "altitude %.3f -> %.3f: did not fall", alt0, alt1);
}

TEST(ladder_rotated_craft_climbs_along_axis) {
    static World w;
    LadRig g;
    Craft *r, *a;
    Vec2d p0, p1, axis, d;
    double len, along;
    int i;
    if (!rig(&w, &g, P_LADDER_L, 1, 1.2)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    put_on_ladder(&w, &g, -1.5, 0.1);
    a->evaClimb = 1.0f;
    world_step(&w, TF_DT);
    CHECK(a->evaHost != 0);
    p0 = v2d_sub(tf_rel_pos(&w, g.astro), tf_rel_pos(&w, g.rocket));
    for (i = 0; i < 120; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    p1 = v2d_sub(tf_rel_pos(&w, g.astro), tf_rel_pos(&w, g.rocket));
    d = v2d_sub(p1, p0);
    axis = v2d(-sin(r->rot), cos(r->rot));
    len = v2d_len(d);
    along = v2d_dot(d, axis);
    CHECK_MSG(len > 0.8, "moved only %.3f m", len);
    CHECK_MSG(along > 0.98 * len, "not along the ladder axis: along %.3f of %.3f", along, len);
    CHECK_MSG(fabs(sin(r->rot)) > 0.5, "craft not actually rotated (rot %.3f)", r->rot);
}

TEST(ladder_not_touching_does_not_climb) {
    static World w;
    LadRig g;
    Craft *a;
    int i;
    if (!rig(&w, &g, P_LADDER, 1, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    a = &w.crafts[g.astro];
    put_on_ladder(&w, &g, 0.0, 3.0);   // 3 m out from the ladder
    a->evaClimb = 1.0f;
    for (i = 0; i < 120; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
        CHECK(a->evaHost == 0);
    }
}

// Landed: climbing down off the bottom end steps off onto the ground (lets go, stands up).
TEST(ladder_bottom_steps_off_when_landed) {
    static World w;
    LadRig g;
    Craft *r, *a;
    const Part *p;
    double h;
    int i, grabbed = 0, grounded = 0;
    s_off = -1.0f;
    if (!rig(&w, &g, P_LADDER, 0, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    p = &r->parts[g.lad];
    h = (double)g_parts[P_LADDER].h;
    CHECK(r->grounded);
    put_on_ladder(&w, &g, -h * 0.5 + 0.3, 0.1);
    a->evaClimb = -1.0f;
    for (i = 0; i < 60 * 4; i++) {
        world_step(&w, TF_DT);
        w.nevents = 0;
        if (a->evaHost) grabbed = 1;
        if (!a->evaHost && a->grounded) grounded = 1;
        (void)p;
    }
    CHECK_MSG(a->alive, "astronaut died");
    CHECK(grabbed);
    CHECK_MSG(a->evaHost == 0, "still on the ladder at the bottom");
    CHECK_MSG(grounded, "did not end up standing on the ground");
}

// Losing a part that comes before the ladder in the part list renumbers the ladder: the
// astronaut keeps holding the same ladder at the same height.
TEST(ladder_hold_survives_another_part_breaking) {
    static World w;
    LadRig g;
    Craft *r, *a;
    Vec2d l0, l1;
    int eng;
    if (!rig(&w, &g, P_LADDER, 1, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    put_on_ladder(&w, &g, 0.0, 0.1);
    a->evaClimb = 1.0f;
    world_step(&w, TF_DT);
    CHECK(a->evaHost != 0);
    a->evaClimb = 0.0f;
    world_step(&w, TF_DT);
    l0 = local_of(r, a->pos);
    eng = tf_find(r, P_ENG_LUMEN);
    CHECK(eng >= 0 && eng < g.lad);
    r->parts[eng].state |= PS_DESTROYED;
    r->needSplit = 1;
    for (int i = 0; i < 5; i++) world_step(&w, TF_DT);
    l1 = local_of(r, a->pos);
    CHECK(tf_find(r, P_LADDER) == g.lad - 1);
    CHECK_MSG(a->evaHost != 0, "let go");
    CHECK(a->evaPart == g.lad - 1);
    CHECK_MSG(v2d_len(v2d_sub(l1, l0)) < 0.05, "moved %.3f m on the ship", v2d_len(v2d_sub(l1, l0)));
}

// Two ladders: the renumbered slot of the held one is the other ladder. No jump across.
TEST(ladder_hold_does_not_jump_to_another_ladder) {
    static World w;
    LadRig g;
    Craft *r, *a;
    Vec2d l0, l1;
    int eng, far;
    if (!rig(&w, &g, P_LADDER, 1, 0.0)) { CHECK_MSG(0, "rig failed"); return; }
    r = &w.crafts[g.rocket];
    a = &w.crafts[g.astro];
    far = r->nparts++;                       // a second ladder on the other side, next in the list
    r->parts[far] = r->parts[g.lad];
    r->parts[far].x = -r->parts[g.lad].x;
    r->parts[far].attach = ATT_SIDE_L;
    r->parts[far].flip ^= 1;
    craft_recompute(r);
    put_on_ladder(&w, &g, 0.0, 0.1);
    a->evaClimb = 1.0f;
    world_step(&w, TF_DT);
    CHECK(a->evaHost != 0 && a->evaPart == g.lad && far == g.lad + 1);
    a->evaClimb = 0.0f;
    world_step(&w, TF_DT);
    l0 = local_of(r, a->pos);
    eng = tf_find(r, P_ENG_LUMEN);
    r->parts[eng].state |= PS_DESTROYED;
    r->needSplit = 1;
    for (int i = 0; i < 5; i++) world_step(&w, TF_DT);
    l1 = local_of(r, a->pos);
    CHECK(a->evaHost != 0 && a->evaPart == g.lad - 1);
    CHECK_MSG(v2d_len(v2d_sub(l1, l0)) < 0.05, "moved %.3f m on the ship", v2d_len(v2d_sub(l1, l0)));
}
