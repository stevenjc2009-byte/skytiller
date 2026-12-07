// test_net_sync_four.c - four consoles: join, leave, crash, rejoin, docking in company, warp together, messages.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "test_flight_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"

static void flying(NtSim *n, Craft *bp, int u[4]) {
    int k;
    for (k = 0; k < 4; k++) u[k] = n->w[k]->crafts[nt_orbit(n, k, bp, BODY_EARTH, 0.4 + 0.5 * k, 3e5)].uid;
    CHECK(nt_know(n, 4));
}

// All four see all four crafts where they are.
TEST(netsync_four_see_each_other) {
    static const int net[3][3] = { { 30, 10, 0 }, { 80, 30, 5 }, { 100, 60, 15 } };
    static Craft bp;
    static NtPath h[4];
    int q, k, p;
    nm_ship(&bp, 1);
    for (q = 0; q < 3; q++) {
        NtSim *n = nt_newk(4, net[q][0], net[q][1], net[q][2], 300u + (unsigned)q);
        int u[4], used = 0, f, seen = 0;
        double worst = 0.0;
        memset(h, 0, sizeof h);
        CHECK(nt_join(n));
        for (k = 0; k < 4; k++) {
            NetStatus st;
            netsync_status(n->s[k], &st);
            CHECK(st.player == k + 1 && st.pad >= 0 && st.pad < 4);
            used |= 1 << st.pad;
            for (p = 1; p <= 4; p++) CHECK(st.who[p].connected && strcmp(st.who[p].name, p == 1 ? "ANN" : p == 2 ? "BOB" : p == 3 ? "CY" : "DEE") == 0);
        }
        CHECK(used == 15);                                     // four pads, one each
        flying(n, &bp, u);
        for (k = 0; k < 4; k++) {                              // all burn
            world_stage(n->w[k]);
            n->w[k]->crafts[n->w[k]->active].throttle = 0.4f + 0.2f * (float)k;
        }
        for (f = 0; f < 600; f++) {
            nt_frame(n);
            for (p = 0; p < 4; p++) nt_note(&h[p], n->w[p], u[p]);
            for (k = 0; k < 4 && f > 60; k++)
                for (p = 0; p < 4; p++) {
                    Vec2d a, b;
                    double ra, rb, d;
                    if (p == k || !nt_rel(n->w[k], u[p], &a, &ra) || !nt_at(&h[p], n->w[k]->time, &b, &rb)) continue;
                    d = v2d_len(v2d_sub(a, b));
                    if (d > worst) worst = d;
                    seen++;
                }
        }
        printf("  four players %d+%d ms, %d %% lost: a copy is at most %.1f m off\n", net[q][0], net[q][1], net[q][2], worst);
        CHECK_MSG(worst < 30.0, "%.1f m", worst);
        CHECK_MSG(seen > 3000, "%d", seen);
        CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
        CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
        nt_free(n);
    }
}

// Consoles drop out and come back in any order; in the end everybody has every craft and each has one owner.
TEST(netsync_four_drop_and_return) {
    static Craft bp;
    unsigned seed;
    int k, t, bad = 0;
    nm_ship(&bp, 1);
    for (seed = 0; seed < 8; seed++) {
        NtSim *n = nt_newk(4, 60, 30, 8, 340u + seed);
        int u[4];
        CHECK(nt_join(n));
        flying(n, &bp, u);
        for (t = 0; t < 8; t++) {
            k = (int)(nt_rand(n) % 4u);
            n->cut[k] ^= 1;
            nt_run(n, 4.0 + (double)(nt_rand(n) % 12u));
        }
        for (k = 0; k < 4; k++) n->cut[k] = 0;
        nt_run(n, 30.0);
        for (t = 0; t < 20 && nt_agree(n); t++) nt_run(n, 1.0);
        if (nt_agree(n) || nt_count(n->w[0], 2) != 4 || n->badWorld) {
            bad++;
            printf("  seed %u: %s, %d crafts, %s\n", seed, nt_agree(n) ? nt_agree(n) : "agree", nt_count(n->w[0], 2), n->badWorld ? n->badWhy : "-");
        }
        for (k = 0; k < 4; k++) bad += nm_owner(n, u[k]) != k;         // each has his own again
        nt_free(n);
    }
    CHECK_MSG(bad == 0, "%d", bad);
}

// A console that starts again from nothing gets its ships back: what it makes next must not get their uids again.
TEST(netsync_four_restart_new_uids) {
    static Craft bp;
    unsigned seed;
    int i, j, k, own, bad = 0;
    nm_ship(&bp, 1);
    for (seed = 0; seed < 6; seed++) {
        NtSim *n = nt_newk(4, 50, 20, 5, 370u + seed);
        World *w = n->w[2];
        int u[4];
        own = 1 + (int)(seed % 3u);                            // CY leaves one, two or three ships behind
        CHECK(nt_join(n));
        flying(n, &bp, u);
        for (k = 1; k < own; k++) nt_orbit(n, 2, &bp, BODY_EARTH, 2.0 + 0.5 * k, 3e5);
        nt_run(n, 6.0);
        n->frozen[2] = 1;
        nt_run(n, 20.0);
        netsync_free(n->s[2]);
        world_init(w);
        w->active = -1;
        n->s[2] = netsync_new("CY", "", 1002);
        netsync_attach(n->s[2], w);
        netsync_scene(n->s[2], NET_SCENE_FLY);
        n->frozen[2] = 0;
        nt_run(n, 15.0);
        CHECK_MSG(nt_count(w, 0) == own, "%d of %d back", nt_count(w, 0), own);
        for (k = 0; k < 2; k++) nt_orbit(n, 2, &bp, BODY_EARTH, 4.0 + 0.5 * k, 3e5);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            for (j = i + 1; j < WORLD_MAX_CRAFTS; j++)
                bad += w->crafts[i].alive && w->crafts[j].alive && w->crafts[i].uid == w->crafts[j].uid;
        nt_run(n, 8.0);
        CHECK_MSG(nt_agree(n) == NULL && nt_count(n->w[0], 2) == 5 + own, "%s, %d crafts", nt_agree(n) ? nt_agree(n) : "agree", nt_count(n->w[0], 2));
        CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
        nt_free(n);
    }
    CHECK_MSG(bad == 0, "%d pairs with one uid", bad);
}

// One switches off and starts again from nothing; one leaves for good.
TEST(netsync_four_restart_and_leave) {
    static Craft bp;
    NtSim *n = nt_newk(4, 50, 20, 3, 355);
    int u[4], k, j;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    flying(n, &bp, u);
    n->frozen[2] = 1;                                          // CY's console dies
    nt_run(n, NT_DROP_S + 10.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK(nm_owner(n, u[2]) >= 0);                             // somebody looks after his ship
    netsync_free(n->s[2]);
    world_init(n->w[2]);
    n->w[2]->active = -1;
    n->s[2] = netsync_new("CY", "", 1002);
    netsync_attach(n->s[2], n->w[2]);
    netsync_scene(n->s[2], NET_SCENE_FLY);
    n->frozen[2] = 0;
    nt_run(n, 15.0);
    CHECK(netsync_ready(n->s[2]) && nt_count(n->w[2], 2) == 4);
    CHECK_MSG(nm_owner(n, u[2]) == 2, "his ship is console %d's", nm_owner(n, u[2]));
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    k = n->relay != NULL;
    (void)k;
    n->frozen[3] = 1;                                          // DEE never comes back
    nt_run(n, NT_DROP_S + 10.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    j = world_find_uid(n->w[0], u[3]);
    CHECK(j >= 0 && nm_owner(n, u[3]) >= 0 && nm_owner(n, u[3]) < 3);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// A hub with two ports: two others dock to it, all ride in one ship, each gets off again.
TEST(netsync_four_dock_three_ships) {
    static Craft hub, bp;
    unsigned seed;
    int done = 0;
    nm_ship(&hub, 2);
    nm_ship(&bp, 1);
    for (seed = 0; seed < 4; seed++) {
        NtSim *n = nt_newk(4, 50, 20, seed & 1 ? 8 : 0, 370u + seed);
        int u[4], k, i, parts, before;
        CHECK(nt_join(n));
        u[0] = n->w[0]->crafts[nt_orbit(n, 0, &hub, BODY_EARTH, 0.4, 3e5)].uid;
        for (k = 1; k < 4; k++) u[k] = n->w[k]->crafts[nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + 0.5 * k, 3e5)].uid;
        CHECK(nt_know(n, 4));
        parts = nt_parts(n->w[0], 2);
        CHECK(nm_dock(n, 1, u[0], 0, u[1], 3));
        CHECK(nm_dock(n, 2, u[0], 1, u[2], 2));
        nt_run(n, 3.0);
        CHECK(nm_owner(n, u[0]) == 0);
        CHECK(netsync_riding(n->s[1]) >= 0 && netsync_riding(n->s[2]) >= 0 && netsync_riding(n->s[0]) < 0 && netsync_riding(n->s[3]) < 0);
        CHECK(netsync_passenger(n->s[0]) == 2 && netsync_passenger(n->s[3]) == 0);
        // who has nothing in it can not take it apart
        i = world_find_uid(n->w[3], u[0]);
        before = nt_count(n->w[0], 2);
        CHECK(i >= 0 && netsync_request_undock(n->s[3], (uint32_t)u[0], 0xFFFF));
        nt_run(n, 6.0);
        CHECK(nt_count(n->w[0], 2) == before);
        netsync_request_undock(n->s[2], (uint32_t)u[0], 0xFFFF);              // CY gets off, BOB stays
        for (k = 0; k < 20 && (nt_count(n->w[3], 2) != 3 || nt_agree(n)); k++) nt_run(n, 1.0);
        CHECK(nt_count(n->w[3], 2) == 3 && netsync_riding(n->s[2]) < 0 && netsync_riding(n->s[1]) >= 0);
        CHECK(nm_mine(n, 2) > 0 && n->w[2]->active >= 0 && !n->w[2]->crafts[n->w[2]->active].remote);
        netsync_request_undock(n->s[1], (uint32_t)u[0], 0xFFFF);
        for (k = 0; k < 20 && (nt_count(n->w[3], 2) != 4 || nt_agree(n)); k++) nt_run(n, 1.0);
        CHECK_MSG(nt_count(n->w[3], 2) == 4 && nt_agree(n) == NULL, "%s", nt_agree(n));
        for (k = 0; k < 4; k++) {
            CHECK(nt_count(n->w[k], 0) == 1);
            CHECK_MSG(nt_parts(n->w[k], 2) == parts, "%d of %d parts", nt_parts(n->w[k], 2), parts);
        }
        CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
        done++;
        nt_free(n);
    }
    CHECK(done == 4);
}

// Three fly, one builds: what is asked, by whom, and that the same level from all three starts the warp.
TEST(netsync_four_warp_together) {
    static Craft bp;
    NtSim *n = nt_newk(4, 40, 10, 0, 380);
    int k, who = 0;
    NetStatus st;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    for (k = 0; k < 3; k++) nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + 0.5 * k, 8e5);
    netsync_scene(n->s[3], NET_SCENE_BUILD);
    nt_run(n, 4.0);
    CHECK(netsync_warp_asked(n->s[0], &who) == 0 && who == 0);
    netsync_want_warp(n->s[1], 6);
    nt_run(n, 1.0);
    CHECK(netsync_warp_asked(n->s[0], &who) == 6 && who == 2);
    CHECK(netsync_warp_asked(n->s[1], &who) == 0);             // he asked it himself
    netsync_want_warp(n->s[2], 7);
    nt_run(n, 1.0);
    CHECK(netsync_warp_asked(n->s[0], &who) == 7 && who == 3); // the highest
    CHECK(netsync_warp_asked(n->s[1], &who) == 7 && who == 3);
    CHECK(netsync_warp_asked(n->s[2], &who) == 0);             // more than the others: they are not asking him for less
    netsync_status(n->s[0], &st);
    CHECK(st.warpNow == 0 && st.warpHeldBy == 0 && st.who[2].want == 6 && st.who[4].want == 255);
    netsync_want_warp(n->s[0], 6);                             // YES: slowest wins, so 6
    nt_run(n, 2.0);
    for (k = 0; k < 4; k++) {
        netsync_status(n->s[k], &st);
        CHECK(st.warpNow == 6 && st.warpHeldBy == (k == 2));      // whoever wants more is told who does not
    }
    for (k = 0; k < 3; k++) CHECK(n->w[k]->warpIndex == 6);
    netsync_want_warp(n->s[0], 0);                             // one wants out: all are at 1x
    nt_run(n, 3.0);
    for (k = 0; k < 3; k++) CHECK(n->w[k]->warpIndex == 0);
    CHECK(netsync_warp_asked(n->s[0], &who) == 7 && who == 3);
    n->cut[1] = n->cut[2] = 1;                                 // lost connections ask for nothing
    nt_run(n, NT_DROP_S + 5.0);
    CHECK(netsync_warp_asked(n->s[0], &who) == 0);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

TEST(netsync_four_say) {
    NtSim *n = nt_newk(4, 40, 20, 10, 390);
    int k, i, from, what, sent = 0, got[4] = { 0, 0, 0, 0 };
    CHECK(nt_join(n));
    CHECK(!netsync_say(n->s[0], -1) && !netsync_say(n->s[0], NET_SAY_COUNT));
    CHECK(netsync_say(n->s[2], NET_SAY_LAUNCHING));
    CHECK(!netsync_say(n->s[2], NET_SAY_NICE));                // two seconds of rest
    nt_run(n, 4.0);
    for (k = 0; k < 4; k++) {
        if (k == 2) CHECK(!netsync_said(n->s[k], &from, &what));
        else CHECK(netsync_said(n->s[k], &from, &what) && from == 3 && what == NET_SAY_LAUNCHING && !netsync_said(n->s[k], &from, &what));
    }
    for (i = 0; i < 600; i++) {                                // ten seconds with the finger on it
        sent += netsync_say(n->s[1], NET_SAY_WAIT);
        nt_frame(n);
        while (netsync_said(n->s[0], &from, &what)) got[0]++;
    }
    nt_run(n, 4.0);
    while (netsync_said(n->s[0], &from, &what)) got[0]++;
    CHECK_MSG(sent >= 4 && sent <= 6 && got[0] == sent, "%d sent, %d came", sent, got[0]);
    for (i = 0; i < 40; i++) { netsync_say(n->s[1], i % NET_SAY_COUNT); nt_run(n, 2.1); }      // nobody reads them: the newest stay
    for (i = 0; netsync_said(n->s[3], &from, &what); i++) {}
    CHECK(i == NS_SAID && what == 39 % NET_SAY_COUNT);
    CHECK(!netsync_say(netsync_new("X", "", 5), 0));           // not joined
    nt_free(n);
}

// A refusal says which version the other side has; one from before that was told (1 byte) is version 1.
TEST(netsync_four_refused_by_version) {
    uint8_t b[2] = { NET_REFUSE_VERSION, NET_PROTO_VER + 1 };
    NetStatus st;
    int n;
    for (n = 0; n <= 2; n++) {
        NetSync *s = netsync_new("X", "", 5);
        ns_dispatch(s, NM_REFUSE, b, (size_t)n);
        netsync_status(s, &st);
        CHECK((st.state == NS_REFUSED) == (n > 0));
        if (n) CHECK(st.refuse == NET_REFUSE_VERSION && st.refuseVer == (n == 2 ? NET_PROTO_VER + 1 : 1));
        netsync_free(s);
    }
}

// Random bytes as messages of the relay: the console stands, and what the game reads from it stays in range.
TEST(netsync_four_fuzz_client) {
    static const uint8_t type[8] = { NM_PLAYERS, NM_CLOCK, NM_REFUSE, NM_SAY, NM_RACE, NM_UNDOCK, NM_OWN, NM_WELCOME };
    static const uint8_t len[8] = { 57, 18, 2, 2, 46, 7, 5, 18 };
    static Craft bp;
    NtSim *n = nt_newk(2, 20, 5, 0, 395);
    int t, i, bad = 0, took[8] = { 0 };
    long ref;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_run(n, 3.0);
    for (t = 0; t < 20000; t++) {
        uint8_t b[96];
        NetStatus st;
        int q = (int)(nt_rand(n) % 8u), who, from, what;
        size_t sz = nt_rand(n) % 4u ? len[q] : nt_rand(n) % 96u;
        const NetRace *r;
        for (i = 0; i < 96; i++) b[i] = (uint8_t)(nt_rand(n) >> 3);
        if (type[q] == NM_RACE && nt_rand(n) % 2u) { b[0] %= 4; b[1] %= 4; b[2] %= 5; b[3] %= 16; b[4] %= 16; b[5] %= 5; memset(b + 6, 0, 40); }
        if (type[q] == NM_SAY && nt_rand(n) % 2u) { b[0] %= 6; b[1] %= NET_SAY_COUNT + 2; }
        if (type[q] == NM_PLAYERS && nt_rand(n) % 2u) { b[0] %= 3; b[1] %= 6; b[2] %= 13; b[5 + b[2]] %= 5; }
        if (type[q] == NM_CLOCK && nt_rand(n) % 2u) { memset(b + 4, 0, 8); b[12] %= 8; b[13] %= 5; for (i = 14; i < 18; i++) b[i] %= 9; }
        CHECK(n->s[0]->state == NS_ON);                        // or nothing below would be read at all
        ref = (long)n->s[0]->bad;
        ns_dispatch(n->s[0], type[q], b, sz);
        took[q] += (long)n->s[0]->bad == ref;
        if (type[q] == NM_SAY && sz == 2) CHECK(((long)n->s[0]->bad > ref) == (b[0] < 1 || b[0] > NET_PLAYERS || b[1] >= NET_SAY_COUNT));
        netsync_status(n->s[0], &st);
        r = netsync_race(n->s[0]);
        bad += st.player < 0 || st.player > NET_PLAYERS || st.pad < 0 || st.pad >= NET_PLAYERS || st.warpHeldBy < 0 || st.warpHeldBy > NET_PLAYERS;
        bad += r->state > NET_RACE_DONE || r->kind >= NET_RACE_KINDS || r->host > NET_PLAYERS || r->winner > NET_PLAYERS;
        for (i = 1; i <= NET_PLAYERS; i++) bad += !(r->finish[i] >= 0.0) || strlen(st.who[i].name) >= NET_NAME_LEN || st.who[i].pad >= NET_PLAYERS;
        bad += netsync_warp_asked(n->s[0], &who) >= world_warp_count || who < 0 || who > NET_PLAYERS;
        while (netsync_said(n->s[0], &from, &what)) bad += from < 1 || from > NET_PLAYERS || what < 0 || what >= NET_SAY_COUNT;
        if (t % 10 == 0) nt_frame(n);
    }
    printf("  fuzz: PLAYERS %d CLOCK %d SAY %d RACE %d taken as good\n", took[0], took[1], took[3], took[4]);
    CHECK(took[0] > 100 && took[1] > 100 && took[3] > 100 && took[4] > 100);                     // good ones came through too: the rest was read
    CHECK_MSG(bad == 0, "%d", bad);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}
