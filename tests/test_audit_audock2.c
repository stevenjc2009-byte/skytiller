// test_audit_audock2.c - decisions and fixes of the audock2 pass over docking, sweeping, EVA and saves:
// (b) mixed-turn halves turned back on undock, (c) bad dock links repaired on load, (d) the docked event
// after compaction, (e) an undock the world has no room for is refused, (f) stage numbers near the cap,
// (g) fuel transfer slivers, (h)(i)(j) KEEP / crew / pending honoured by every sweep, (k) fairing halves lost
// to a full world are reported, (l) the resource carry is split, (m) a roof counts as ground, (n) EVA never
// evicts a ship, (o) a loaded astronaut is clamped and given a short grace, (p)(q) a ladder grip survives
// the host docking, merging or splitting.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "../source/game/worldsave_fmt.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_fuel.h"
#include "sim/staging.h"
#include "sim/simint.h"
#include "sim/debris_class.h"
#include "sim/world_int.h"
#include "sim/remote.h"
#include "sim/fairing.h"
#include "sim/eva.h"
#include "sim/res_int.h"
#include "sim/terrain.h"

#ifndef DOCK_NO_ROOM
#define DOCK_NO_ROOM (-2)
#endif

#define ALT 300000.0

static World s_w, s_w2;
static Craft s_fill;
static unsigned char s_buf[400000];

// ---- ships --------------------------------------------------------------------------------
// pod (port on its nose, part 1), tank under it (part 2), port under the tank (part 3). side 1: a second tank
// beside the tank (part 4); side 2: a ladder on the tank's right side (part 4).
static void ship_blueprint(Craft *bp, int pod, int tank, int side) {
    int r, t;
    blueprint_clear(bp);
    r = blueprint_place_root(bp, pod);
    blueprint_attach(bp, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, tank, r, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_DOCK_1, t, ATT_BOTTOM, 0.0f, 0);
    if (side == 1) blueprint_attach(bp, P_TANK_1x2, t, ATT_SIDE_R, 0.4f, 0);
    if (side == 2) blueprint_attach(bp, P_LADDER, t, ATT_SIDE_R, 0.0f, 0);
    blueprint_autostage(bp);
}

static double circ(void) { return sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + ALT)); }

static int add_bp(int first, const Craft *bp, int crew, double fuelFrac, const char *name) {
    static Craft c;
    int i, k;
    if (first) i = tf_spawn(&s_w, bp);
    else {
        blueprint_spawn(bp, &c, 0.0, 70 + (int)strlen(name), 0);
        i = world_add_craft(&s_w, &c);
    }
    tf_place(&s_w, i, BODY_EARTH, 0.4, ALT, 0, 0.0, circ());
    for (k = 0; k < s_w.crafts[i].nparts; k++)
        if (g_parts[s_w.crafts[i].parts[k].def].kind == PK_TANK) s_w.crafts[i].parts[k].fuel *= (float)fuelFrac;
    s_w.crafts[i].crew = crew;
    strncpy(s_w.crafts[i].name, name, sizeof s_w.crafts[i].name - 1);
    craft_recompute(&s_w.crafts[i]);
    return i;
}

static int add_ship(int first, int pod, int tank, int side, int crew, double fuelFrac, const char *name) {
    static Craft bp;
    ship_blueprint(&bp, pod, tank, side);
    return add_bp(first, &bp, crew, fuelFrac, name);
}

static int meet(World *w, int ia, int pa, int ib, int pb, double gap, double lat, double closing) {
    Craft *a = &w->crafts[ia], *b = &w->crafts[ib];
    Vec2f ta, tb, na, nb;
    Vec2d fa, axis, side, fb;
    if (!dock_face(a, pa, &ta, &na) || !dock_face(b, pb, &tb, &nb)) return 0;
    fa = craft_local_to_world(a, ta);
    axis = v2d_rot(v2d((double)na.x, (double)na.y), a->rot);
    side = v2d_perp(axis);
    fb = v2d_add(fa, v2d_add(v2d_scale(axis, gap), v2d_scale(side, lat)));
    b->rot = a->rot + ((na.y > 0.0f) == (nb.y > 0.0f) ? SKY_PI : 0.0);
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, closing));
    b->angv = a->angv;
    return 1;
}

static int join(int ia, int pa, int ib, int pb) {
    if (!meet(&s_w, ia, pa, ib, pb, 0.0, 0.0, 0.0)) return 0;
    return dock_merge(&s_w, ia, pa, ib, pb);
}

static int alive_count(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive;
    return n;
}

static int links_ok(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        int q = c->parts[i].dockWith - 1;
        if (q >= 0 && (q >= c->nparts || q == i || c->parts[q].dockWith != i + 1 || g_parts[c->parts[i].def].kind != PK_DOCK ||
                       g_parts[c->parts[q].def].kind != PK_DOCK)) return 0;
    }
    return 1;
}

// A copy of s_fill (a ship the test chose) into every free slot but the active one, as `kind` with `crew`.
static int fill_world(CraftKind kind, int crew) {
    int i, k, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &s_w.crafts[i];
        if (c->alive || i == s_w.active) continue;
        *c = s_fill;
        c->alive = 1;
        c->uid = s_w.nextUid++;
        c->remote = 0;
        c->needSplit = 0;
        c->onRails = 0;
        c->kind = kind;
        c->crew = crew;
        c->keepUid = 0;
        c->pos = v2d_add(s_fill.pos, v2d(100.0 * (double)(n + 1), 0.0));
        for (k = 0; k < c->nparts; k++) c->parts[k].seated = 0;
        if (crew > 0) c->parts[0].seated = (uint8_t)crew;
        n++;
    }
    return n;
}

// One copy of s_fill, dx metres from the original, in the first free slot.
static int put_one(CraftKind kind, int crew, double dx) {
    int i, k;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (!s_w.crafts[i].alive && i != s_w.active) break;
    if (i == WORLD_MAX_CRAFTS) return -1;
    s_w.crafts[i] = s_fill;
    s_w.crafts[i].alive = 1;
    s_w.crafts[i].uid = s_w.nextUid++;
    s_w.crafts[i].kind = kind;
    s_w.crafts[i].crew = crew;
    s_w.crafts[i].remote = 0;
    s_w.crafts[i].needSplit = 0;
    s_w.crafts[i].onRails = 0;
    s_w.crafts[i].keepUid = 0;
    s_w.crafts[i].pos = v2d_add(s_fill.pos, v2d(dx, 0.0));
    for (k = 0; k < s_w.crafts[i].nparts; k++) s_w.crafts[i].parts[k].seated = 0;
    if (crew > 0) s_w.crafts[i].parts[0].seated = (uint8_t)crew;
    return i;
}

static int events_of(int type) {
    int i, n = 0;
    for (i = 0; i < s_w.nevents; i++) n += (int)s_w.events[i].type == type;
    return n;
}

// ================================================================== (d) the docked event after compaction
TEST(audock2_docked_event_names_the_port_even_when_a_part_died) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), k, seen = 0;
    s_w.crafts[ia].parts[1].state |= PS_DESTROYED;   // A's nose port: compaction moves its tail port from 3 to 2
    s_w.nevents = 0;
    CHECK(join(ia, 3, ib, 1));
    for (k = 0; k < s_w.nevents; k++) {
        if (s_w.events[k].type != EV_DOCKED) continue;
        seen++;
        CHECK_MSG(s_w.events[k].part == P_DOCK_1, "event names part def %d, want the port %d", s_w.events[k].part, P_DOCK_1);
        CHECK_MSG(fabsf(s_w.events[k].size - g_parts[P_DOCK_1].w) < 1e-4f, "event width %g, want %g", (double)s_w.events[k].size,
                  (double)g_parts[P_DOCK_1].w);
    }
    CHECK(seen == 1);
}

// ================================================================== (b) mixed-turn halves
typedef struct { Vec2d pos; double ang; int def; } Pose;

static Pose pose_of(const Craft *c, int i) {
    Pose p;
    p.pos = craft_local_to_world(c, v2f(c->parts[i].x, c->parts[i].y));
    p.ang = wrap_angle(c->rot + (c->parts[i].inv ? SKY_PI : 0.0));
    p.def = c->parts[i].def;
    return p;
}

TEST(audock2_undock_turns_a_mixed_half_back_and_keeps_every_part_in_place) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB");
    int ic = add_ship(0, P_POD1, P_TANK_1x2, 0, 1, 0.5, "CCC");
    int id = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "DDDD"), k, other;
    Pose was[8];
    const Craft *o;
    CHECK(join(ia, 3, ib, 3));   // tail to tail: B is turned
    CHECK(s_w.crafts[ia].parts[4].inv == 1);
    CHECK(join(ia, 1, ic, 3));   // C on A's nose, not turned
    CHECK(join(ia, 5, id, 1));   // D on B's nose (B is turned), D not turned in A's frame
    CHECK(alive_count(&s_w) == 1 && links_ok(&s_w.crafts[ia]));
    CHECK(s_w.crafts[ia].nparts == 16);
    CHECK(s_w.crafts[ia].parts[4].inv == 1 && s_w.crafts[ia].parts[12].inv == 0);   // the halves really are mixed
    for (k = 0; k < 4; k++) { was[k] = pose_of(&s_w.crafts[ia], 4 + k); was[4 + k] = pose_of(&s_w.crafts[ia], 12 + k); }
    other = world_undock(&s_w, ia, 3);   // A | B (+ D)
    CHECK(other >= 0);
    if (other < 0) return;
    o = &s_w.crafts[other];
    CHECK(o->nparts == 8);
    CHECK_MSG(o->parts[0].inv == 0, "the half's own pod is still turned (inv %d): mixed halves are not turned back", o->parts[0].inv);
    for (k = 0; k < 8 && k < o->nparts; k++) {
        Pose p = pose_of(o, k);
        CHECK_MSG(p.def == was[k].def, "part %d def", k);
        CHECK_MSG(v2d_len(v2d_sub(p.pos, was[k].pos)) < 1e-3, "part %d moved %g m", k, v2d_len(v2d_sub(p.pos, was[k].pos)));
        CHECK_MSG(fabs(wrap_angle(p.ang - was[k].ang)) < 1e-5, "part %d turned by %g rad", k, wrap_angle(p.ang - was[k].ang));
    }
    CHECK(links_ok(o) && links_ok(&s_w.crafts[ia]));
    CHECK(dock_pairs(o) == 1);
}

// ================================================================== (c) a bad dock link on load
static int save_load(int mode) {
    static Craft bp, bpo;
    char nm[WSFMT_NAME_LEN];
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB");
    size_t n;
    CHECK(join(ia, 3, ib, 1));
    CHECK(dock_pairs(&s_w.crafts[ia]) == 1 && s_w.crafts[ia].parts[3].dockWith == 6 && s_w.crafts[ia].parts[5].dockWith == 4);
    if (mode == 1) s_w.crafts[ia].parts[5].dockWith = 0;                                              // only one end is set
    if (mode == 2) { s_w.crafts[ia].parts[0].dockWith = 3; s_w.crafts[ia].parts[2].dockWith = 1; }   // pod to tank, both ways
    if (mode == 3) s_w.crafts[ia].parts[1].dockWith = 2;                                              // a free port linked to itself
    ship_blueprint(&bp, P_POD1, P_TANK_1x2, 0);
    n = wsfmt_encoded_size(&s_w, &bp);
    CHECK(n > 0 && n <= sizeof s_buf);
    CHECK(wsfmt_encode(&s_w, &bp, "SHIP", s_buf, n) == n);
    memset(&s_w2, 0, sizeof s_w2);
    CHECK(wsfmt_decode(s_buf, n, &s_w2, &bpo, nm) == WSF_OK);
    return ia;
}

TEST(audock2_load_leaves_a_good_dock_link_alone) {
    int ia = save_load(0);
    CHECK(links_ok(&s_w2.crafts[ia]) && dock_pairs(&s_w2.crafts[ia]) == 1);
    CHECK(s_w2.crafts[ia].needSplit == 0);
}

TEST(audock2_load_repairs_a_one_sided_dock_link_and_the_craft_comes_apart) {
    int ia = save_load(1), i;
    CHECK(links_ok(&s_w2.crafts[ia]));
    CHECK(dock_pairs(&s_w2.crafts[ia]) == 0);
    CHECK(s_w2.crafts[ia].needSplit == 1);
    world_split(&s_w2, ia, NULL);   // what the first step does for a craft flagged needSplit
    CHECK_MSG(alive_count(&s_w2) == 2, "alive %d after the repaired craft was split", alive_count(&s_w2));
    CHECK(s_w2.crafts[ia].needSplit == 0 && s_w2.crafts[ia].nparts == 4);
    tf_run(&s_w2, 0.2);   // (the two halves sit port to port, so they may well dock again, with a proper two-sided link)
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w2.crafts[i].alive) CHECK(links_ok(&s_w2.crafts[i]));
}

TEST(audock2_load_repairs_a_dock_link_between_parts_that_are_not_ports) {
    int ia = save_load(2);
    CHECK(links_ok(&s_w2.crafts[ia]));
    CHECK(s_w2.crafts[ia].parts[0].dockWith == 0 && s_w2.crafts[ia].parts[2].dockWith == 0);
    CHECK(dock_pairs(&s_w2.crafts[ia]) == 1);   // the real pair is untouched
}

TEST(audock2_load_repairs_a_port_linked_to_itself) {
    int ia = save_load(3);
    CHECK(links_ok(&s_w2.crafts[ia]));
    CHECK(s_w2.crafts[ia].parts[1].dockWith == 0);
    CHECK(dock_pairs(&s_w2.crafts[ia]) == 1);
}

// ================================================================== (e) no room to undock
TEST(audock2_undock_with_a_full_world_of_crewed_ships_is_refused_whole) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 2, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), rc, np;
    s_fill = s_w.crafts[ia];
    CHECK(join(ia, 3, ib, 1));
    fill_world(CRAFT_ROCKET, 1);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    np = s_w.crafts[ia].nparts;
    s_w.nevents = 0;
    rc = world_undock(&s_w, ia, 3);
    CHECK_MSG(rc == DOCK_NO_ROOM, "undock gave %d, want %d", rc, DOCK_NO_ROOM);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    CHECK_MSG(s_w.crafts[ia].nparts == np && dock_pairs(&s_w.crafts[ia]) == 1, "the ship was changed by a refused undock");
    CHECK(links_ok(&s_w.crafts[ia]));
    CHECK(events_of(EV_WORLD_FULL) == 0 && events_of(EV_CRAFT_DROPPED) == 0);
    CHECK(s_w.crafts[ia].crew == 3);
}

TEST(audock2_undock_never_drops_an_unmanned_ship_for_room) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), rc, i, rockets = 0;
    s_fill = s_w.crafts[ia];
    CHECK(join(ia, 3, ib, 1));
    fill_world(CRAFT_ROCKET, 0);
    s_w.nevents = 0;
    rc = world_undock(&s_w, ia, 3);
    CHECK_MSG(rc == DOCK_NO_ROOM, "undock gave %d with only unmanned ships to drop", rc);
    CHECK(events_of(EV_CRAFT_DROPPED) == 0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) rockets += s_w.crafts[i].alive && s_w.crafts[i].kind == CRAFT_ROCKET;
    CHECK_MSG(rockets == WORLD_MAX_CRAFTS, "%d ships left of %d", rockets, WORLD_MAX_CRAFTS);
}

TEST(audock2_undock_takes_free_debris_or_a_free_slot_for_room) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), rc, deb, debUid;
    s_fill = s_w.crafts[ia];
    CHECK(join(ia, 3, ib, 1));
    fill_world(CRAFT_ROCKET, 1);
    deb = 5 == s_w.active ? 6 : 5;
    s_w.crafts[deb].kind = CRAFT_DEBRIS;
    s_w.crafts[deb].crew = 0;
    s_w.crafts[deb].parts[0].seated = 0;
    debUid = s_w.crafts[deb].uid;
    rc = world_undock(&s_w, ia, 3);
    CHECK_MSG(rc >= 0, "undock gave %d with one piece of debris to take", rc);
    CHECK_MSG(debUid != s_w.crafts[deb].uid, "the piece of debris (uid %d) was not the one that made room", debUid);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    // and with a free slot, and nothing else to drop
    ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB");
    s_fill = s_w.crafts[ia];
    CHECK(join(ia, 3, ib, 1));
    fill_world(CRAFT_ROCKET, 1);
    s_w.crafts[deb].alive = 0;
    rc = world_undock(&s_w, ia, 3);
    CHECK_MSG(rc >= 0 && alive_count(&s_w) == WORLD_MAX_CRAFTS, "undock gave %d with a free slot", rc);
}

// ================================================================== (f) stage numbers near the cap
TEST(audock2_join_keeps_waiting_stages_distinct_near_the_cap) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), k, n0;
    Craft *a = &s_w.crafts[ia], *b = &s_w.crafts[ib];
    int st[4];
    for (k = 0; k < a->nparts; k++) a->parts[k].stage = -1;
    a->parts[2].stage = 119;
    a->nextStage = 119;
    for (k = 0; k < b->nparts; k++) b->parts[k].stage = (int8_t)k;
    b->nextStage = 0;
    n0 = a->nparts;
    CHECK(join(ia, 3, ib, 1));
    a = &s_w.crafts[ia];
    CHECK(a->nparts == n0 + 4);
    for (k = 0; k < 4; k++) {
        st[k] = a->parts[n0 + k].stage;
        CHECK_MSG(st[k] >= 0 && st[k] <= 120, "stage %d of b's part %d out of range", st[k], k);
    }
    for (k = 1; k < 4; k++) CHECK_MSG(st[k] > st[k - 1], "b's stages %d and %d collide or turned around (%d, %d)", k - 1, k, st[k - 1], st[k]);
    CHECK_MSG(st[0] > a->parts[2].stage, "b's first stage %d comes before a's own %d", st[0], a->parts[2].stage);
    CHECK_MSG(a->nextStage <= a->parts[2].stage, "a's waiting stage %d is behind nextStage %d", a->parts[2].stage, a->nextStage);
}

// ================================================================== (g) fuel slivers
static void set_fuel(Craft *c, int side, double kg, int half) {   // half 1 = parts before `half`...
    int i, first = 1;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        int mine = (i < half) == (side == 1);
        if (!res_in_pool(p, PC_FUEL) || !mine) continue;
        p->fuel = first ? (float)kg : 0.0f;
        first = 0;
    }
}

static int docked_pair_for_fuel(void) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 0, 1, 1.0, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x4, 0, 1, 1.0, "BB");
    CHECK(join(ia, 3, ib, 1));
    return ia;
}

static double side_total(const Craft *c, int side) {
    double f, r;
    dock_fuel_side(c, side, &f, &r);
    return f;
}

TEST(audock2_fuel_slivers_below_half_a_kilo_still_move) {
    int ia = docked_pair_for_fuel(), i;
    Craft *c = &s_w.crafts[ia];
    const char *why = NULL;
    double a0, b0;
    set_fuel(c, 1, 0.3, 4);   // this ship holds 0.3 kg, the other has room
    set_fuel(c, 2, 0.0, 4);
    a0 = side_total(c, 1);
    b0 = side_total(c, 2);
    CHECK(fabs(a0 - 0.3) < 1e-3);
    CHECK(dock_fuel_tap(c, FMOVE_OUT, 0, &why) == FMOVE_OUT);
    CHECK_MSG(why == NULL, "refused: %s", why ? why : "");
    for (i = 0; i < 100 && c->fuelMove != FMOVE_OFF; i++) dock_fuel_step(c, 0.1, 0);
    CHECK(c->fuelMove == FMOVE_OFF);
    CHECK_MSG(side_total(c, 1) < 1e-3, "%g kg left on the giving side", side_total(c, 1));
    CHECK_MSG(fabs(side_total(c, 1) + side_total(c, 2) - a0 - b0) < 1e-3, "fuel made or lost: %g", side_total(c, 1) + side_total(c, 2) - a0 - b0);
}

TEST(audock2_fuel_fills_a_sliver_of_room_exactly_never_over) {
    int ia = docked_pair_for_fuel(), i, k;
    Craft *c = &s_w.crafts[ia];
    const char *why = NULL;
    double tot0, room;
    for (k = 4; k < c->nparts; k++)   // the other ship: every tank full but 0.3 kg in one
        if (res_in_pool(&c->parts[k], PC_FUEL)) c->parts[k].fuel = part_cap(&c->parts[k]);
    for (k = 4; k < c->nparts; k++)
        if (res_in_pool(&c->parts[k], PC_FUEL)) { c->parts[k].fuel = part_cap(&c->parts[k]) - 0.3f; break; }
    dock_fuel_side(c, 2, &tot0, &room);
    CHECK_MSG(room > 0.2 && room < 0.4, "room %g", room);
    tot0 = side_total(c, 1) + side_total(c, 2);
    CHECK(dock_fuel_tap(c, FMOVE_OUT, 0, &why) == FMOVE_OUT);
    CHECK_MSG(why == NULL, "refused: %s", why ? why : "");
    for (i = 0; i < 100 && c->fuelMove != FMOVE_OFF; i++) dock_fuel_step(c, 0.1, 0);
    CHECK(c->fuelMove == FMOVE_OFF);
    for (k = 0; k < c->nparts; k++)
        if (res_in_pool(&c->parts[k], PC_FUEL)) CHECK_MSG(c->parts[k].fuel <= part_cap(&c->parts[k]), "part %d over its capacity", k);
    dock_fuel_side(c, 2, &room, &tot0);
    CHECK_MSG(tot0 < 1e-2, "%g kg of room left on the taking side", tot0);
}

TEST(audock2_fuel_dust_below_ten_grams_is_still_refused) {
    int ia = docked_pair_for_fuel();
    Craft *c = &s_w.crafts[ia];
    const char *why = NULL;
    set_fuel(c, 1, 0.001, 4);
    set_fuel(c, 2, 0.0, 4);
    CHECK(dock_fuel_tap(c, FMOVE_OUT, 0, &why) == FMOVE_OFF);
    CHECK(why != NULL);
}

// ================================================================== (h)(i)(j) sweeps
// ids: free debris 40 km, kept debris, crewed debris, pending debris, kept unmanned ship
static int sweep_lineup(int *freeD, int *keptD, int *crewD, int *pendD, int *keptR) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    s_fill = s_w.crafts[ia];
    *freeD = put_one(CRAFT_DEBRIS, 0, 40000.0);
    *keptD = put_one(CRAFT_DEBRIS, 0, 41000.0);
    craft_set_kept(&s_w.crafts[*keptD], 1);
    *crewD = put_one(CRAFT_DEBRIS, 1, 42000.0);
    *pendD = put_one(CRAFT_DEBRIS, 0, 43000.0);
    s_w.crafts[*pendD].needSplit = 1;
    *keptR = put_one(CRAFT_ROCKET, 0, 44000.0);
    craft_set_kept(&s_w.crafts[*keptR], 1);
    return ia;
}

TEST(audock2_clear_debris_spares_kept_and_crewed_craft) {
    int f, k, c, p, r, ia = sweep_lineup(&f, &k, &c, &p, &r), n;
    n = world_clear_debris(&s_w);
    CHECK_MSG(n == 1 && !s_w.crafts[f].alive, "cleared %d", n);
    CHECK_MSG(s_w.crafts[k].alive, "KEEP debris cleared");
    CHECK_MSG(s_w.crafts[c].alive, "debris with crew aboard cleared");
    CHECK(s_w.crafts[p].alive && s_w.crafts[r].alive && s_w.crafts[ia].alive);
}

TEST(audock2_cull_spares_kept_crewed_and_pending_craft) {
    int f, k, c, p, r, ia = sweep_lineup(&f, &k, &c, &p, &r);
    world_cull(&s_w);
    CHECK(!s_w.crafts[f].alive);
    CHECK_MSG(s_w.crafts[k].alive, "KEEP debris culled");
    CHECK_MSG(s_w.crafts[c].alive, "debris with crew aboard culled");
    CHECK_MSG(s_w.crafts[p].alive, "debris waiting to be split culled");
    CHECK(s_w.crafts[r].alive && s_w.crafts[ia].alive);
}

TEST(audock2_eviction_spares_kept_and_crewed_craft) {
    int f, k, c, p, r, ia = sweep_lineup(&f, &k, &c, &p, &r), got;
    got = world_evict_slot(&s_w);
    CHECK_MSG(got == f, "first pick %d, want the free debris %d", got, f);
    got = world_evict_slot(&s_w);
    CHECK_MSG(got < 0, "second pick %d: kept / crewed / pending craft must all be safe", got);
    CHECK(s_w.crafts[k].alive && s_w.crafts[c].alive && s_w.crafts[p].alive && s_w.crafts[r].alive && s_w.crafts[ia].alive);
}

TEST(audock2_trim_to_my_share_spares_kept_and_crewed_craft) {
    int f, k, c, p, r, ia = sweep_lineup(&f, &k, &c, &p, &r);
    s_w.net.cap = 2;
    world_trim_mine(&s_w);
    CHECK(!s_w.crafts[f].alive);
    CHECK_MSG(s_w.crafts[k].alive, "KEEP debris trimmed");
    CHECK_MSG(s_w.crafts[c].alive, "debris with crew aboard trimmed");
    CHECK(s_w.crafts[p].alive && s_w.crafts[r].alive && s_w.crafts[ia].alive);
}

// ================================================================== (k) fairing halves in a full world
static void fairing_ship(void) {
    static Craft bp;
    int base, t;
    blueprint_clear(&bp);
    base = blueprint_place_root(&bp, P_TANK_2x2);
    t = blueprint_attach(&bp, P_FAIRING_2, base, ATT_TOP, 0.0f, 0);
    if (t >= 0) blueprint_attach(&bp, P_PROBE, t, ATT_TOP, 0.0f, 0);
    fairing_autofit(&bp);
    blueprint_autostage(&bp);
    tf_spawn(&s_w, &bp);
    tf_place(&s_w, s_w.active, BODY_EARTH, 0.4, ALT, 0, 0.0, circ());
    s_w.crafts[s_w.active].sas = 0;
    craft_recompute(&s_w.crafts[s_w.active]);
}

static void press_all(void) {
    int g;
    for (g = 0; g < 12; g++) {
        if (craft_next_live_stage(&s_w.crafts[s_w.active]) < 0) break;
        world_stage(&s_w);
    }
}

TEST(audock2_fairing_halves_lost_to_a_full_world_are_reported_and_no_ship_is_dropped) {
    int i, rockets = 0;
    fairing_ship();
    s_fill = s_w.crafts[s_w.active];
    fill_world(CRAFT_ROCKET, 0);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    s_w.nevents = 0;
    press_all();
    CHECK_MSG(events_of(EV_WORLD_FULL) >= 2, "%d world-full reports for two lost halves", events_of(EV_WORLD_FULL));
    CHECK_MSG(events_of(EV_CRAFT_DROPPED) == 0, "an unmanned ship was dropped for a fairing half");
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) rockets += s_w.crafts[i].alive && s_w.crafts[i].kind == CRAFT_ROCKET;
    CHECK_MSG(rockets == WORLD_MAX_CRAFTS, "%d ships left of %d", rockets, WORLD_MAX_CRAFTS);
}

// the old way: a fairing disc with a shroud height in aux (older saves) throws two halves itself, no shell parts
static void legacy_fairing_ship(void) {
    static Craft bp;
    int base, t, i;
    blueprint_clear(&bp);
    base = blueprint_place_root(&bp, P_TANK_2x2);
    t = blueprint_attach(&bp, P_FAIRING_2, base, ATT_TOP, 0.0f, 0);
    if (t >= 0) blueprint_attach(&bp, P_PROBE, t, ATT_TOP, 0.0f, 0);
    blueprint_autostage(&bp);
    tf_spawn(&s_w, &bp);
    tf_place(&s_w, s_w.active, BODY_EARTH, 0.4, ALT, 0, 0.0, circ());
    s_w.crafts[s_w.active].sas = 0;
    for (i = 0; i < s_w.crafts[s_w.active].nparts; i++)
        if (g_parts[s_w.crafts[s_w.active].parts[i].def].kind == PK_FAIRING) {
            s_w.crafts[s_w.active].parts[i].aux = 1.5f;
            s_w.crafts[s_w.active].parts[i].stage = 0;
        }
    craft_recompute(&s_w.crafts[s_w.active]);
}

TEST(audock2_legacy_fairing_throws_two_halves_in_a_free_world_and_reports_them_in_a_full_one) {
    int i, halves = 0, rockets = 0;
    legacy_fairing_ship();
    press_all();
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) halves += s_w.crafts[i].alive && s_w.crafts[i].kind == CRAFT_DEBRIS;
    CHECK_MSG(halves == 2, "%d halves in a free world, want 2", halves);
    CHECK(events_of(EV_WORLD_FULL) == 0);
    memset(&s_w, 0, sizeof s_w);
    legacy_fairing_ship();
    s_fill = s_w.crafts[s_w.active];
    fill_world(CRAFT_ROCKET, 0);
    s_w.nevents = 0;
    press_all();
    CHECK_MSG(events_of(EV_WORLD_FULL) >= 2, "%d world-full reports for two lost halves", events_of(EV_WORLD_FULL));
    CHECK(events_of(EV_CRAFT_DROPPED) == 0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) rockets += s_w.crafts[i].alive && s_w.crafts[i].kind == CRAFT_ROCKET;
    CHECK_MSG(rockets == WORLD_MAX_CRAFTS, "%d ships left of %d", rockets, WORLD_MAX_CRAFTS);
}

TEST(audock2_second_fairing_half_never_evicts_the_first) {
    int i, halves = 0, victim;
    fairing_ship();
    s_fill = s_w.crafts[s_w.active];
    fill_world(CRAFT_ROCKET, 1);   // crewed: not to be dropped
    victim = s_w.active == 3 ? 4 : 3;
    s_w.crafts[victim].alive = 0;   // exactly one free slot
    s_w.nevents = 0;
    press_all();
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) halves += s_w.crafts[i].alive && s_w.crafts[i].kind == CRAFT_DEBRIS;
    CHECK_MSG(halves == 1, "%d fairing halves alive, want the first one", halves);
    CHECK_MSG(events_of(EV_WORLD_FULL) >= 1, "the half that did not fit was lost silently");
    CHECK(events_of(EV_CRAFT_DROPPED) == 0);
}

// ================================================================== (l) the resource carry
TEST(audock2_undock_splits_the_resource_carry_between_the_halves) {
    int ia = add_ship(1, P_POD1, P_TANK_1x4, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), other;
    double before = 0.0, after;
    CHECK(join(ia, 3, ib, 1));
    s_w.crafts[ia].resCarry[PC_FUEL] = 0.3;
    s_w.crafts[ia].resCarry[PC_MONO] = -0.2;
    before = s_w.crafts[ia].resCarry[PC_FUEL];
    other = world_undock(&s_w, ia, 3);
    CHECK(other >= 0);
    if (other < 0) return;
    after = s_w.crafts[ia].resCarry[PC_FUEL] + s_w.crafts[other].resCarry[PC_FUEL];
    CHECK_MSG(fabs(after - before) < 1e-9, "carry %g became %g", before, after);
    CHECK_MSG(s_w.crafts[other].resCarry[PC_FUEL] > 0.05, "the far half got %g of 0.3", s_w.crafts[other].resCarry[PC_FUEL]);
    CHECK_MSG(s_w.crafts[ia].resCarry[PC_FUEL] > 0.05, "this half kept %g of 0.3", s_w.crafts[ia].resCarry[PC_FUEL]);
}

// ================================================================== (m) a roof is ground
static int roof_rig(int inOrbit, int *rocket) {
    Craft bp;
    int pod, tank, a, top;
    Craft *r;
    double topY;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_LUMEN, tank, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    *rocket = tf_spawn(&s_w, &bp);
    if (inOrbit) {
        tf_place(&s_w, *rocket, BODY_EARTH, 1.0, 200000.0, 0, 0.0, circ());
        s_w.crafts[*rocket].sas = 0;
    }
    tf_run(&s_w, 4.0);
    a = world_eva(&s_w);
    if (a < 0) return -1;
    tf_run(&s_w, 5.0);
    r = &s_w.crafts[*rocket];
    top = tf_find(r, P_POD1);
    topY = (double)r->parts[top].y + (double)g_parts[P_POD1].h * 0.5;
    s_w.crafts[a].pos = craft_local_to_world(r, v2f(r->parts[top].x, (float)(topY + 1.0)));
    s_w.crafts[a].vel = r->vel;
    s_w.crafts[a].rot = r->rot;
    s_w.crafts[a].angv = 0.0;
    s_w.crafts[a].evaGraceT = 0.0;
    return a;
}

TEST(audock2_astronaut_standing_on_a_landed_roof_is_grounded) {
    int rocket, a, i;
    a = roof_rig(0, &rocket);
    CHECK(a >= 0);
    if (a < 0) return;
    for (i = 0; i < 60 * 8; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
    CHECK(s_w.crafts[a].alive);
    CHECK_MSG(s_w.crafts[a].grounded == 1, "standing on the roof: grounded %d", s_w.crafts[a].grounded);
}

TEST(audock2_astronaut_above_the_roof_or_beside_an_orbiting_ship_is_not_grounded) {
    int rocket, a, i;
    a = roof_rig(0, &rocket);
    CHECK(a >= 0);
    if (a < 0) return;
    for (i = 0; i < 60 * 8; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
    s_w.crafts[a].pos = v2d_add(s_w.crafts[a].pos, v2d_scale(v2d_norm(v2d_sub(s_w.crafts[a].pos, body_pos(BODY_EARTH, s_w.time))), 30.0));
    s_w.crafts[a].vel = s_w.crafts[rocket].vel;
    world_step(&s_w, TF_DT);
    world_step(&s_w, TF_DT);   // the flag is set after a step and read by the next
    CHECK_MSG(s_w.crafts[a].grounded == 0, "30 m above the roof: grounded %d", s_w.crafts[a].grounded);
    a = roof_rig(1, &rocket);
    CHECK(a >= 0);
    if (a < 0) return;
    for (i = 0; i < 60 * 3; i++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
    CHECK_MSG(s_w.crafts[a].grounded == 0, "next to a ship in orbit: grounded %d", s_w.crafts[a].grounded);
}

// ================================================================== (n) EVA on a full world
TEST(audock2_eva_on_a_full_world_never_evicts_an_unmanned_ship) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA"), a, k;
    s_fill = s_w.crafts[ia];
    fill_world(CRAFT_ROCKET, 0);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    s_w.nevents = 0;
    CHECK(world_eva(&s_w) == -1);
    CHECK(events_of(EV_CRAFT_DROPPED) == 0);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS && tf_count(&s_w, CRAFT_ROCKET) == WORLD_MAX_CRAFTS);
    CHECK(s_w.active == ia && s_w.crafts[ia].crew == 1);
    k = ia == 5 ? 6 : 5;
    s_w.crafts[k].kind = CRAFT_DEBRIS;   // one piece of debris to take instead
    a = world_eva(&s_w);
    CHECK(a >= 0);
    CHECK(alive_count(&s_w) == WORLD_MAX_CRAFTS);
    CHECK(tf_count(&s_w, CRAFT_ROCKET) == WORLD_MAX_CRAFTS - 1 && tf_count(&s_w, CRAFT_ASTRONAUT) == 1 && tf_count(&s_w, CRAFT_DEBRIS) == 0);
}

// ================================================================== (o) a loaded astronaut
static int astro_save(int onMoon) {
    static Craft bp, bpo;
    char nm[WSFMT_NAME_LEN];
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA"), a;
    size_t n;
    a = world_eva(&s_w);
    CHECK(a >= 0);
    if (onMoon) {
        tf_place(&s_w, a, BODY_MOON, 0.4, 12.0, 1, 0.0, 0.0);
        s_w.crafts[a].altitude = 12.0f;
    }
    s_w.crafts[a].grounded = 0;
    s_w.crafts[a].evaWalkDir = 1000000;
    s_w.crafts[a].evaGraceT = 0.0;
    ship_blueprint(&bp, P_POD1, P_TANK_1x2, 0);
    n = wsfmt_encoded_size(&s_w, &bp);
    CHECK(n > 0 && n <= sizeof s_buf);
    CHECK(wsfmt_encode(&s_w, &bp, "SHIP", s_buf, n) == n);
    memset(&s_w2, 0, sizeof s_w2);
    CHECK(wsfmt_decode(s_buf, n, &s_w2, &bpo, nm) == WSF_OK);
    (void)ia;
    return a;
}

TEST(audock2_loaded_astronaut_walk_input_is_clamped) {
    int a = astro_save(0);
    CHECK_MSG(s_w2.crafts[a].evaWalkDir >= -1 && s_w2.crafts[a].evaWalkDir <= 1, "walk input %d", s_w2.crafts[a].evaWalkDir);
}

TEST(audock2_loaded_astronaut_low_over_the_ground_gets_a_short_grace) {
    int a = astro_save(1);
    CHECK_MSG(s_w2.crafts[a].evaGraceT > s_w2.time, "grace %g at time %g", s_w2.crafts[a].evaGraceT, s_w2.time);
    CHECK(s_w2.crafts[a].evaGraceT <= s_w2.time + EVA_GRACE_S + 1e-9);
    a = astro_save(0);
    CHECK_MSG(s_w2.crafts[a].evaGraceT <= s_w2.time, "an astronaut in orbit was given grace %g", s_w2.crafts[a].evaGraceT);
}

// ================================================================== (p)(q) ladder grips
static int astro_grab(int host) {
    int a, lad, k;
    Craft *r;
    a = world_eva(&s_w);
    if (a < 0) return -1;
    r = &s_w.crafts[host];
    lad = tf_find(r, P_LADDER);
    s_w.active = a;
    s_w.crafts[a].pos = craft_local_to_world(r, v2f(r->parts[lad].x + 0.2f, r->parts[lad].y));
    s_w.crafts[a].vel = craft_point_vel(r, v2f(r->parts[lad].x, r->parts[lad].y));
    s_w.crafts[a].evaClimb = 1.0f;
    for (k = 0; k < 10 && !s_w.crafts[a].evaHost; k++) { world_step(&s_w, TF_DT); s_w.nevents = 0; }
    s_w.crafts[a].evaClimb = 0.0f;
    return s_w.crafts[a].evaHost ? a : -1;
}

// 1 while astronaut a holds a ladder of craft h, standing at the ladder's point
static int holds(int a, int h, double *off) {
    const Craft *c = &s_w.crafts[a], *r = &s_w.crafts[h];
    Vec2d want;
    if (!r->alive || c->evaHost != r->uid) return 0;
    if (c->evaPart < 0 || c->evaPart >= r->nparts || g_parts[r->parts[c->evaPart].def].climbable == 0) return 0;
    want = craft_local_to_world(r, v2f(r->parts[c->evaPart].x, r->parts[c->evaPart].y + c->evaS));
    *off = v2d_len(v2d_sub(want, c->pos));
    return *off < 0.05;
}

static int still_holds_for(int a, int h, int steps) {
    int i;
    double off = 0.0;
    for (i = 0; i < steps; i++) {
        world_step(&s_w, TF_DT);
        s_w.nevents = 0;
        if (!holds(a, h, &off)) return 0;
    }
    return 1;
}

TEST(audock2_ladder_grip_survives_the_host_merging_into_another_ship) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 2, 1, 0.5, "BB"), a;
    a = astro_grab(ib);
    CHECK(a >= 0);
    if (a < 0) return;
    CHECK(join(ia, 3, ib, 1));
    CHECK_MSG(still_holds_for(a, ia, 40), "the astronaut let go when his ship merged (host uid %d, ship uid %d)", s_w.crafts[a].evaHost,
              s_w.crafts[ia].uid);
}

TEST(audock2_ladder_grip_survives_a_merge_that_compacts_the_part_list) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 2, 1, 0.5, "BB"), a;
    a = astro_grab(ib);
    CHECK(a >= 0);
    if (a < 0) return;
    s_w.crafts[ia].parts[1].state |= PS_DESTROYED;   // dead parts in both ships: every index above them moves
    s_w.crafts[ib].parts[3].state |= PS_DESTROYED;
    CHECK(join(ia, 3, ib, 1));
    CHECK(!s_w.crafts[ib].alive);
    CHECK_MSG(still_holds_for(a, ia, 40), "the astronaut let go after the part list was compacted");
}

TEST(audock2_ladder_grip_on_the_ships_own_ladder_survives_a_dock) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 2, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 0, 1, 0.5, "BB"), a;
    a = astro_grab(ia);
    CHECK(a >= 0);
    if (a < 0) return;
    CHECK(join(ia, 3, ib, 1));
    CHECK_MSG(still_holds_for(a, ia, 40), "the astronaut let go of his own ship's ladder when another ship docked");
}

// crewB = crew on the ladder's ship: with 0 the crew (and so the old uid) stay on the other half, the ladder goes to the new piece
static void ladder_undock(int crewB, int expectNewUid) {
    int ia = add_ship(1, P_POD1, P_TANK_1x2, 0, 1, 0.5, "AA");
    int ib = add_ship(0, P_POD3, P_TANK_1x2, 2, crewB, 0.5, "BB"), a, other, hostUid;
    CHECK(join(ia, 3, ib, 1));
    a = astro_grab(ia);   // the ladder is on B's half of the joined ship
    CHECK(a >= 0);
    if (a < 0) return;
    other = world_undock(&s_w, ia, 3);
    CHECK(other >= 0);
    if (other < 0) return;
    hostUid = s_w.crafts[a].evaHost;
    CHECK_MSG(hostUid == s_w.crafts[other].uid || hostUid == s_w.crafts[ia].uid, "host uid %d is neither half (%d, %d)", hostUid,
              s_w.crafts[ia].uid, s_w.crafts[other].uid);
    CHECK_MSG((hostUid == s_w.crafts[other].uid) == expectNewUid, "host uid %d: expected the %s half (old uid %d, new uid %d)", hostUid,
              expectNewUid ? "new" : "old", s_w.crafts[ia].uid, s_w.crafts[other].uid);
    CHECK_MSG(still_holds_for(a, hostUid == s_w.crafts[other].uid ? other : ia, 40), "the astronaut let go when his half became a ship of its own");
}

TEST(audock2_ladder_grip_follows_its_half_to_a_new_ship_on_undock) { ladder_undock(0, 1); }
TEST(audock2_ladder_grip_stays_when_its_half_keeps_the_old_ship_on_undock) { ladder_undock(1, 0); }
