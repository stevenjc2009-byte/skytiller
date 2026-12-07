// test_debugmenu.c - the DEBUG MENU in multiplayer, the parts without a screen (game/debugmenu_net.c and
// game/debugmenu_place.c): which command is allowed online, which crafts it may touch, where a teleport puts
// a craft and that the net layer then carries that to the other console.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_net_sync_util.h"
#include "game/debugmenu_net.c"
#include "game/debugmenu_place.c"
#include "sim/blueprint.h"
#include "sim/remote.h"

#define REMOTE_UID 77

// A world with my flown craft (slot returned in *mine) and, when remote, another player's craft at (body, ang, alt).
static World *dm_world(int *mine, int *theirs, int withRemote, int body, double ang, double alt) {
    static Craft bp;
    World *w = malloc(sizeof *w);
    tf_ref2(&bp);
    *mine = tf_spawn(w, &bp);
    w->net.player = 1;
    *theirs = -1;
    if (withRemote) {
        Craft c;
        blueprint_spawn(&bp, &c, w->time, REMOTE_UID, 0);
        *theirs = world_add_remote(w, &c, 2);
        if (*theirs >= 0) tf_place(w, *theirs, body, ang, alt, 0, 0.0, sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)));
    }
    return w;
}

static const DbgNet ON = {1, 0, 0};

TEST(debugmenu_single_player_allows_everything) {
    int me, o, c;
    World *w = dm_world(&me, &o, 0, BODY_EARTH, 0.0, 0.0);
    DbgNet off = {0, 1, 1};   // even with rails and a race flagged, offline nothing is refused
    for (c = 0; c < DBGC_COUNT; c++) CHECK(dbg_refusal(w, c, 1, &off) == NULL);
    CHECK(dbg_refusal(w, DBGC_TELEPORT, 0, NULL) == NULL);
    free(w);
}

TEST(debugmenu_online_refusal_table) {
    int me, o;
    World *w = dm_world(&me, &o, 1, BODY_EARTH, 1.0, 300000.0);
    DbgNet n = ON;
    const char *why;
    // valid: nothing in the way
    CHECK(dbg_refusal(w, DBGC_TELEPORT, 0, &n) == NULL);
    // the flown craft is a copy of another player's
    w->active = o;
    why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
    CHECK(why && strcmp(why, "NOT YOUR CRAFT") == 0);
    w->active = -1;
    why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
    CHECK(why && strcmp(why, "NO ACTIVE CRAFT") == 0);
    w->active = me;
    // another player's part aboard (docked)
    w->crafts[me].parts[0].owner = 2;
    why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
    CHECK(why && strcmp(why, "ANOTHER PLAYER'S PARTS ON BOARD") == 0);
    w->crafts[me].parts[0].owner = 1;   // my own part marked with my id is still mine
    CHECK(dbg_refusal(w, DBGC_TELEPORT, 0, &n) == NULL);
    w->crafts[me].parts[0].owner = 0;
    // rails warp: the relay owns the clock
    n.railsLocked = 1;
    why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
    CHECK(why && strcmp(why, "STOP TIME WARP FIRST") == 0);
    n.railsLocked = 0;
    // my race
    n.raceMine = 1;
    why = dbg_refusal(w, DBGC_TELEPORT, 0, &n);
    CHECK(why && strcmp(why, "NOT DURING YOUR RACE") == 0);
    why = dbg_refusal(w, DBGC_FUEL, 1, &n);
    CHECK(why && strcmp(why, "NOT DURING YOUR RACE") == 0);
    why = dbg_refusal(w, DBGC_HEAT, 1, &n);
    CHECK(why && strcmp(why, "NOT DURING YOUR RACE") == 0);
    CHECK(dbg_refusal(w, DBGC_FUEL, 0, &n) == NULL);   // switching a cheat OFF is always fine
    CHECK(dbg_refusal(w, DBGC_HEAT, 0, &n) == NULL);
    CHECK(dbg_refusal(w, DBGC_CLEAN_DEBRIS, 0, &n) == NULL);   // only ever takes my own debris
    CHECK(dbg_refusal(w, DBGC_AUTOPILOT, 1, &n) == NULL);
    n.raceMine = 0;
    CHECK(dbg_refusal(w, DBGC_FUEL, 1, &n) == NULL);
    CHECK(dbg_refusal(w, DBGC_HEAT, 1, &n) == NULL);
    free(w);
}

TEST(debugmenu_clean_debris_only_mine) {
    int me, o, mineDeb, theirDeb, splitDeb, rocket, n;
    World *w = dm_world(&me, &o, 1, BODY_EARTH, 1.0, 300000.0);
    Craft d = w->crafts[me];
    d.kind = CRAFT_DEBRIS;
    d.grounded = d.parked = 0;   // adrift, not resting on the pad (a landed craft there is kept)
    d.crew = 0;                  // debris has nobody aboard (a crewed craft is never swept)
    d.uid = 201;
    mineDeb = world_add_craft_mine(w, &d);
    d.uid = 202;
    splitDeb = world_add_craft_mine(w, &d);
    w->crafts[splitDeb].needSplit = 1;
    d.uid = 203;
    theirDeb = world_add_remote(w, &d, 2);
    rocket = world_add_craft_mine(w, &w->crafts[me]);   // a second ship of mine (kind CRAFT_ROCKET)
    CHECK(mineDeb >= 0 && splitDeb >= 0 && theirDeb >= 0 && rocket >= 0);
    CHECK(w->crafts[theirDeb].remote && w->crafts[theirDeb].kind == CRAFT_DEBRIS);
    CHECK(dbg_may_clear(w, mineDeb) && !dbg_may_clear(w, theirDeb) && !dbg_may_clear(w, splitDeb));
    CHECK(!dbg_may_clear(w, me) && !dbg_may_clear(w, o) && !dbg_may_clear(w, rocket));
    n = dbg_clear_debris(w);
    CHECK(n == 1);
    CHECK(!w->crafts[mineDeb].alive);
    CHECK(w->crafts[theirDeb].alive && w->crafts[theirDeb].remote == 2);   // another player's debris untouched
    CHECK(w->crafts[splitDeb].alive && w->crafts[me].alive && w->crafts[o].alive && w->crafts[rocket].alive);
    CHECK(w->active == me);
    CHECK(dbg_clear_debris(w) == 0);
    free(w);
}

// CLEAR ALL DEBRIS: the KEEP mark protects, the tally the confirmation shows is what the clear removes.
TEST(debugmenu_clean_debris_respects_keep_and_tally) {
    int me, o, a, b, c, n;
    int tally[DC_COUNT];
    World *w = dm_world(&me, &o, 1, BODY_EARTH, 1.0, 300000.0);
    Craft d = w->crafts[me];
    d.kind = CRAFT_DEBRIS;
    d.grounded = d.parked = 0;
    d.crew = 0;
    d.uid = 301;
    a = world_add_craft_mine(w, &d);
    d.uid = 302;
    b = world_add_craft_mine(w, &d);
    d.uid = 303;
    c = world_add_craft_mine(w, &d);
    CHECK(a >= 0 && b >= 0 && c >= 0);
    craft_set_kept(&w->crafts[b], 1);   // a station nobody flies: stays
    CHECK(dbg_debris_why(w, b) == DC_KEEP_MARKED && !dbg_may_clear(w, b));
    CHECK(dbg_debris_tally(w, tally) == 2);              // a and c
    CHECK(tally[DC_KEEP_MARKED] == 1 && tally[DC_KEEP_ACTIVE] == 1 && tally[DC_KEEP_REMOTE] == 1);
    w->crafts[c].crew = 1;                               // someone climbs aboard between the ask and the confirm
    CHECK(dbg_debris_tally(w, tally) == 1 && !dbg_may_clear(w, c));
    w->crafts[c].crew = 0;
    n = dbg_clear_debris(w);
    CHECK(n == 2 && !w->crafts[a].alive && !w->crafts[c].alive);
    CHECK(w->crafts[b].alive && craft_kept(&w->crafts[b]));   // the marked one survived
    CHECK(dbg_debris_tally(w, tally) == 0 && dbg_clear_debris(w) == 0);
    craft_set_kept(&w->crafts[b], 0);                    // unmarked: now it goes
    CHECK(dbg_debris_tally(w, tally) == 1 && dbg_clear_debris(w) == 1 && !w->crafts[b].alive);
    CHECK(w->crafts[me].alive && w->active == me);
    free(w);
}

// A landed craft counts as on the pad only on Earth, at rest, inside the pad zone.
TEST(debugmenu_on_pad_matches_the_pad_zone) {
    int me, o;
    World *w = dm_world(&me, &o, 1, BODY_EARTH, 1.0, 300000.0);
    Craft *c = &w->crafts[me];
    double R = g_bodies[BODY_EARTH].radius;
    double padAng = terrain_pad_angle(0), farAng = TERRAIN_PAD_ANGLE - 5000.0 / R;
    Vec2d e = body_pos(BODY_EARTH, w->time);
    c->soi = BODY_EARTH;
    c->grounded = 1;
    c->parked = 0;
    c->pos = v2d_add(e, v2d(R * cos(padAng), R * sin(padAng)));
    CHECK(dbg_on_pad(w, c));                             // resting on a pad
    c->pos = v2d_add(e, v2d(R * cos(farAng), R * sin(farAng)));
    CHECK(!dbg_on_pad(w, c));                            // resting 5 km from the runway end
    c->grounded = 0;
    c->parked = 1;
    c->parkRel = v2d(R * cos(padAng), R * sin(padAng));
    CHECK(dbg_on_pad(w, c));                             // parked (time-warped) on a pad: the parked spot is used
    c->parked = 0;
    c->pos = v2d_add(e, v2d(R * cos(padAng), R * sin(padAng)));
    CHECK(!dbg_on_pad(w, c));                            // over the pad but not at rest
    c->grounded = 1;
    c->soi = BODY_MOON;
    CHECK(!dbg_on_pad(w, c));                            // landed elsewhere
    free(w);
}

TEST(debugmenu_orbit_single_player_is_the_old_spot) {
    int me, o;
    World *w = dm_world(&me, &o, 0, BODY_EARTH, 0.0, 0.0);
    Craft *c = &w->crafts[me];
    double ang, R;
    w->warpIndex = 3;
    w->nevents = 2;
    ang = dbg_sun_angle(w, BODY_MOON);
    R = g_bodies[BODY_MOON].radius + dbg_orbit_alt(BODY_MOON);
    dbg_place_orbit(w, c, BODY_MOON, 0);
    CHECK_NEAR(v2d_len(v2d_sub(c->pos, body_pos(BODY_MOON, w->time))), R, 1e-3);
    CHECK_NEAR(atan2(c->pos.y - body_pos(BODY_MOON, w->time).y, c->pos.x - body_pos(BODY_MOON, w->time).x), ang, 1e-9);
    CHECK(c->soi == BODY_MOON && c->teleported == 1 && c->rec.flying == 0 && c->grounded == 0);
    CHECK(w->warpIndex == 0 && w->nevents == 0);   // alone the teleport resets warp and events
    free(w);
}

TEST(debugmenu_orbit_online_leaves_warp_to_the_relay_and_keeps_distance) {
    int me, o;
    World *w = dm_world(&me, &o, 0, BODY_EARTH, 0.0, 0.0);
    Craft *c = &w->crafts[me];
    Craft *t;
    double ang = dbg_sun_angle(w, BODY_MOON), R = g_bodies[BODY_MOON].radius + dbg_orbit_alt(BODY_MOON);
    int them;
    Craft theirs;
    static Craft bp;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &theirs, w->time, REMOTE_UID, 0);
    them = world_add_remote(w, &theirs, 2);
    CHECK(them >= 0);
    // another player already sits exactly on my spot: the old maths would land on top of him
    tf_place(w, them, BODY_MOON, ang, dbg_orbit_alt(BODY_MOON), 0, 0.0, sqrt(g_bodies[BODY_MOON].gm / R));
    t = &w->crafts[them];
    w->warpIndex = 2;
    w->nevents = 1;
    dbg_place_orbit(w, c, BODY_MOON, 1);
    CHECK(w->warpIndex == 2 && w->nevents == 1);   // the relay owns warp, events of this frame stay
    CHECK(v2d_len(v2d_sub(c->pos, t->pos)) >= 800.0);
    CHECK_NEAR(v2d_len(v2d_sub(c->pos, body_pos(BODY_MOON, w->time))), R, 1e-3);   // still the same orbit height
    CHECK(c->soi == BODY_MOON && c->teleported == 1 && c->rec.flying == 0);
    // alone (the old behaviour) the same input lands on the other craft
    dbg_place_orbit(w, c, BODY_MOON, 0);
    CHECK(v2d_len(v2d_sub(c->pos, t->pos)) < 1.0);
    free(w);
}

TEST(debugmenu_land_online_keeps_150m_from_another_player) {
    int me, o;
    World *w = dm_world(&me, &o, 0, BODY_EARTH, 0.0, 0.0);
    Craft *c = &w->crafts[me], *t;
    DbgLand a, b;
    Craft theirs;
    static Craft bp;
    int them;
    tf_ref2(&bp);
    // where I would land alone
    dbg_place_land(w, c, BODY_MOON, 0, &a);
    // another player stands on that spot
    blueprint_spawn(&bp, &theirs, w->time, REMOTE_UID, 0);
    them = world_add_remote(w, &theirs, 2);
    CHECK(them >= 0);
    t = &w->crafts[them];
    *t = *c;
    t->uid = REMOTE_UID;
    t->remote = 2;
    t->alive = 1;
    t->pos = c->pos;
    dbg_place_land(w, c, BODY_MOON, 1, &b);
    CHECK(v2d_len(v2d_sub(c->pos, t->pos)) >= 150.0);
    CHECK(c->soi == BODY_MOON && c->teleported == 1 && c->grounded == 0 && c->restFrames == 100000);
    CHECK(b.clear > -0.5 && b.clear < 1.0);   // lowest point on the ground, not in it and not floating
    CHECK(fabs(b.ang - a.ang) > 1e-9);
    dbg_place_land(w, c, BODY_MOON, 0, &b);
    CHECK(v2d_len(v2d_sub(c->pos, t->pos)) < 1.0);   // alone: the same flattest spot as before
    free(w);
}

TEST(debugmenu_pad_zone_covers_pads_and_runway) {
    int i;
    CHECK(!dbg_pad_zone(BODY_MOON, TERRAIN_PAD_ANGLE));   // only Earth has pads
    for (i = 0; i < TERRAIN_MAX_PADS; i++) CHECK(dbg_pad_zone(BODY_EARTH, terrain_pad_angle(i)));
    CHECK(dbg_pad_zone(BODY_EARTH, TERRAIN_PAD_ANGLE - 1000.0 / g_bodies[BODY_EARTH].radius));   // the runway
    CHECK(!dbg_pad_zone(BODY_EARTH, TERRAIN_PAD_ANGLE - 5000.0 / g_bodies[BODY_EARTH].radius));
    CHECK(!dbg_pad_zone(BODY_EARTH, terrain_pad_angle(TERRAIN_MAX_PADS - 1) + 2000.0 / g_bodies[BODY_EARTH].radius));
    CHECK(dbg_pad_zone(BODY_EARTH, TERRAIN_PAD_ANGLE + 2.0 * 3.14159265358979323846));   // angle wrap
}

// Some world time at which the sub-solar point of Earth lies on the pads (the window of the flattest-spot search then
// holds them); a day at a time is plenty.
static double time_sun_on_pads(World *w) {
    double t;
    for (t = 0.0; t < 4.0e8; t += 3600.0) {
        w->time = t;
        if (fabs(dbg_sun_angle(w, BODY_EARTH) - TERRAIN_PAD_ANGLE) < 0.01) return t;
    }
    return -1.0;
}

TEST(debugmenu_land_online_never_on_a_pad) {
    int me, o;
    World *w = dm_world(&me, &o, 0, BODY_EARTH, 0.0, 0.0);
    Craft *c = &w->crafts[me];
    DbgLand a;
    double t = time_sun_on_pads(w);
    CHECK(t >= 0.0);
    if (t < 0.0) { free(w); return; }
    dbg_place_land(w, c, BODY_EARTH, 0, &a);
    CHECK(dbg_pad_zone(BODY_EARTH, a.ang));   // alone: the flat pads win the flattest-spot search (the old behaviour)
    dbg_place_land(w, c, BODY_EARTH, 1, &a);
    CHECK_MSG(!dbg_pad_zone(BODY_EARTH, a.ang), "online landed at angle %.5f on a pad", a.ang);
    CHECK(!terrain_sea_at(BODY_EARTH, a.ang));
    CHECK(a.clear > -0.5 && a.clear < 1.0);
    free(w);
}

// The teleport result must be what the net layer carries to the other console.

TEST(debugmenu_teleport_reaches_the_other_console) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 5u);
    int i, uid, k;
    Vec2d r1, r0;
    Craft *c;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    i = nt_orbit(n, 0, &bp, BODY_EARTH, 1.0, 400000.0);
    CHECK(i >= 0);
    if (i < 0) { nt_free(n); return; }
    uid = n->w[0]->crafts[i].uid;
    nt_run(n, 4.0);
    CHECK(nt_rel(n->w[1], uid, &r1, NULL));
    CHECK(n->w[1]->crafts[world_find_uid(n->w[1], uid)].soi == BODY_EARTH);
    // the debug teleport on console 0, online: to the Moon
    c = &n->w[0]->crafts[i];
    dbg_place_orbit(n->w[0], c, BODY_MOON, 1);
    CHECK(c->remote == 0 && c->soi == BODY_MOON && c->teleported == 1 && c->rec.flying == 0);
    for (k = 0; k < 40; k++) nt_run(n, 0.25);
    nt_rel(n->w[0], uid, &r0, NULL);
    CHECK(nt_rel(n->w[1], uid, &r1, NULL));
    k = world_find_uid(n->w[1], uid);
    CHECK(k >= 0 && n->w[1]->crafts[k].remote == 1 && n->w[1]->crafts[k].soi == BODY_MOON);
    CHECK(v2d_len(v2d_sub(r1, r0)) < 200.0);    // the other console shows the craft where I put it
    CHECK(fabs(v2d_len(r1) - (g_bodies[BODY_MOON].radius + dbg_orbit_alt(BODY_MOON))) < 3000.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK(n->badWorld == 0);
    nt_free(n);
}
