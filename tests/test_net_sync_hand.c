// test_net_sync_hand.c - HAND OVER: who steers a docked ship changes, and no accident leaves it without an owner.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_flight_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"

// Two (or more) consoles; 0 and 1 docked into one ship that console 0 steers. Returns its uid.
static int docked(NtSim *n) {
    static Craft bp;
    int u0, u1, k;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    u0 = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 8e5)].uid;
    u1 = n->w[1]->crafts[nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 8e5)].uid;
    for (k = 2; k < n->nk; k++) nt_orbit(n, k, &bp, BODY_EARTH, 3.4 + k, 8e5);
    CHECK(nt_know(n, n->nk));
    CHECK(nm_dock(n, 1, u0, 0, u1, n->nk - 1));
    nt_run(n, 3.0);
    CHECK(nm_owner(n, u0) == 0 && n->w[0]->active >= 0);
    return u0;
}

static int s_uid, s_to;
static int swapped(NtSim *n) {
    const World *w = n->w[s_to];
    return nm_owner(n, s_uid) == s_to && nt_agree(n) == NULL && w->active >= 0 && w->crafts[w->active].uid == s_uid &&
           netsync_riding(n->s[1 - s_to]) >= 0 && netsync_riding(n->s[s_to]) < 0;
}

TEST(netsync_hand_over_both_ways) {
    static const int net[3][3] = { { 30, 10, 0 }, { 100, 20, 5 }, { 60, 60, 20 } };
    int q, t, seed;
    for (q = 0; q < 3; q++)
        for (seed = 0; seed < 4; seed++) {
            NtSim *n = nt_new(net[q][0], net[q][1], net[q][2], 400u + (unsigned)(q * 8 + seed));
            int parts;
            s_uid = docked(n);
            parts = nt_parts(n->w[0], 2);
            for (t = 0; t < 4; t++) {                          // over and back, twice
                s_to = 1 - t % 2;
                CHECK(netsync_passenger(n->s[1 - s_to]) == s_to + 1 && netsync_passenger(n->s[s_to]) == 0);
                CHECK(netsync_hand_over(n->s[s_to]) == NS_HAND_NOBODY);        // who rides has nothing to hand over
                CHECK(netsync_hand_over(n->s[1 - s_to]) == NS_HAND_OK);
                CHECK_MSG(nt_until(n, 20.0, swapped), "swap %d, net %d: ship of %d, %s", t, q, nm_owner(n, s_uid), nt_agree(n) ? nt_agree(n) : "agree");
                nt_run(n, 4.0);
                CHECK(swapped(n));                             // it stays so
                CHECK(!netsync_hand_failed(n->s[0]) && !netsync_hand_failed(n->s[1]));
                CHECK(nt_parts(n->w[0], 2) == parts && nt_parts(n->w[1], 2) == parts);
            }
            n->w[0]->crafts[n->w[0]->active].throttle = 0.0f;
            CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
            nt_free(n);
        }
}

// The new pilot really steers: he can turn it and take it apart, and the first one rides and can get off.
TEST(netsync_hand_over_new_pilot_steers) {
    NtSim *n = nt_new(40, 10, 0, 440);
    Vec2d v;
    double r0 = 0.0, r1 = 0.0;
    int i, k;
    s_uid = docked(n);
    s_to = 1;
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_OK && nt_until(n, 10.0, swapped));
    nt_rel(n->w[0], s_uid, &v, &r0);
    n->w[1]->crafts[n->w[1]->active].sas = 0;
    n->w[1]->crafts[n->w[1]->active].angv = 0.3;
    nt_run(n, 3.0);
    nt_rel(n->w[0], s_uid, &v, &r1);
    CHECK_MSG(r1 - r0 > 0.2 || r0 - r1 > 0.2, "turned %.2f", r1 - r0);         // seen on the first one's screen
    i = world_find_uid(n->w[0], s_uid);
    CHECK(netsync_request_undock(n->s[0], (uint32_t)s_uid, 0xFFFF));
    for (k = 0; k < 20 && (nt_count(n->w[0], 0) != 1 || nt_count(n->w[1], 0) != 1 || nt_agree(n)); k++) nt_run(n, 1.0);
    CHECK(nt_count(n->w[0], 0) == 1 && nt_count(n->w[1], 0) == 1 && nt_agree(n) == NULL && i >= 0);
    CHECK(nm_mine(n, 0) == s_uid);                             // the ship he built is his again
    CHECK(n->w[0]->active >= 0 && n->w[1]->active >= 0);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// The first pilot loses his connection after the hand over and comes back: the ship stays with the new pilot.
TEST(netsync_hand_over_stays_over) {
    unsigned seed;
    for (seed = 0; seed < 4; seed++) {
        NtSim *n = nt_new(60, 20, 5, 460u + seed);
        s_uid = docked(n);
        s_to = 1;
        CHECK(netsync_hand_over(n->s[0]) == NS_HAND_OK && nt_until(n, 20.0, swapped));
        nt_run(n, 3.0);
        n->cut[0] = 1;
        nt_run(n, 20.0);                                       // long enough for the relay to call him gone
        n->cut[0] = 0;
        nt_run(n, 20.0);
        CHECK_MSG(nm_owner(n, s_uid) == 1, "ship of %d", nm_owner(n, s_uid));
        CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
        CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
        nt_free(n);
    }
}

TEST(netsync_hand_over_not_in_warp) {
    NtSim *n = nt_new(40, 10, 0, 441);
    s_uid = docked(n);
    netsync_want_warp(n->s[0], 6);                             // asked for is enough
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_WARP);
    nt_run(n, 4.0);
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_WARP);
    nt_run(n, 8.0);
    CHECK(nm_owner(n, s_uid) == 0);
    netsync_want_warp(n->s[0], 0);
    nt_run(n, 4.0);
    s_to = 1;
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_OK && nt_until(n, 10.0, swapped));
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// Nobody to hand it to: alone, or the passenger's connection is lost.
TEST(netsync_hand_over_nobody) {
    NtSim *n = nt_new(40, 10, 0, 442);
    s_uid = docked(n);
    n->cut[1] = 1;
    nt_run(n, NT_DROP_S + 5.0);                                           // a rider is missed as soon as a pilot
    CHECK(netsync_passenger(n->s[0]) == 0 && netsync_hand_over(n->s[0]) == NS_HAND_NOBODY);
    CHECK(nm_owner(n, s_uid) >= 0);
    n->cut[1] = 0;
    nt_run(n, 20.0);
    CHECK(netsync_passenger(n->s[0]) == 2);
    netsync_scene(n->s[1], NET_SCENE_BUILD);                   // rides no more: he is in the builder
    nt_run(n, 3.0);
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_NOBODY);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// The relay refuses (the passenger is not there for it): after five seconds the pilot is told, and still steers.
// (A silent line is not "refused": the five seconds wait while it is down, see aunet2_hand_over_stays_locked_while_the_line_is_down.)
TEST(netsync_hand_over_unanswered) {
    NtSim *n = nt_new(40, 10, 0, 443);
    s_uid = docked(n);
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_OK);
    CHECK(netsync_hand_over(n->s[0]) == NS_HAND_WAIT);         // one at a time
    n->relay->slot[2].connected = 0;
    nt_run(n, 7.0);
    CHECK(netsync_hand_failed(n->s[0]) == 1 && netsync_hand_failed(n->s[0]) == 0);
    CHECK(!n->w[0]->crafts[world_find_uid(n->w[0], s_uid)].remote);
    nt_free(n);
}

// A connection is lost at every moment of the swap, on either side or both: one owner afterwards, nothing lost.
TEST(netsync_hand_over_drop) {
    static int got[2];
    int at, who, bad = 0, runs = 0;
    for (who = 1; who <= 3; who++)
        for (at = 0; at < 14; at++) {
            NtSim *n = nt_new(80, 40, 10, 500u + (unsigned)(at * 4 + who));
            const char *why;
            int parts, o;
            s_uid = docked(n);
            parts = nt_parts(n->w[0], 2);
            if (netsync_hand_over(n->s[0]) != NS_HAND_OK) { bad++; printf("  drop who %d at %d: not sent\n", who, at); }
            nt_run(n, at * 0.06);
            n->cut[0] = who & 1;
            n->cut[1] = who >> 1;
            nt_run(n, at & 1 ? 4.0 : 30.0);                    // a hiccup, or long enough to be given up
            n->cut[0] = n->cut[1] = 0;
            nt_run(n, 25.0);
            why = nt_agree(n);
            o = nm_owner(n, s_uid);
            runs++;
            if (o >= 0) got[o]++;
            if (why || o < 0 || nt_count(n->w[0], 2) != 1 || nt_count(n->w[1], 2) != 1 || nt_parts(n->w[0], 2) != parts ||
                nt_parts(n->w[1], 2) != parts || n->badWorld) {
                bad++;
                printf("  drop who %d at %d: owner %d, %s, parts %d/%d of %d, bad %s\n", who, at, o, why ? why : "agree",
                       nt_parts(n->w[0], 2), nt_parts(n->w[1], 2), parts, n->badWorld ? n->badWhy : "-");
            } else {                                           // and whoever has it can hand it over again
                n->w[o]->active = world_find_uid(n->w[o], s_uid);
                netsync_fly(n->s[o], n->w[o]->active);
                nt_run(n, 3.0);
                s_to = 1 - o;
                if (netsync_hand_over(n->s[o]) != NS_HAND_OK || !nt_until(n, 20.0, swapped)) {
                    bad++;
                    printf("  drop who %d at %d: console %d can not hand it over any more\n", who, at, o);
                }
            }
            nt_free(n);
        }
    printf("  drop while handing over: %d runs, %d wrong, it ended with the first %d times, with the second %d times\n", runs, bad, got[0], got[1]);
    CHECK(bad == 0);
    CHECK(got[0] > 0 && got[1] > 0);                           // both really happened
}

// The pilot's console, the passenger's or the relay stops for good in the middle: the ship has an owner.
TEST(netsync_hand_over_dies) {
    int at, who, bad = 0;
    for (who = 0; who < 2; who++)
        for (at = 0; at < 10; at++) {
            NtSim *n = nt_newk(3, 80, 40, 5, 600u + (unsigned)(at * 2 + who));
            int o;
            s_uid = docked(n);
            if (netsync_hand_over(n->s[0]) != NS_HAND_OK) bad++;
            nt_run(n, at * 0.08);
            n->frozen[who] = 1;
            nt_run(n, NT_DROP_S + 15.0);
            o = nm_owner(n, s_uid);
            if (o < 0 || nt_agree(n) || n->badWorld) {
                bad++;
                printf("  dies %d at %d: owner %d, %s\n", who, at, o, nt_agree(n) ? nt_agree(n) : "agree");
            }
            nt_free(n);
        }
    for (at = 0; at < 8; at++) {                               // the relay starts again on an old save
        static uint8_t save[1 << 18];
        NtSim *n = nt_new(80, 40, 5, 640u + (unsigned)at);
        size_t len;
        int t;
        s_uid = docked(n);
        len = relay_save(n->relay, save, sizeof save);
        CHECK(len > 0);
        if (netsync_hand_over(n->s[0]) != NS_HAND_OK) bad++;
        nt_run(n, at * 0.1);
        nt_restart(n, save, len);
        nt_run(n, 40.0);
        for (t = 0; t < 20 && nt_agree(n); t++) nt_run(n, 1.0);
        if (nm_owner(n, s_uid) < 0 || nt_agree(n) || n->badWorld) {
            bad++;
            printf("  relay again at %d: owner %d, %s\n", at, nm_owner(n, s_uid), nt_agree(n) ? nt_agree(n) : "agree");
        }
        nt_free(n);
    }
    CHECK_MSG(bad == 0, "%d", bad);
}
