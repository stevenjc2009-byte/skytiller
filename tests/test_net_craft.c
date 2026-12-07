// test_net_craft.c - net_craft.h: a full craft and a pose as bytes. Round trips (1 / 30 / 120 parts,
// docked with crew, half fuel, deployed legs / chutes / panels, on rails, parked), the same flight
// from the copy, every truncation refused, field-by-field refusals, byte-flip fuzz.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_net_craft_util.h"
#include "net/net_craft.h"
#include "net/net_proto.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_ships.h"
#include "sim/resources.h"
#include "../source/game/demo.h"

// Fields the codec carries must match; returns the number that differ (first one printed).
static int diff_craft(const Craft *a, const Craft *b, double t) {
    int bad = 0;
    Vec2d ra = v2d_sub(a->pos, body_pos(a->soi, t)), rb = v2d_sub(b->pos, body_pos(b->soi, t));
#define D(cond, what) do { if (!(cond)) { if (!bad) printf("    differs: %s\n", what); bad++; } } while (0)
    D(b->alive == 1 && a->uid == b->uid && a->kind == b->kind && !strcmp(a->name, b->name), "id");
    D(a->nparts == b->nparts && a->soi == b->soi, "nparts/soi");
    for (int i = 0; i < a->nparts && i < b->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
        D(p->def == q->def && p->parent == q->parent && p->attach == q->attach && p->flip == q->flip, "part ids");
        D(p->x == q->x && p->y == q->y && p->stage == q->stage, "part pos/stage");
        D((p->state & ~PS_SHIELDED) == (q->state & ~PS_SHIELDED), "part state");
        D(p->inv == q->inv && p->dockWith == q->dockWith && p->seated == q->seated, "part dock");
        D(p->owner == q->owner && p->ship == q->ship, "part owner/ship");
        D(p->fuel == q->fuel && p->temp == q->temp && p->anim == q->anim && p->aux == q->aux, "part values");
        D(p->heatFlux == q->heatFlux && p->attOff == q->attOff, "part flux/off");
        D(p->sizeW == q->sizeW && p->sizeH == q->sizeH && p->emptyFrac == q->emptyFrac, "part size");
    }
    D(fabs(ra.x - rb.x) < 1e-3 && fabs(ra.y - rb.y) < 1e-3, "position");
    D(fabs(a->vel.x - b->vel.x) < 1e-6 && fabs(a->vel.y - b->vel.y) < 1e-6, "velocity");
    D(a->rot == b->rot && a->angv == b->angv && a->throttle == b->throttle, "rot/throttle");
    D(a->onRails == b->onRails && a->parked == b->parked && a->grounded == b->grounded, "flags");
    D(a->sas == b->sas && a->sasMode == b->sasMode && a->rcsOn == b->rcsOn, "sas/rcs");
    D(a->nextStage == b->nextStage && a->crew == b->crew && a->destroyedFlag == b->destroyedFlag, "stage/crew");
    D(a->restFrames == b->restFrames && a->resWhy == b->resWhy && a->maxG == b->maxG, "rest/why/g");
    D(a->evaFuel == b->evaFuel && a->ecIn == b->ecIn && a->ecOut == b->ecOut, "eva/ec");
    D(a->thrustNow == b->thrustNow && a->altitude == b->altitude, "thrust/alt");
    D(a->been == b->been && same_rec(&a->rec, &b->rec), "been/records");
    for (int i = 0; i < CRAFT_SHIPS; i++)
        D(!strcmp(a->ships[i].name, b->ships[i].name) && a->ships[i].been == b->ships[i].been && same_rec(&a->ships[i].rec, &b->ships[i].rec), "docked ships");
    D(fabsf(a->mass - b->mass) <= 1e-3f * a->mass && fabsf(a->inertia - b->inertia) <= 1e-3f * a->inertia, "mass");
    D(fabsf(a->com.x - b->com.x) < 1e-3f && fabsf(a->com.y - b->com.y) < 1e-3f, "com");
    D(fabsf(a->halfExtent - b->halfExtent) < 1e-3f, "halfExtent");
    if (a->parked) D(fabs(b->parkRel.x - ra.x) < 1e-3 && fabs(b->parkRel.y - ra.y) < 1e-3, "parkRel");
    if (a->onRails) D(fabs(a->orbit.a - b->orbit.a) <= 1e-6 * fabs(a->orbit.a) && fabs(a->orbit.e - b->orbit.e) < 1e-9,
                      "orbit");
#undef D
    return bad;
}

// Make the craft look used: half fuel, legs / chutes / panels / lamps out, crew, hot, a trim.
static void use_it(Craft *c) {
    for (int i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (k == PK_TANK) p->fuel *= 0.5f;
        if (k == PK_LEGS) { p->state |= PS_ACTIVE; p->anim = 1.0f; p->aux = 0.1f; }
        if (k == PK_CHUTE) { p->state |= PS_ACTIVE | PS_CHUTE_FULL; p->anim = 0.5f; }
        if (k == PK_SOLAR || k == PK_LIGHT) { p->state |= PS_DEPLOYED; p->anim = 1.0f; }
        p->temp += (float)(i % 7) * 11.0f;
    }
    c->crew = craft_seats(c) > 2 ? 2 : craft_seats(c);
    crew_sync(c);
    c->throttle = 0.6f; c->nextStage = 1; c->maxG = 3.5f; c->ecIn = 2.0f; c->ecOut = 1.5f;
    c->sasMode = SAS_PROGRADE; c->rcsOn = 1; c->resWhy = 0x21;
    strcpy(c->name, "AB");
}

static void orbit_state(World *w, int ci) {
    const Body *e = &g_bodies[BODY_EARTH];
    tf_place(w, ci, BODY_EARTH, 1.0, 300000.0, 0, 0.0, sqrt(e->gm / (e->radius + 300000.0)));
    w->crafts[ci].grounded = 0;
}

static void roundtrip_one(const char *label, Craft *c, double t) {
    static uint8_t buf[MSG_CAP];
    static Craft got;
    size_t n = 0;
    double tg = -1.0;
    CHECK_MSG(bytes_of(c, t, buf, &n) == 0, "%s: write failed", label);
    printf("    %-34s %d parts -> %zu bytes (NET_MSG_MAX %d)\n", label, c->nparts, n, NET_MSG_MAX);
    CHECK(n > 0 && n <= NET_MSG_MAX);
    memset(&got, 0xA5, sizeof got);
    CHECK_MSG(read_back(buf, n, &got, &tg) == 0, "%s: read refused", label);
    CHECK(tg == t);
    CHECK_MSG(diff_craft(c, &got, t) == 0, "%s: fields differ", label);
}

TEST(net_craft_roundtrip_sizes) {
    static Craft bp, c, one;
    static World w;
    int ci;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    ci = tf_spawn(&w, &bp);
    one = w.crafts[ci];
    roundtrip_one("1 part on the pad", &one, 0.0);
    big(&bp, 30);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    roundtrip_one("30 parts on the pad", &c, 0.0);
    use_it(&c);
    craft_recompute(&c);
    roundtrip_one("30 parts, used", &c, 0.0);
    big(&bp, CRAFT_MAX_PARTS);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    use_it(&c);
    craft_recompute(&c);
    roundtrip_one("120 parts, used", &c, 0.0);
    orbit_state(&w, ci);
    w.crafts[ci] = c;
    tf_place(&w, ci, BODY_EARTH, 2.0, 300000.0, 0, 10.0, 7000.0);
    roundtrip_one("120 parts in flight", &w.crafts[ci], 0.0);
}

TEST(net_craft_docked_with_crew_roundtrips) {
    static World w;
    static Craft bpa, bpb, cb, got;
    static uint8_t buf[MSG_CAP];
    size_t n = 0;
    int ia, ib, pa, pb;
    blueprint_clear(&bpa);
    ia = blueprint_place_root(&bpa, P_POD3);
    blueprint_attach(&bpa, P_DOCK_2, ia, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bpa);
    bpb = bpa;
    bpb.parts[0].def = P_POD1;
    ia = tf_spawn(&w, &bpa);
    orbit_state(&w, ia);
    blueprint_spawn(&bpb, &cb, 0.0, 5, 0);
    ib = world_add_craft(&w, &cb);
    w.crafts[ib] = w.crafts[ia];
    w.crafts[ib].uid = 5;
    memcpy(w.crafts[ib].parts, cb.parts, sizeof cb.parts);
    w.crafts[ib].nparts = cb.nparts;
    w.crafts[ib].crew = 0;
    craft_recompute(&w.crafts[ib]);
    pa = tf_find(&w.crafts[ia], P_DOCK_2);
    pb = tf_find(&w.crafts[ib], P_DOCK_2);
    w.crafts[ia].crew = 2;
    CHECK(dock_merge(&w, ia, pa, ib, pb));
    CHECK(world_crew_transfer(&w, ia, -1) >= 0);
    strcpy(w.crafts[ia].name, "AB");
    w.crafts[ia].been = 1u << BODY_MARS | 1u << (BODY_COUNT - 1);
    w.crafts[ia].rec = rec_like(1, -1);
    w.crafts[ia].ships[0].rec = rec_like(4, BODY_COUNT - 1);
    w.crafts[ia].ships[0].been = 5;
    strcpy(w.crafts[ia].ships[0].name, "FIFTEEN LETTERS");
    for (int i = 0; i < w.crafts[ia].nparts; i++) w.crafts[ia].parts[i].owner = (uint8_t)(1 + i % 4);   // all the players
    CHECK(dock_ships_used(&w.crafts[ia]) == 1);
    CHECK(dock_pairs(&w.crafts[ia]) == 1);
    roundtrip_one("docked pair with crew", &w.crafts[ia], 0.0);
    CHECK(bytes_of(&w.crafts[ia], 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == 0);
    CHECK(dock_pairs(&got) == 1 && crew_in_pod(&got, 0) == crew_in_pod(&w.crafts[ia], 0));
    // one end of the dock link cut: the pair does not match, refused
    got = w.crafts[ia];
    got.parts[pa].dockWith = 0;
    CHECK(bytes_of(&got, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == -1);
}

TEST(net_craft_rails_and_parked_roundtrip) {
    static World w;
    static Craft bp;
    int act, rail, park, i;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    act = tf_spawn(&w, &bp);
    orbit_state(&w, act);
    rail = world_add_craft(&w, &w.crafts[act]);
    w.crafts[rail].uid = 11;
    {
        static Craft pc;
        blueprint_spawn(&bp, &pc, 0.0, 12, 0);
        park = world_add_craft(&w, &pc);
    }
    w.crafts[rail].soi = BODY_EARTH;
    tf_place(&w, rail, BODY_EARTH, 3.0, 500000.0, 0, 0.0, 7000.0);
    for (i = 0; i < 90; i++) { world_step(&w, TF_DT); w.nevents = 0; }
    CHECK(w.crafts[rail].onRails && w.crafts[park].parked);
    strcpy(w.crafts[rail].name, "AB"); strcpy(w.crafts[park].name, "AB");
    roundtrip_one("on rails", &w.crafts[rail], w.time);
    roundtrip_one("parked on the pad", &w.crafts[park], w.time);
}

// Two Worlds, the original and the copy, flown 60 s: they must stay together.
static void fly_both(const char *label, World *a, int ia, double tol) {
    static World b;
    static uint8_t buf[MSG_CAP];
    static Craft got;
    size_t n = 0;
    double t, dp = 0.0, dv = 0.0, df = 0.0;
    int ib;
    CHECK(bytes_of(&a->crafts[ia], a->time, buf, &n) == 0 && read_back(buf, n, &got, &t) == 0);
    world_init(&b);
    b.time = t;
    ib = world_add_craft(&b, &got);
    b.active = ib;
    for (int i = 0; i < 3600; i++) {
        Vec2d pa, pb, va, vb;
        world_step(a, TF_DT); a->nevents = 0;
        world_step(&b, TF_DT); b.nevents = 0;
        pa = tf_rel_pos(a, ia); pb = tf_rel_pos(&b, ib);
        va = tf_rel_vel(a, ia); vb = tf_rel_vel(&b, ib);
        if (v2d_len(v2d_sub(pa, pb)) > dp) dp = v2d_len(v2d_sub(pa, pb));
        if (v2d_len(v2d_sub(va, vb)) > dv) dv = v2d_len(v2d_sub(va, vb));
    }
    df = fabs(a->crafts[ia].mass - b.crafts[ib].mass);
    printf("    %-30s max pos gap %.2e m, vel gap %.2e m/s, mass gap %.2e kg\n", label, dp, dv, df);
    CHECK(dp < tol && dv < tol && df < 0.5);
    CHECK(tf_count(a, -1) == tf_count(&b, -1));
}

TEST(net_craft_copy_flies_the_same_60s) {
    static World a;
    static Craft bp;
    int ci;
    tf_ref2(&bp);
    ci = tf_spawn(&a, &bp);
    world_stage(&a);
    a.crafts[ci].throttle = 1.0f;
    tf_run(&a, 8.0);                      // burning, off the pad, in the air
    fly_both("ascent under thrust", &a, ci, 0.05);
    ci = tf_spawn(&a, &bp);
    orbit_state(&a, ci);
    tf_run(&a, 2.0);
    fly_both("coasting in orbit (physics)", &a, ci, 0.05);
    ci = tf_spawn(&a, &bp);               // still on the pad, then lifts off after the copy
    fly_both("resting on the pad", &a, ci, 0.01);
}

TEST(net_craft_every_truncation_refused) {
    static Craft bp, c, sentinel, got;
    static World w;
    static uint8_t buf[MSG_CAP];
    size_t n = 0;
    int ci, ok = 0;
    big(&bp, 30);
    ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    strcpy(c.name, "AB");
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0);
    memset(&sentinel, 0x5C, sizeof sentinel);
    for (size_t k = 0; k < n; k++) {
        got = sentinel;
        if (read_back(buf, k, &got, NULL) != -1) ok++;
        if (memcmp(&got, &sentinel, sizeof got) != 0) ok++;
    }
    CHECK_MSG(ok == 0, "%d truncations accepted or touched out", ok);
    buf[n] = 0;
    got = sentinel;
    CHECK(read_back(buf, n + 1, &got, NULL) == -1 && !memcmp(&got, &sentinel, sizeof got));   // trailing byte
    CHECK(read_back(buf, n, &got, NULL) == 0);
}

// A resized tank travels with its size and what it holds; a size past the builder's limits is cut to them.
TEST(net_craft_resized_tank_keeps_its_size) {
    static Craft bp, c, got;
    static World w;
    static uint8_t buf[MSG_CAP];
    size_t n = 0;
    double t = 0.0;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int ci = tf_spawn(&w, &bp);
    c = w.crafts[ci];
    for (int i = 0; i < c.nparts; i++)
        if (c.parts[i].def == P_TANK_2x4) { c.parts[i].sizeW = 1.2f; c.parts[i].sizeH = 7.5f; c.parts[i].fuel = 5.0f; }
    CHECK(tank >= 0 && bytes_of(&c, 0.0, buf, &n) == 0);
    CHECK(read_back(buf, n, &got, &t) == 0);
    int seen = 0;
    for (int i = 0; i < got.nparts; i++)
        if (got.parts[i].def == P_TANK_2x4) {
            seen++;
            CHECK_NEAR(part_w(&got.parts[i]), 1.2, 1e-6);
            CHECK_NEAR(part_h(&got.parts[i]), 7.5, 1e-6);
            CHECK_NEAR(got.parts[i].fuel, 5.0, 1e-6);
        }
    CHECK(seen == 1);
    for (int i = 0; i < c.nparts; i++)   // a size no builder can make (set straight in the struct)
        if (c.parts[i].def == P_TANK_2x4) { c.parts[i].sizeW = 9.0f; c.parts[i].sizeH = 19.0f; }
    CHECK(bytes_of(&c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, &t) == 0);
    for (int i = 0; i < got.nparts; i++)
        if (got.parts[i].def == P_TANK_2x4) {
            CHECK_NEAR(part_w(&got.parts[i]), 3.0, 1e-6);
            CHECK_NEAR(part_h(&got.parts[i]), TANK_LEN_MAX, 1e-6);
        }
}
