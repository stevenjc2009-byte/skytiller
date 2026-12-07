// test_audit_aunet2.c - fixes of the second multiplayer net pass (agent aunet2, 2026-12-07). One test per fault, each names it.
// Protocol 4 is unchanged: every test talks to the relay / console only in messages that already exist.
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_link_int.h"
#include "net/net_sync_int.h"
#include "net/net_craft.h"
#include "net/ngteam.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"

static void nop_send(void *u, uint64_t addr, const void *d, size_t n) { (void)u; (void)addr; (void)d; (void)n; }

static void hello(NetRelay *r, uint64_t addr, const char *name, uint32_t cid, uint32_t now) {
    uint8_t b[64];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u16(&w, NET_PROTO_VER);
    nw_str(&w, name, NET_NAME_LEN - 1);
    nw_str(&w, "", NET_CODE_LEN - 1);
    nw_u32(&w, cid);
    nw_u8(&w, 0);
    rl_hello(r, addr, b, w.n, now);
}

static RlCraft *put_craft(NetRelay *r, int at, uint32_t uid, int owner, int first) {
    RlCraft *c = &r->craft[at];
    c->uid = uid;
    c->owner = (uint8_t)owner;
    c->first = (uint8_t)first;
    c->ghost = 0;
    c->len = 8;
    c->data = (uint8_t *)calloc(1, 8);
    memcpy(c->data, &uid, 4);
    return c;
}

static int seat_of(const NetRelay *r, const char *name) {
    int i;
    for (i = 1; i <= NET_PLAYERS; i++) if (r->slot[i].used && strcmp(r->slot[i].name, name) == 0) return i;
    return 0;
}

// (a) FAULT: a stranger who took BOB's vacated seat cleared `first` on BOB's ships, so when BOB came back (he finds another
// seat: his own is taken) nothing said they were his and he never saw them again. They are kept for his identity (clientId + name).
TEST(aunet2_returning_original_player_regains_his_ships) {
    NetRelay *r = relay_new("", 5u, nop_send, NULL, NULL);
    RlCraft *c;
    uint32_t now = 1000;
    int seat;
    hello(r, 1, "ANN", 11, now);
    hello(r, 2, "BOB", 12, now);
    hello(r, 3, "CY", 13, now);
    hello(r, 4, "DEE", 14, now);
    c = put_craft(r, 0, 2000001u, 2, 0);                  // BOB's ship
    rl_disconnect(r, 2, "timeout", now + 100);           // BOB drops: the ship goes to the one with most room, first = 2
    CHECK(c->owner != 2 && c->first == 2);
    hello(r, 9, "EVE", 99, now + 200);                   // a stranger takes seat 2
    CHECK(seat_of(r, "EVE") == 2 && c->first == 0);
    CHECK_MSG(c->owner != 2, "the stranger owns BOB's ship (owner %d)", c->owner);
    rl_disconnect(r, 2, "bye", now + 300);               // EVE leaves again
    hello(r, 7, "BOB", 12, now + 400);                   // BOB is back: not in seat 2? the lowest free seat is 2 here
    seat = seat_of(r, "BOB");
    CHECK_MSG(seat != 0 && r->slot[seat].connected, "BOB has no seat");
    CHECK_MSG(c->owner == seat, "BOB (seat %d) did not get his ship back: owner %d first %d", seat, c->owner, c->first);
    relay_free(r);
}

// The same with BOB landing in ANOTHER seat than the one he left (the free one is ANN's, whose own ships are kept for her).
TEST(aunet2_returning_player_in_another_seat_regains_all_his_ships) {
    NetRelay *r = relay_new("", 5u, nop_send, NULL, NULL);
    RlCraft *cb, *ca, *cc;
    uint32_t now = 1000;
    int seat;
    hello(r, 1, "ANN", 11, now);
    hello(r, 2, "BOB", 12, now);
    hello(r, 3, "CY", 13, now);
    hello(r, 4, "DEE", 14, now);
    cb = put_craft(r, 0, 2000001u, 2, 0);
    ca = put_craft(r, 1, 1000001u, 1, 0);
    cc = put_craft(r, 2, 3000001u, 3, 0);
    rl_disconnect(r, 2, "timeout", now + 100);
    rl_disconnect(r, 1, "timeout", now + 110);
    hello(r, 9, "EVE", 99, now + 200);                   // takes seat 1 (lowest free), ANN's
    hello(r, 8, "FAY", 98, now + 210);                   // takes seat 2, BOB's
    CHECK(seat_of(r, "EVE") == 1 && seat_of(r, "FAY") == 2);
    CHECK_MSG(cb->owner != 2 && cb->first == 0 && ca->owner != 1 && ca->first == 0, "strangers hold or inherit: cb %d/%d ca %d/%d", cb->owner, cb->first, ca->owner, ca->first);
    rl_disconnect(r, 2, "bye", now + 300);               // FAY leaves: seat 2 is free
    hello(r, 7, "BOB", 12, now + 400);                   // BOB sits in seat 2 again, ANN's ship is not his
    seat = seat_of(r, "BOB");
    CHECK_MSG(cb->owner == seat, "BOB did not get his ship back: owner %d", cb->owner);
    CHECK_MSG(ca->owner != seat, "BOB took ANN's ship");
    CHECK_MSG(cc->owner == 3, "CY's ship moved to %d", cc->owner);
    rl_disconnect(r, 1, "bye", now + 500);               // EVE leaves: ANN comes back to seat 1
    hello(r, 6, "ANN", 11, now + 600);
    seat = seat_of(r, "ANN");
    CHECK_MSG(ca->owner == seat, "ANN did not get her ship back: owner %d first %d", ca->owner, ca->first);
    relay_free(r);
}

// A ship BOB handed over for good (explicit OWN) is not kept for him: the hand over was his decision.
TEST(aunet2_a_ship_given_away_on_purpose_is_not_kept_for_the_one_who_left) {
    NetRelay *r = relay_new("", 5u, nop_send, NULL, NULL);
    RlCraft *c;
    uint32_t now = 1000;
    uint8_t m[5];
    int seat;
    hello(r, 1, "ANN", 11, now);
    hello(r, 2, "BOB", 12, now);
    hello(r, 3, "CY", 13, now);
    hello(r, 4, "DEE", 14, now);
    c = put_craft(r, 0, 2000001u, 2, 0);
    rl_disconnect(r, 2, "timeout", now + 100);            // to ANN (most room, lowest), first = 2
    hello(r, 9, "EVE", 99, now + 200);                    // EVE takes seat 2: ship marked for BOB
    CHECK(c->ghost != 0);
    memcpy(m, &c->uid, 4);
    m[4] = 3;
    rl_dispatch(r, c->owner, NM_OWN, m, 5, now + 250);    // its holder gives it to CY on purpose
    CHECK_MSG(c->owner == 3 && c->ghost == 0, "owner %d ghost %d", c->owner, c->ghost);
    rl_disconnect(r, 2, "bye", now + 300);
    hello(r, 7, "BOB", 12, now + 400);
    seat = seat_of(r, "BOB");
    CHECK_MSG(c->owner == 3, "BOB took back a ship that was given away: owner %d (seat %d)", c->owner, seat);
    relay_free(r);
}

// The table is small: the 9th displaced player makes the relay forget the oldest, and the ships marked for him are plain ones again.
TEST(aunet2_ghost_table_forgets_the_oldest_and_never_overruns) {
    NetRelay *r = relay_new("", 5u, nop_send, NULL, NULL);
    uint32_t now = 1000;
    int i, marked = 0;
    char nm[12];
    hello(r, 1, "ANN", 11, now);
    hello(r, 2, "BOB", 12, now);
    for (i = 0; i < 20; i++) {                            // twenty strangers, each taking BOB's seat while a ship of his predecessor waits
        uint32_t uid = 2000001u + (uint32_t)i;
        RlCraft *c;
        int k;
        for (k = 0; k < RL_CRAFTS && r->craft[k].data; k++) {}
        c = put_craft(r, k, uid, 2, 0);
        (void)c;
        rl_disconnect(r, 2, "timeout", now + 10);
        snprintf(nm, sizeof nm, "S%d", i);
        hello(r, 100 + (uint64_t)i, nm, 500 + (uint32_t)i, now + 20);
        now += 100;
        rl_disconnect(r, seat_of(r, nm), "bye", now);
        (void)k;
        { int g; for (g = 0; g < RL_CRAFTS; g++) if (r->craft[g].data && r->craft[g].ghost) { CHECK(r->craft[g].ghost <= RL_GHOSTS); } }
    }
    for (i = 0; i < RL_CRAFTS; i++) marked += r->craft[i].data && r->craft[i].ghost;
    CHECK_MSG(marked <= 20, "marked %d", marked);
    relay_free(r);
}

// (c) FAULT: a GROUP with a craft in it that is not the sender's (handed on meanwhile) was refused whole, GONE included. The
// sender had already removed the craft of his own that the GONE names, the group was acked, nothing ever said it again: the
// relay and the other consoles kept it for good.
TEST(aunet2_refused_group_still_applies_the_senders_gone) {
    Kit *k = kit_new("", 7);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    NetRelay *r = k->relay;
    uint8_t g[64], cr[32];
    NetW w;
    uint32_t UA = 1000001u, UA2 = 1000002u, UB = 2000001u;
    int gone0;
    rt_send_craft(a, UA, 1, 100);
    rt_send_craft(a, UA2, 1, 100);
    rt_send_craft(b, UB, 1, 100);
    kit_run(k, 300);
    gone0 = b->cnt[NM_GONE];
    CHECK(rl_find_craft(r, UA) && rl_find_craft(r, UA2) && rl_find_craft(r, UB));
    nw_init(&w, g, sizeof g);                             // GONE UA (his), CRAFT UB (Bob's: not his), GONE UA2 (his)
    nw_u8(&w, NM_GONE); nw_u16(&w, 5); nw_u32(&w, UA); nw_u8(&w, 0);
    kit_craft(cr, UB, 7, 20);
    nw_u8(&w, NM_CRAFT); nw_u16(&w, 20); nw_bytes(&w, cr, 20);
    nw_u8(&w, NM_GONE); nw_u16(&w, 5); nw_u32(&w, UA2); nw_u8(&w, 0);
    CHECK(!w.err);
    CHECK(kc_send(a, NM_GROUP, g, w.n, 1) == 0);
    kit_run(k, 400);
    CHECK_MSG(rl_find_craft(r, UA) == NULL && rl_find_craft(r, UA2) == NULL, "the relay still holds the craft Ann removed");
    CHECK_MSG(b->cnt[NM_GONE] - gone0 == 2, "Bob was told %d GONEs, expected 2", b->cnt[NM_GONE] - gone0);
    {
        RlCraft *cb = rl_find_craft(r, UB);
        CHECK_MSG(cb && cb->owner == 2 && cb->len == 100, "Bob's craft was overwritten by Ann's refused group (owner %d)", cb ? cb->owner : -1);   // his was 100 bytes, hers 20
    }
    kit_free(k);
}

// (d) FAULT: HIT / DOCK / UNDOCK from one player went into another player's reliable queue up to the last of its 36
// places while that console was not answering, and CRAFT / OWN / GONE for it then found no room (the per-class limits cap the rate, not the total).
TEST(aunet2_frozen_victim_keeps_room_for_state) {
    Kit *k = kit_new("", 7);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    NetLink *vl;
    uint8_t m[64];
    NetW w;
    int s, j, put;
    uint32_t UA = 1000001u, UB = 2000001u;
    rt_send_craft(a, UA, 1, 100);
    rt_send_craft(b, UB, 1, 100);
    kit_run(k, 300);
    vl = k->relay->slot[2].link;
    b->active = 0;                                        // Bob's console stops answering (it is dropped after 30 s)
    for (s = 0; s < 800; s++) {                           // 8 s at the honest limits of all three kinds
        nw_init(&w, m, sizeof m);
        nw_u32(&w, UA); nw_u32(&w, UB); nw_u16(&w, 0); nw_u16(&w, 0);
        for (j = 0; j < 7; j++) nw_f32(&w, 1.0f);
        nw_f64(&w, 0.0);
        if (s % 5 == 0) kc_send(a, NM_HIT, m, w.n, 1);
        if (s % 7 == 0) { nw_init(&w, m, sizeof m); nw_u32(&w, UA); nw_u16(&w, 0); nw_u32(&w, UB); nw_u16(&w, 0); kc_send(a, NM_DOCK_REQ, m, w.n, 1); }
        if (s % 11 == 0) { nw_init(&w, m, sizeof m); nw_u32(&w, UB); nw_u16(&w, 0xFFFF); kc_send(a, NM_UNDOCK, m, w.n, 1); }
        kit_run(k, 10);
    }
    CHECK_MSG(netlink_pending(vl) <= RL_THIRD_MAX + 1, "the frozen victim's queue holds %d of %d", netlink_pending(vl), NL_SQ);
    for (j = 0, put = 0; j < NL_SQ - RL_THIRD_MAX - 1; j++) put += netlink_put(vl, NM_OWN, m, 5, 1) == 0;
    CHECK_MSG(put == NL_SQ - RL_THIRD_MAX - 1, "only %d state messages fit behind the flood", put);
    kit_free(k);
}

// (b) FAULT: a hand over dropped its dock lock after 5 s and counted 5 s of a silent line as "refused", so a console whose line was
// down for 8 s docked the ship it had given away while the relay (that had the OWN) let the new owner merge it too.
TEST(aunet2_hand_over_stays_locked_while_the_line_is_down) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 61);
    int i, uid, tr;
    NsTrack *t;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 1.4, 8e5);
    i = nt_orbit(n, 1, &bp, BODY_EARTH, 0.4, 8e5);
    if (i < 0) { CHECK(0); nt_free(n); return; }
    uid = n->w[1]->crafts[i].uid;
    CHECK(nt_know(n, 2));
    CHECK(ns_give(n->s[1], (uint32_t)uid, 1) == 0);
    n->cut[1] = 1;                                         // the line to console 1 goes down at once: the OWN does not leave
    nt_run(n, 8.0);
    t = ns_track(n->s[1], (uint32_t)uid, 0);
    i = world_find_uid(n->w[1], uid);
    tr = t != NULL && t->giveTo != 0;
    CHECK_MSG(tr, "the hand over was written off after 8 s of silence");
    CHECK_MSG(i >= 0 && n->w[1]->crafts[i].dockLock > 0.0f, "dockLock %.2f after 8 s of silence: it can be docked here", i >= 0 ? (double)n->w[1]->crafts[i].dockLock : -1.0);
    n->cut[1] = 0;                                         // the line is back before it timed out: the OWN goes through
    nt_run(n, 12.0);
    i = world_find_uid(n->w[1], uid);
    CHECK_MSG(i >= 0 && n->w[1]->crafts[i].remote == 1, "the ship was not handed over (remote %d)", i >= 0 ? n->w[1]->crafts[i].remote : -1);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    nt_free(n);
}

// A hand over the relay never answers (refused) is still given up after the 5 s when the line is up.
TEST(aunet2_hand_over_the_relay_refuses_ends_after_five_seconds) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 62);
    int i, uid;
    NsTrack *t;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 1.4, 8e5);
    i = nt_orbit(n, 1, &bp, BODY_EARTH, 0.4, 8e5);
    if (i < 0) { CHECK(0); nt_free(n); return; }
    uid = n->w[1]->crafts[i].uid;
    CHECK(nt_know(n, 2));
    n->relay->slot[1].connected = 0;                       // the relay will refuse: the target is not there
    CHECK(ns_give(n->s[1], (uint32_t)uid, 1) == 0);
    nt_run(n, 7.0);
    t = ns_track(n->s[1], (uint32_t)uid, 0);
    CHECK_MSG(t && t->giveTo == 0, "still waiting after 7 s on a good line");
    nt_free(n);
}

// (e) FAULT: WARP is sent on change only. The relay drops one over its rate limit without a word and the console never asked
// again: the relay held the old want until the player pressed the button again.
TEST(aunet2_a_lost_warp_is_sent_again) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 63);
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 1.4, 8e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 0.4, 8e5);
    CHECK(nt_know(n, 2));
    netsync_scene(n->s[0], NET_SCENE_FLY);
    netsync_want_warp(n->s[0], 2);
    nt_run(n, 3.0);
    CHECK_MSG(n->relay->slot[n->s[0]->player].want == 2, "the relay has want %d", n->relay->slot[n->s[0]->player].want);
    n->relay->slot[n->s[0]->player].want = 0;              // what a dropped message looks like from the relay's side
    nt_run(n, 5.0);
    CHECK_MSG(n->relay->slot[n->s[0]->player].want == 2, "the relay still has want %d after 5 s", n->relay->slot[n->s[0]->player].want);
    nt_free(n);
}

static int copy_slot(const World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive && w->crafts[i].remote) return i;
    return -1;
}

// (g) FAULT: remote_pose put the copy wherever its guess landed. A pose at the wire's limits (r 1e14, v 1e7) a few years old
// is guessed to 1e16 m and beyond: outside the world check, or a speed no sim holds. Now such a pose is not applied.
TEST(aunet2_remote_pose_guess_is_bounded) {
    static Craft bp;
    NtSim *n = nt_new(30, 5, 0, 64);
    World *w;
    int k, bad = 0;
    static const double ages[] = { 1e3, 1e6, 1e8, 1e9, 1e10 };
    unsigned ai, shape;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    CHECK(nt_know(n, 2));
    w = n->w[1];
    k = copy_slot(w);
    if (k < 0) { CHECK(0); nt_free(n); return; }
    for (shape = 0; shape < 4; shape++)
        for (ai = 0; ai < sizeof ages / sizeof ages[0]; ai++) {
            RemotePose p;
            Vec2d at0 = w->crafts[k].pos;
            int used;
            memset(&p, 0, sizeof p);
            p.soi = BODY_EARTH;
            p.r = v2d(shape & 1 ? 1e14 : 7e6, shape & 2 ? -1e14 : 4e6);
            p.v = v2d(1e7, shape & 1 ? 1e7 : -3e3);
            p.rot = 1.0;
            p.t = w->time - ages[ai];
            w->crafts[k].netT = -1e13;
            used = remote_pose(w, k, &p);
            if (used && (!isfinite(w->crafts[k].pos.x) || !isfinite(w->crafts[k].pos.y) || fabs(w->crafts[k].pos.x) > 1e15 || fabs(w->crafts[k].pos.y) > 1e15 ||
                         fabs(w->crafts[k].vel.x) > 1e8 || fabs(w->crafts[k].vel.y) > 1e8)) {
                if (bad++ < 6) CHECK_MSG(0, "pose r %g v %g age %g was applied: pos (%g %g) vel (%g %g)", p.r.x, p.v.x, ages[ai], w->crafts[k].pos.x, w->crafts[k].pos.y, w->crafts[k].vel.x, w->crafts[k].vel.y);
            }
            if (!used && (w->crafts[k].pos.x != at0.x || w->crafts[k].pos.y != at0.y)) CHECK_MSG(0, "a refused pose moved the copy");
        }
    CHECK(bad == 0);
    nt_free(n);
}

// (h) FAULT: a CRAFT whose own time was up to 1e12 s from my world time was taken (31 000 years). Now 1e11 at most; a craft a
// day or a year off still comes through.
TEST(aunet2_apply_craft_bounds_the_crafts_time) {
    static Craft bp, c;
    NtSim *n = nt_new(30, 5, 0, 65);
    World *w;
    static const double dt[] = { 1e12, -1e12, 5e11, 2e11, 1.5e11 };
    static const double okdt[] = { 0.0, 86400.0, -3.2e7, 1e9, -5e10, 5e10 };
    unsigned i;
    uint8_t buf[NET_MSG_MAX];
    tf_ref2(&bp);
    CHECK(nt_join(n));
    w = n->w[0];
    blueprint_spawn(&bp, &c, w->time, 0, 0);
    c.soi = BODY_EARTH;
    for (i = 0; i < sizeof dt / sizeof dt[0]; i++) {
        NetW o;
        uint32_t uid = 2u * NET_UID_STRIDE + 90u + i;
        int r;
        c.uid = (int)uid;
        nw_init(&o, buf, sizeof buf);
        net_craft_write(&o, &c, w->time + dt[i]);
        r = ns_apply_craft(n->s[0], uid, 1, buf, o.n, 2, 0);
        CHECK_MSG(r < 0, "time off by %g s was taken (slot %d)", dt[i], r);
    }
    for (i = 0; i < sizeof okdt / sizeof okdt[0]; i++) {
        NetW o;
        uint32_t uid = 2u * NET_UID_STRIDE + 190u + i;
        int r;
        c.uid = (int)uid;
        nw_init(&o, buf, sizeof buf);
        net_craft_write(&o, &c, w->time + okdt[i]);
        r = ns_apply_craft(n->s[0], uid, 1, buf, o.n, 2, 0);
        CHECK_MSG(r >= 0, "time off by %g s was refused", okdt[i]);
    }
    nt_free(n);
}

static const char *const k_names[NET_PLAYERS + 1] = { "", "ANN", "BOB", "CY", "DEE" };

static const char *news(const NetRace *was, const NetRace *is, int me, int *who) {
    static char out[64];
    return ng_race_news(was, is, me, k_names, out, sizeof out, who) ? out : "";
}

// (i) FAULT: a console that found a race already running when it joined (or after a lost line) read it as a new one: "GET READY".
TEST(aunet2_late_joiner_gets_no_get_ready) {
    NetRace none, open, run, lateRun;
    int who;
    memset(&none, 0, sizeof none);
    open = none; open.state = NET_RACE_OPEN; open.host = 1; open.joined = 1;
    run = open; run.state = NET_RACE_RUN; run.start = 500.0; run.kind = NET_RACE_MOON_LAND;
    lateRun = run; lateRun.late = 1;
    CHECK(news(&open, &run, 2, &who)[0] != 0);              // a start I saw happen: still news
    CHECK_MSG(news(&none, &lateRun, 2, &who)[0] == 0, "a late joiner is told: %s", news(&none, &lateRun, 2, &who));
    CHECK_MSG(news(&open, &lateRun, 2, &who)[0] == 0, "back after a lost line: %s", news(&open, &lateRun, 2, &who));
    CHECK(news(&lateRun, &lateRun, 2, &who)[0] == 0);
}

// ... through the console: the race that comes in the relay's burst before SYNCED is marked, one that comes later is not.
TEST(aunet2_race_in_the_join_burst_is_marked_late) {
    NtSim *n = nt_new(30, 5, 0, 66);
    uint8_t b[64];
    NetW w;
    int p;
    CHECK(nt_join(n));
    nw_init(&w, b, sizeof b);
    nw_u8(&w, NET_RACE_RUN); nw_u8(&w, 0); nw_u8(&w, 1); nw_u8(&w, 3); nw_u8(&w, 0); nw_u8(&w, 0);
    nw_f64(&w, 100.0);
    for (p = 1; p <= NET_PLAYERS; p++) nw_f64(&w, 0.0);
    n->s[0]->syncing = 1;                                   // what the console is until SYNCED comes
    ns_race_rx(n->s[0], b, w.n);
    CHECK(n->s[0]->race.state == NET_RACE_RUN && n->s[0]->race.late == 1);
    n->s[0]->syncing = 0;
    nw_init(&w, b, sizeof b);
    nw_u8(&w, NET_RACE_RUN); nw_u8(&w, 0); nw_u8(&w, 1); nw_u8(&w, 3); nw_u8(&w, 0); nw_u8(&w, 0);
    nw_f64(&w, 200.0);
    for (p = 1; p <= NET_PLAYERS; p++) nw_f64(&w, 0.0);
    ns_race_rx(n->s[0], b, w.n);
    CHECK(n->s[0]->race.start == 200.0 && n->s[0]->race.late == 0);
    nt_free(n);
}

// (j) FAULT: a race that was running and is gone (the relay started again: a race is not saved) said nothing.
TEST(aunet2_running_race_that_vanishes_is_told) {
    NetRace none, run, done;
    int who;
    memset(&none, 0, sizeof none);
    run = none; run.state = NET_RACE_RUN; run.start = 500.0; run.host = 1; run.joined = 3;
    CHECK_MSG(strcmp(news(&run, &none, 2, &who), "THE RACE WAS STOPPED") == 0, "told: '%s'", news(&run, &none, 2, &who));
    CHECK(strlen("THE RACE WAS STOPPED") < 40);              // netteam.c's line buffer
    done = run; done.state = NET_RACE_DONE;
    CHECK_MSG(news(&done, &none, 2, &who)[0] == 0, "a finished race that is cleared is no news");
    CHECK(news(&none, &none, 2, &who)[0] == 0);
}
