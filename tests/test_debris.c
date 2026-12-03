// test_debris.c - broken solar arrays and antennas become free pieces (debris.c): a craft ramming
// an open array shatters it into panel pieces (no fireball) and the parent stays whole and
// re-weighed; pieces carry the craft velocity plus scatter, fall, land, rest, are cleaned up,
// are capped, do not use craft slots, are cleared by rails warp; antennas snap into the pieces as
// drawn; a folded wing is not a shatter.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/collide_craft.h"
#include "sim/debris.h"
#include "sim/terrain.h"
#include "sim/simint.h"

#define DT (1.0 / 60.0)

static void mk(Craft *c, int root) {
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->kind = CRAFT_ROCKET;
    c->soi = BODY_EARTH;
    c->nparts = 1;
    c->parts[0].def = (uint8_t)root;
    c->parts[0].parent = -1;
    c->parts[0].stage = -1;
    c->parts[0].temp = 290.0f;
    c->parts[0].fuel = part_start_fill(root);
}

static int add(Craft *c, int def, float x, float y, int flip) {
    Part *p = &c->parts[c->nparts];
    memset(p, 0, sizeof *p);
    p->def = (uint8_t)def;
    p->parent = 0;
    p->attach = (uint8_t)(x > 0.01f ? ATT_SIDE_R : x < -0.01f ? ATT_SIDE_L : ATT_TOP);
    p->flip = (uint8_t)flip;
    p->x = x;
    p->y = y;
    p->stage = -1;
    p->temp = 290.0f;
    p->fuel = part_start_fill(def);
    return c->nparts++;
}

static void open_part(Craft *c, int i) {
    c->parts[i].state |= PS_DEPLOYED;
    c->parts[i].anim = 1.0f;
}

static int place(World *w, const Craft *src, double x, double y, double vx, double vy) {
    static const double ANG = 0.3;
    Craft c = *src;
    const Body *e = &g_bodies[BODY_EARTH];
    double R = e->radius + 4e5, vc = sqrt(e->gm / R);
    Vec2d er = v2d(cos(ANG), sin(ANG)), et = v2d(-sin(ANG), cos(ANG)), base;
    int ci;
    craft_recompute(&c);
    ci = world_add_craft(w, &c);
    base = v2d_add(body_pos(BODY_EARTH, w->time), v2d_scale(er, R));
    w->crafts[ci].pos = v2d_add(base, v2d(x, y));
    w->crafts[ci].vel = v2d_add(body_vel(BODY_EARTH, w->time), v2d_add(v2d_scale(et, vc), v2d(vx, vy)));
    w->crafts[ci].rot = 0.0;
    w->crafts[ci].angv = 0.0;
    w->crafts[ci].soi = BODY_EARTH;
    if (w->active < 0 || w->active == ci) w->active = ci;
    return ci;
}

static int alive_parts(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += part_alive(&c->parts[i]);
    return n;
}

static void spawn_panel(World *w, double y) {
    debris_spawn(w, BODY_EARTH, v2d(7e6, y), v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 1.0f, 0.0f, 0.0f);
}

static void near_craft(World *w, int ci) {   // a piece 100 m from craft ci
    debris_spawn(w, BODY_EARTH, v2d_add(v2d_sub(w->crafts[ci].pos, body_pos(BODY_EARTH, w->time)), v2d(0.0, 100.0)),
                 v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 1.0f, 0.0f, 0.0f);
}

// Probe with an open (or folded) wing on its right; a tank rams the wing tip at `rel` m/s.
// Returns A slot; B slot in *ib.
static int ram_wing(World *w, int wingDef, int open, double rel, int *ib) {
    Craft a, b;
    int ia, wing;
    double tip;
    world_init(w);
    mk(&a, P_PROBE);
    wing = add(&a, wingDef, 0.8f, 0.0f, 0);
    if (open) open_part(&a, wing);
    craft_recompute(&a);
    mk(&b, P_TANK_1x1);
    ia = place(w, &a, 0.0, 0.0, 0.0, 0.0);
    tip = (double)a.parts[wing].x + (double)g_parts[wingDef].w * 0.5 + (open ? (double)g_parts[wingDef].deployLen : 0.0) -
          (double)w->crafts[ia].com.x;
    *ib = place(w, &b, tip + 0.6 + 0.3, 0.0, -rel, 0.0);
    w->crafts[*ib].pos = v2d_add(w->crafts[ia].pos, v2d(tip + 0.6 - 0.02, 0.0));   // 0.02 m into the tip
    w->crafts[*ib].vel.x = w->crafts[ia].vel.x - rel;
    w->crafts[*ib].vel.y = w->crafts[ia].vel.y;
    return ia;
}

TEST(sh_ram_shatters_open_array_into_panel_pieces) {
    static World w;
    int ia, ib, n, ncraft, i, nPanel = 0;
    double mBefore, tol = (double)g_parts[P_SOLAR_ARRAY].crashTol;
    ia = ram_wing(&w, P_SOLAR_ARRAY, 1, tol + 1.0, &ib);
    mBefore = (double)w.crafts[ia].mass;
    ncraft = tf_count(&w, -1);
    collide_craft_step(&w, DT);
    n = (int)(g_parts[P_SOLAR_ARRAY].deployLen + 0.5f);
    CHECK(w.crafts[ia].alive && alive_parts(&w.crafts[ia]) == 1);
    CHECK(w.crafts[ia].parts[0].def == P_PROBE);                  // the parent is intact
    CHECK((double)w.crafts[ia].mass < mBefore);                    // and lighter by the array
    CHECK_NEAR((double)w.crafts[ia].mass, (double)g_parts[P_PROBE].dryMass, 0.01);
    CHECK(debris_count(&w) == n);
    for (i = 0; i < SHARD_MAX; i++) nPanel += w.shards[i].alive && w.shards[i].type == SH_PANEL;
    CHECK(nPanel == n);
    CHECK(tf_events(&w, EV_SHATTER, 0) == 1);
    CHECK(tf_events(&w, EV_EXPLODE, 0) == 0);                      // no fireball
    CHECK(tf_count(&w, -1) == ncraft);                             // pieces use no craft slot
}

TEST(sh_pieces_carry_craft_velocity_plus_scatter) {
    static World w;
    int ia, ib, i, n = 0;
    double tol = (double)g_parts[P_SOLAR_ARRAY].crashTol, lo = 1e9, hi = 0.0;
    Vec2d cv;
    ia = ram_wing(&w, P_SOLAR_ARRAY, 1, tol + 1.0, &ib);
    collide_craft_step(&w, DT);
    cv = v2d_sub(w.crafts[ia].vel, body_vel(BODY_EARTH, w.time));
    for (i = 0; i < SHARD_MAX; i++) {
        const Shard *s = &w.shards[i];
        double d;
        if (!s->alive) continue;
        d = v2d_len(v2d_sub(s->vel, cv));
        if (d < lo) lo = d;
        if (d > hi) hi = d;
        n++;
        CHECK(fabsf(s->angv) >= 0.5f && fabsf(s->angv) <= 2.6f);   // each tumbles
    }
    CHECK(n > 1);
    CHECK_MSG(lo > 0.05 && hi < 12.0, "scatter %.2f..%.2f m/s", lo, hi);   // moving off, not at rest or at warp
    CHECK_MSG(hi - lo > 0.05, "all pieces left identically (%.3f)", hi - lo);
}

TEST(sh_pieces_fall_land_rest_and_are_cleaned_up) {
    static World w;
    double slope, hgt, R0;
    Vec2d pos0, pos1;
    int k, s, rested = 0;
    const Body *e = &g_bodies[BODY_EARTH];
    world_init(&w);
    hgt = terrain_height_slope(BODY_EARTH, 0.0, &slope);
    if (terrain_surface(BODY_EARTH, 0.0) > hgt) hgt = terrain_surface(BODY_EARTH, 0.0);   // sea if higher
    R0 = e->radius + hgt + 12.0;
    s = debris_spawn(&w, BODY_EARTH, v2d(R0, 0.0), v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 0.8f, 0.0f, 1.0f);
    for (k = 0; k < 60; k++) debris_step(&w, DT);                  // 1 s: it has fallen
    CHECK_MSG(v2d_len(w.shards[s].rel) < R0 - 1.0, "fell %.2f m", R0 - v2d_len(w.shards[s].rel));
    CHECK(!w.shards[s].rest);
    for (k = 0; k < 60 * 20 && !rested; k++) { debris_step(&w, DT); rested = w.shards[s].rest; }
    CHECK(rested);
    CHECK(v2d_len(w.shards[s].rel) > e->radius + hgt - 1.0);       // lying on the ground, not through it
    CHECK(w.shards[s].vel.x == 0.0 && w.shards[s].vel.y == 0.0);
    pos0 = debris_world_pos(&w.shards[s], 0.0);                    // anchored to the planet, which moves
    pos1 = debris_world_pos(&w.shards[s], 1000.0);
    CHECK(v2d_len(v2d_sub(pos1, pos0)) > 1000.0);
    for (k = 0; k < 60 * 60; k++) debris_step(&w, DT);             // about 80 s since the spawn
    CHECK(w.shards[s].alive);                                      // still there before the end
    for (k = 0; k < 60 * 30; k++) debris_step(&w, DT);             // past SHARD_LIFE
    CHECK(!w.shards[s].alive && debris_count(&w) == 0);
}

TEST(sh_pool_is_capped_and_replaces_oldest) {
    static World w;
    int k, firstSlot;
    world_init(&w);
    firstSlot = debris_spawn(&w, BODY_EARTH, v2d(7e6, 0.0), v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 1.0f, 0.0f, 0.0f);
    for (k = 1; k < SHARD_MAX * 2; k++) {
        spawn_panel(&w, (double)k);
        debris_step(&w, DT);
    }
    CHECK(debris_count(&w) == SHARD_MAX);
    CHECK(w.shards[firstSlot].rel.y > 1.0);                        // the oldest slot was reused
    for (k = 0; k < SHARD_MAX; k++) w.shards[k].life = 50.0f + (float)k;   // now slot 5 is clearly the oldest
    w.shards[5].life = 1.0f;
    spawn_panel(&w, 9999.0);
    CHECK(w.shards[5].rel.y > 9000.0);                             // the oldest one was replaced ...
    CHECK(w.shards[0].rel.y < 9000.0 && w.shards[SHARD_MAX - 1].rel.y < 9000.0);   // ... and no other
}

TEST(sh_world_step_moves_pieces) {
    static World w;
    Craft a;
    int ia, s;
    float life0;
    world_init(&w);
    mk(&a, P_PROBE);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    s = debris_spawn(&w, BODY_EARTH, v2d_add(v2d_sub(w.crafts[ia].pos, body_pos(BODY_EARTH, w.time)), v2d(0.0, 100.0)),
                     v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 1.0f, 0.0f, 0.0f);
    life0 = w.shards[s].life;
    world_step(&w, DT);
    world_step(&w, DT);
    CHECK(w.shards[s].life < life0);                               // the world's own step runs debris_step
}

TEST(sh_rails_warp_clears_pieces) {
    static World w;
    Craft a;
    int ia;
    world_init(&w);
    mk(&a, P_PROBE);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    near_craft(&w, ia);
    CHECK(debris_count(&w) == 1);
    world_step(&w, DT);
    CHECK(debris_count(&w) == 1);                                  // a physics step keeps them
    w.warpIndex = WORLD_PHYS_WARP_MAX + 1;
    world_step(&w, DT);
    CHECK_MSG(w.warpIndex > WORLD_PHYS_WARP_MAX, "warp was refused");
    CHECK(debris_count(&w) == 0);
}

TEST(sh_far_pieces_are_dropped) {
    static World w;
    Craft a;
    int ia;
    world_init(&w);
    mk(&a, P_PROBE);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    debris_spawn(&w, BODY_EARTH, v2d_add(v2d_sub(w.crafts[ia].pos, body_pos(BODY_EARTH, w.time)), v2d(0.0, 50000.0)),
                 v2d(0.0, 0.0), SH_PANEL, P_SOLAR_ARRAY, 0, 0, 1.0f, 1.0f, 0.0f, 0.0f);
    debris_step(&w, DT);
    CHECK(debris_count(&w) == 0);
}

TEST(sh_antenna_pieces_follow_the_art) {
    static World w;
    int defs[3] = { P_ANT_WHIP, P_ANT_DISH, P_ANT_TOWER }, want[3] = { 2, 3, 3 }, k;
    for (k = 0; k < 3; k++) {
        Craft a;
        int ia, i, an;
        world_init(&w);
        mk(&a, P_PROBE);
        an = add(&a, defs[k], 0.0f, 0.9f, 0);
        craft_recompute(&a);
        ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
        // folded: one piece, the whole antenna
        w.crafts[ia].parts[an].state |= PS_DESTROYED;
        CHECK(debris_part_shatters(&w.crafts[ia].parts[an]));
        CHECK(debris_shatter(&w, ia) == 1);
        for (i = 0; i < SHARD_MAX; i++) CHECK(!w.shards[i].alive || w.shards[i].type == SH_BODY);
        debris_clear(&w);
        // extended: mast / dish / arm / stump
        w.crafts[ia].parts[an].anim = 1.0f;
        w.crafts[ia].parts[an].state |= PS_DEPLOYED;
        CHECK_MSG(debris_shatter(&w, ia) == want[k], "%s: %d pieces", g_parts[defs[k]].name, debris_count(&w));
        CHECK(debris_count(&w) == want[k]);
    }
}

TEST(sh_antenna_hit_in_a_ram_snaps_off_and_probe_stays) {
    static World w;
    Craft a, b;
    int ia, ib, an;
    double top, v = (double)(g_parts[P_ANT_WHIP].crashTol + 6.0f);
    world_init(&w);
    mk(&a, P_PROBE);
    an = add(&a, P_ANT_WHIP, 0.0f, 0.9f, 0);
    open_part(&a, an);
    craft_recompute(&a);
    mk(&b, P_TANK_1x1);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    // B comes down on the whip mast from above, faster than the whip tolerates
    top = (double)a.parts[an].y + (double)g_parts[P_ANT_WHIP].deployLen - (double)w.crafts[ia].com.y;
    ib = place(&w, &b, 0.0, top + 0.6 + 0.3, 0.0, -v);
    w.crafts[ib].pos = v2d_add(w.crafts[ia].pos, v2d(0.0, top + 0.6 - 0.02));
    w.crafts[ib].vel = v2d_sub(w.crafts[ia].vel, v2d(0.0, v));
    collide_craft_step(&w, DT);
    CHECK(w.crafts[ia].alive && alive_parts(&w.crafts[ia]) == 1 && w.crafts[ia].parts[0].def == P_PROBE);
    CHECK(debris_count(&w) == 2);
    CHECK(tf_events(&w, EV_SHATTER, 1) == 1);
}

TEST(sh_folded_wing_is_not_a_shatter) {
    static World w;
    int ia, ib;
    double tol = (double)g_parts[P_SOLAR_WING].crashTol;
    ia = ram_wing(&w, P_SOLAR_WING, 0, tol + 3.0, &ib);
    CHECK(!debris_part_shatters(&w.crafts[ia].parts[1]));
    collide_craft_step(&w, DT);
    CHECK(alive_parts(&w.crafts[ia]) == 1);                        // it did break ...
    CHECK(debris_count(&w) == 0);                                  // ... but into the normal explosion
    CHECK(tf_events(&w, EV_EXPLODE, 0) >= 1);
    CHECK(tf_events(&w, EV_SHATTER, 0) == 0);
}

TEST(sh_air_load_break_of_open_wing_shatters) {
    static World w;
    Craft c;
    int ci;
    double alt = 2000.0, rho, v;
    world_init(&w);
    mk(&c, P_PROBE);
    add(&c, P_SOLAR_WING, 0.6f, 0.0f, 0);
    open_part(&c, 1);
    craft_recompute(&c);
    ci = world_add_craft(&w, &c);
    w.active = ci;
    craft_recompute(&w.crafts[ci]);
    rho = g_bodies[BODY_EARTH].rho0 * exp(-alt / g_bodies[BODY_EARTH].scaleH);
    v = sqrt(2.0 * 3500.0 / rho);
    tf_place(&w, ci, BODY_EARTH, 0.3, alt, 1, 0.0, v);
    w.crafts[ci].rot += SKY_PI / 2.0;
    world_step(&w, TF_DT);
    CHECK(debris_count(&w) == (int)(g_parts[P_SOLAR_WING].deployLen + 0.5f));
    CHECK(tf_events(&w, EV_SHATTER, 1) == 1);
    CHECK(w.crafts[w.active].nparts == 1);
}

// A piece must start where the part was. At orbital speed one extra (or missing) step is 100+ m.
static double farthest_piece(const World *w, int ci) {
    double far = 0.0;
    for (int i = 0; i < SHARD_MAX; i++) {
        double d;
        if (!w->shards[i].alive) continue;
        d = v2d_len(v2d_sub(debris_world_pos(&w->shards[i], w->time), w->crafts[ci].pos));
        if (d > far) far = d;
    }
    return far;
}

TEST(sh_pieces_start_at_the_part_after_a_ram_in_a_world_step) {
    static World w;
    int ib, ia = ram_wing(&w, P_SOLAR_ARRAY, 1, (double)g_parts[P_SOLAR_ARRAY].crashTol + 3.0, &ib);
    for (int k = 0; k < 4 && debris_count(&w) == 0; k++) world_step(&w, DT);
    CHECK(debris_count(&w) > 0);
    CHECK_MSG(farthest_piece(&w, ia) < 12.0, "farthest piece %.1f m", farthest_piece(&w, ia));
}

TEST(sh_pieces_start_at_the_part_after_a_physics_break) {
    static World w;
    Craft a;
    int ia, wing;
    world_init(&w);
    mk(&a, P_PROBE);
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    open_part(&a, wing);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    world_step(&w, DT);
    w.crafts[ia].parts[wing].state |= PS_DESTROYED;   // what heat, air load and the ground do inside physics_step
    w.crafts[ia].needSplit = 1;
    world_step(&w, DT);
    CHECK(debris_count(&w) > 0);
    CHECK_MSG(farthest_piece(&w, ia) < 12.0, "farthest piece %.1f m", farthest_piece(&w, ia));
}

// Engines and the refinery change the mass every step: they must not tidy a broken part away
// before world_split has seen it.
static void sh_broken_while_running(int resource) {
    static World w;
    Craft a;
    int ia, wing, tank, eng;
    world_init(&w);
    mk(&a, P_PROBE);
    tank = add(&a, P_TANK_1x2, 0.0f, -1.2f, 0);
    eng = add(&a, resource ? P_FUELCELL : P_ENG_WREN, 0.0f, -2.8f, tank);
    a.parts[tank].attach = a.parts[eng].attach = ATT_BOTTOM;
    a.parts[eng].state |= resource ? PS_DEPLOYED : PS_ACTIVE;
    if (resource) a.parts[0].fuel = 0.0f;   // flat battery: the fuel cell works
    wing = add(&a, P_SOLAR_ARRAY, 0.8f, 0.0f, 0);
    open_part(&a, wing);
    ia = place(&w, &a, 0.0, 0.0, 0.0, 0.0);
    w.active = ia;
    w.crafts[ia].throttle = resource ? 0.0f : 1.0f;
    world_step(&w, DT);
    CHECK(resource ? w.crafts[ia].parts[tank].fuel < part_cap(&w.crafts[ia].parts[tank]) || w.crafts[ia].cellDebt > 0.0
                   : w.crafts[ia].thrustNow > 0.0f);
    w.crafts[ia].parts[wing].state |= PS_DESTROYED;   // what heat and the ground do inside physics_step
    w.crafts[ia].needSplit = 1;
    if (resource) w.crafts[ia].parts[0].fuel = 0.0f;
    world_step(&w, DT);
    CHECK(debris_count(&w) > 0);
    CHECK(w.crafts[ia].nparts == 3);
}

TEST(sh_pieces_appear_with_the_engine_running) { sh_broken_while_running(0); }
TEST(sh_pieces_appear_with_a_fuel_cell_running) { sh_broken_while_running(1); }
