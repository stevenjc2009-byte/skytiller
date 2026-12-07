// test_net_site.c - launch sites in multiplayer (NM_SITE_CLAIM / NM_SITE_RELEASE / NM_SITES / NM_SITE_DENIED):
// one player per site (the joint pad, site 4, takes two), a second claimant is refused, a site is free again when
// its holder leaves or times out, hostile ids and floods change nothing, and a restart gives everybody a place.
// The table is NET_BERTHS bytes: the player id (1..4) who holds the berth, 0 = free. Berths: site 1, 2, 3, then the
// two places of site 4.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_sync_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "sim/launchsite.h"

typedef struct { uint8_t b[NET_BERTHS]; } Table;

static int table(const KitClient *c, Table *t) {
    const KitMsg *m = kc_last(c, NM_SITES);
    if (!m || m->len != NET_BERTHS) return 0;
    memcpy(t->b, m->d, NET_BERTHS);
    return 1;
}

static int is(const KitClient *c, int a, int b, int d, int e, int f) {
    Table t;
    return table(c, &t) && t.b[0] == a && t.b[1] == b && t.b[2] == d && t.b[3] == e && t.b[4] == f;
}

static void claim(KitClient *c, int site) {
    uint8_t b = (uint8_t)site;
    kc_send(c, NM_SITE_CLAIM, &b, 1, 1);
}

static void release(KitClient *c) { kc_send(c, NM_SITE_RELEASE, NULL, 0, 1); }

static int denied(const KitClient *c, int *site, int *holder) {
    const KitMsg *m = kc_last(c, NM_SITE_DENIED);
    if (!m || m->len != 2) return 0;
    *site = m->d[0];
    *holder = m->d[1];
    return 1;
}

static Kit *three(KitClient **a, KitClient **b, KitClient **c) {
    Kit *k = kit_new("", 5);
    *a = rt_join(k, 100, "Ann", 11);
    *b = rt_join(k, 101, "Bob", 12);
    *c = c ? rt_join(k, 102, "Cat", 13) : NULL;
    kit_run(k, 300);
    return k;
}

TEST(site_join_gives_everybody_their_own_site) {
    Kit *k = kit_new("", 5);
    KitClient *p[4];
    int i;
    for (i = 0; i < 4; i++) {
        static const char *nm[4] = { "Ann", "Bob", "Cat", "Dan" };
        p[i] = rt_join(k, (uint64_t)(100 + i), nm[i], (uint32_t)(11 + i));
    }
    kit_run(k, 300);
    for (i = 0; i < 4; i++) {
        CHECK_MSG(is(p[i], 1, 2, 3, 4, 0), "player %d sees another table", i + 1);   // all four see the same one
        CHECK(p[i]->pad == i);                                                       // WELCOME: the pad number = site - 1
    }
    CHECK(kc_last(p[0], NM_SYNCED) != NULL);
    kit_free(k);
}

// A joiner's table arrives with the burst, before SYNCED, and shows the ones already there.
TEST(site_burst_shows_who_holds_what) {
    Kit *k;
    KitClient *a, *b, *c;
    int i, at = -1, sync = -1;
    k = three(&a, &b, &c);
    claim(a, 4);
    kit_run(k, 300);
    c->active = 0;                                         // Cat goes
    rt_leave(k, b);
    kit_run(k, 300);
    b = rt_join(k, 101, "Bob", 12);                        // and Bob comes back, a new connection
    for (i = 0; i < b->nlog && i < KIT_LOG; i++) {
        if (b->log[i].type == NM_SITES && at < 0) at = i;
        if (b->log[i].type == NM_SYNCED) sync = i;
    }
    CHECK_MSG(at >= 0 && sync > at, "SITES at %d, SYNCED at %d", at, sync);
    CHECK(table(b, &(Table){ { 0 } }) && kc_last(b, NM_SITES)->d[3] == 1 && kc_last(b, NM_SITES)->d[1] == 2);   // Ann on the joint pad, Bob on 2 again
    kit_free(k);
}

TEST(site_claim_moves_a_player_to_a_free_site) {
    Kit *k = kit_new("", 5);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    int site, who;
    CHECK(is(a, 1, 2, 0, 0, 0) && is(b, 1, 2, 0, 0, 0));
    claim(a, 3);
    kit_run(k, 300);
    CHECK(is(a, 0, 2, 1, 0, 0) && is(b, 0, 2, 1, 0, 0));          // both are told, site 1 is free now
    CHECK(k->relay->slot[1].pad == 2);                            // the seat's pad number follows (WELCOME, PLAYERS, save)
    CHECK(!denied(a, &site, &who));
    claim(b, 1);                                                  // Bob takes the one Ann left
    kit_run(k, 300);
    CHECK(is(a, 2, 0, 1, 0, 0) && is(b, 2, 0, 1, 0, 0));
    kit_free(k);
}

TEST(site_second_claimant_is_denied_and_nothing_changes) {
    Kit *k = kit_new("", 5);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    int site = 0, who = 0, before = a->cnt[NM_SITES];
    claim(b, 1);                                                  // Ann's
    kit_run(k, 300);
    CHECK(denied(b, &site, &who) && site == 1 && who == 1);       // told which site and who has it
    CHECK(is(a, 1, 2, 0, 0, 0) && is(b, 1, 2, 0, 0, 0));
    CHECK(a->cnt[NM_SITES] == before && a->cnt[NM_SITE_DENIED] == 0);   // nobody else hears of it
    CHECK(k->relay->slot[2].pad == 1);                            // and he keeps his own
    kit_free(k);
}

TEST(site_joint_pad_takes_two_then_denies_a_third) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    int site = 0, who = 0;
    CHECK(is(a, 1, 2, 3, 0, 0));
    claim(a, 4);
    kit_run(k, 300);
    CHECK(is(a, 0, 2, 3, 1, 0));                                  // first space
    claim(b, 4);
    kit_run(k, 300);
    CHECK(is(a, 0, 0, 3, 1, 2) && is(c, 0, 0, 3, 1, 2));          // second space
    claim(c, 4);
    kit_run(k, 300);
    CHECK(denied(c, &site, &who) && site == 4 && who == 1);       // a third one: no
    CHECK(is(a, 0, 0, 3, 1, 2) && is(c, 0, 0, 3, 1, 2));          // Cat keeps site 3
    claim(a, 4);                                                  // claiming what is already mine changes nothing
    kit_run(k, 300);
    CHECK(is(a, 0, 0, 3, 1, 2));
    release(a);
    kit_run(k, 300);
    CHECK(is(b, 0, 0, 3, 0, 2));
    claim(c, 4);                                                  // the freed space is Cat's now
    kit_run(k, 300);
    CHECK(is(a, 0, 0, 0, 3, 2) && is(b, 0, 0, 0, 3, 2) && is(c, 0, 0, 0, 3, 2));
    kit_free(k);
}

TEST(site_release_frees_it_and_only_when_held) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    int before;
    release(b);
    kit_run(k, 300);
    CHECK(is(a, 1, 0, 3, 0, 0) && is(c, 1, 0, 3, 0, 0));
    before = a->cnt[NM_SITES];
    release(b);                                                   // nothing held: nothing sent
    kit_run(k, 300);
    CHECK(a->cnt[NM_SITES] == before);
    claim(b, 2);                                                  // and he can take one again
    kit_run(k, 300);
    CHECK(is(a, 1, 2, 3, 0, 0));
    kit_free(k);
}

TEST(site_holder_leaving_or_timing_out_frees_the_site) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    KitClient *c2;
    rt_leave(k, c);                                               // BYE
    kit_run(k, 300);
    CHECK(is(a, 1, 2, 0, 0, 0) && is(b, 1, 2, 0, 0, 0));
    claim(a, 3);                                                  // free at once for anybody
    kit_run(k, 300);
    CHECK(is(b, 0, 2, 1, 0, 0));
    b->active = 0;                                                // Bob's console goes silent (time out)
    kit_run(k, 5000);
    CHECK(is(a, 0, 2, 1, 0, 0));                                  // still held: the relay waits
    kit_run(k, 60000);
    CHECK_MSG(is(a, 0, 0, 1, 0, 0), "Bob's site not freed");
    c2 = rt_join(k, 103, "Eve", 14);                              // a newcomer: a free place (never Ann's)
    kit_run(k, 300);
    {
        Table t;
        int i, mine = 0, n = 0;
        CHECK(table(c2, &t));
        for (i = 0; i < NET_BERTHS; i++) { n += t.b[i] != 0; mine += t.b[i] == c2->player; }
        CHECK(n == 2 && mine == 1 && t.b[2] == 1);
    }
    kit_free(k);
}

// The one who comes back after a restart / time out gets a free site, never one that is held.
TEST(site_rejoin_takes_a_free_place) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    KitClient *b2;
    int i, n = 0;
    Table t;
    b->active = 0;
    kit_run(k, 65000);
    CHECK(is(a, 1, 0, 3, 0, 0));
    claim(c, 2);                                                  // Cat takes Bob's place while he is away
    kit_run(k, 300);
    CHECK(is(a, 1, 3, 0, 0, 0));
    b2 = rt_join(k, 101, "Bob", 12);                              // the same Bob
    kit_run(k, 300);
    CHECK(b2->player == 2);
    CHECK(table(b2, &t));
    for (i = 0; i < NET_BERTHS; i++) n += t.b[i] == 2;
    CHECK(n == 1 && t.b[0] == 1 && t.b[1] == 3);                  // one place for him, nobody pushed out
    CHECK(b2->pad == k->relay->slot[2].pad && b2->pad < NET_SITES);
    kit_free(k);
}

TEST(site_hostile_ids_and_lengths_change_nothing) {
    KitClient *a, *b;
    Kit *k = kit_new("", 5);
    uint8_t m[8];
    int site = 0, who = 9, i, before;
    static const uint8_t bad[] = { 0, 5, 6, 7, 99, 255 };
    a = rt_join(k, 100, "Ann", 11);
    b = rt_join(k, 101, "Bob", 12);
    before = b->cnt[NM_SITES];
    for (i = 0; i < (int)sizeof bad; i++) {
        kit_run(k, 1200);                                         // one at a time: the rate bucket is not what refuses it
        claim(a, bad[i]);
        kit_run(k, 300);
        CHECK_MSG(denied(a, &site, &who) && site == bad[i] && who == 0, "id %d: site %d holder %d", bad[i], site, who);
        CHECK(is(a, 1, 2, 0, 0, 0) && is(b, 1, 2, 0, 0, 0));
    }
    CHECK(b->cnt[NM_SITES] == before);
    before = a->cnt[NM_SITE_DENIED];
    memset(m, 2, sizeof m);
    kc_send(a, NM_SITE_CLAIM, m, 0, 1);                           // wrong lengths: ignored, not even answered
    kc_send(a, NM_SITE_CLAIM, m, 2, 1);
    kc_send(a, NM_SITE_CLAIM, m, 8, 1);
    kc_send(a, NM_SITE_RELEASE, m, 1, 1);                         // a RELEASE with a body
    kc_send(a, NM_SITE_RELEASE, m, 5, 1);
    kit_run(k, 500);
    CHECK(a->cnt[NM_SITE_DENIED] == before && is(a, 1, 2, 0, 0, 0) && is(b, 1, 2, 0, 0, 0));
    kc_send(a, NM_SITES, m, 5, 1);                                // relay-only messages from a client: ignored
    kc_send(a, NM_SITE_DENIED, m, 2, 1);
    kit_run(k, 500);
    CHECK(is(b, 1, 2, 0, 0, 0));
    kit_free(k);
}

// One a second, four at once: a client that spams can not turn the table into a flood for the others.
TEST(site_claims_are_rate_limited) {
    Kit *k = kit_new("", 5);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    int i, before, ok, denies;
    kit_run(k, 5000);
    before = b->cnt[NM_SITES];
    for (i = 0; i < 100; i++) { claim(a, i % 2 ? 3 : 4); kit_run(k, 10); }   // one second of flipping
    kit_run(k, 500);
    ok = b->cnt[NM_SITES] - before;
    CHECK_MSG(ok >= 4 && ok <= 6, "%d table changes came through in a second", ok);
    kit_run(k, 5000);
    before = a->cnt[NM_SITE_DENIED];
    for (i = 0; i < 100; i++) { claim(a, 0); kit_run(k, 10); }               // hostile ids
    kit_run(k, 500);
    denies = a->cnt[NM_SITE_DENIED] - before;
    CHECK_MSG(denies >= 4 && denies <= 6, "%d answers to a flood of bad ids", denies);
    kit_run(k, 5000);
    claim(a, 1);                                                  // and a quiet claim after it works again
    kit_run(k, 300);
    CHECK(is(b, 1, 2, 0, 0, 0));
    kit_free(k);
}

// A restart (relay_save / relay_load): the table is empty with nobody there, and everybody who comes back gets a
// place of their own; seats keep their pad numbers.
TEST(site_restart_gives_everybody_a_place_again) {
    static uint8_t buf[200000];
    KitClient *a, *b, *c, *a2, *b2, *c2;
    Kit *k = three(&a, &b, &c), *k2 = kit_new("", 9);
    size_t n;
    Table t;
    int i, used = 0;
    claim(c, 4);
    kit_run(k, 300);
    claim(a, 3);
    kit_run(k, 300);
    CHECK(is(b, 0, 2, 1, 3, 0));
    n = relay_save(k->relay, buf, sizeof buf);
    CHECK(n > 0 && relay_load(k2->relay, buf, n) == 0);
    for (i = 0; i < NET_BERTHS; i++) CHECK(k2->relay->berth[i] == 0);       // nobody is here: nobody holds anything
    c2 = rt_join(k2, 202, "Cat", 13);                                       // another order than before
    a2 = rt_join(k2, 200, "Ann", 11);
    b2 = rt_join(k2, 201, "Bob", 12);
    kit_run(k2, 300);
    CHECK(table(a2, &t));
    for (i = 0; i < NET_BERTHS; i++) used += t.b[i] != 0;
    CHECK_MSG(used == 3, "%d places held", used);
    CHECK(t.b[0] == 0 && t.b[1] == b2->player && t.b[2] == a2->player && t.b[3] == c2->player && t.b[4] == 0);   // their saved sites
    CHECK(is(b2, 0, b2->player, a2->player, c2->player, 0) && is(c2, 0, b2->player, a2->player, c2->player, 0));
    kit_free(k);
    kit_free(k2);
}

// Every table the relay sends is the real one: unique holders, only players who are here.
TEST(site_table_never_holds_a_player_twice_or_a_stranger) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    int i, round;
    for (round = 0; round < 40; round++) {
        KitClient *who = round % 3 == 0 ? a : round % 3 == 1 ? b : c;
        Table t;
        int seen[NET_PLAYERS + 1] = { 0 };
        if (round % 7 == 3) release(who); else claim(who, 1 + (round * 5) % 5);
        kit_run(k, 1100);
        CHECK(table(a, &t));
        for (i = 0; i < NET_BERTHS; i++) {
            CHECK(t.b[i] <= NET_PLAYERS);
            if (t.b[i]) CHECK_MSG(++seen[t.b[i]] == 1, "player %d twice (round %d)", t.b[i], round);
            CHECK(t.b[i] == 0 || t.b[i] <= 3);                         // only Ann, Bob, Cat are here
        }
        CHECK(is(b, t.b[0], t.b[1], t.b[2], t.b[3], t.b[4]) && is(c, t.b[0], t.b[1], t.b[2], t.b[3], t.b[4]));
    }
    kit_free(k);
}

// ---- the console's side (net_sync_site.c): three consoles over a made-up network ----

TEST(site_console_sees_its_site_the_holders_and_the_names) {
    NtSim *n = nt_newk(3, 20, 5, 0, 7);
    int slot = -1, k;
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    for (k = 0; k < 3; k++) {
        CHECK_MSG(netsync_site(n->s[k], &slot) == k + 1 && slot == 0, "console %d site %d", k, netsync_site(n->s[k], NULL));
        CHECK(netsync_site_berth(n->s[k]) == k);
        CHECK(netsync_site_holder(n->s[k], 1, 0) == n->s[0]->player);
        CHECK(netsync_site_holder(n->s[k], 4, 0) == 0 && netsync_site_free(n->s[k], 4) == 2);
        CHECK(netsync_site_free(n->s[k], 1) == 0 && netsync_site_free(n->s[k], 0) == 0 && netsync_site_free(n->s[k], 5) == 0);
        CHECK(netsync_site_holder(n->s[k], 9, 0) == 0 && netsync_site_holder(n->s[k], 1, 1) == 0);
    }
    CHECK(strcmp(netsync_site_holder_name(n->s[1], 1, 0), n->s[1]->who[n->s[0]->player].name) == 0);
    CHECK(netsync_site_holder_name(n->s[1], 4, 0)[0] == 0);
    nt_free(n);
}

TEST(site_console_claims_the_joint_pad_and_a_taken_site_is_denied) {
    NtSim *n = nt_newk(3, 20, 5, 0, 8);
    int site = 0, holder = 0, slot = -1;
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    CHECK(netsync_site_claim(n->s[0], 4) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[0], &slot) == 4 && slot == 0 && netsync_site_berth(n->s[0]) == 3);
    CHECK(netsync_site_claim(n->s[1], 4) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[1], &slot) == 4 && slot == 1 && netsync_site_berth(n->s[1]) == 4);
    CHECK(netsync_site_free(n->s[2], 4) == 0 && netsync_site_free(n->s[2], 1) == 1);   // site 1 and 2 are free now: 1 space each
    CHECK(netsync_site_claim(n->s[2], 4) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[2], NULL) == 3);                                 // stays where it was
    CHECK(netsync_site_denied(n->s[2], &site, &holder) == 1 && site == 4 && holder == n->s[0]->player);
    CHECK(netsync_site_denied(n->s[2], &site, &holder) == 0);                // told once
    nt_free(n);
}

TEST(site_console_release_frees_and_bad_asks_are_not_sent) {
    NtSim *n = nt_newk(2, 20, 5, 0, 9);
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    CHECK(netsync_site_claim(n->s[0], 0) == 0 && netsync_site_claim(n->s[0], 5) == 0 && netsync_site_claim(n->s[0], -1) == 0);
    CHECK(netsync_site_release(n->s[0]) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[0], NULL) == 0 && netsync_site_berth(n->s[0]) == -1);
    CHECK(netsync_site_free(n->s[1], 1) == 1);
    CHECK(netsync_site_release(n->s[0]) == 0);                               // holds nothing: nothing to say
    CHECK(netsync_site_claim(n->s[0], 1) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[0], NULL) == 1);
    nt_free(n);
}

TEST(site_console_claims_closer_than_the_rest_time_are_not_sent) {
    NtSim *n = nt_newk(2, 20, 5, 0, 10);
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    CHECK(netsync_site_claim(n->s[0], 4) == 1);
    CHECK(netsync_site_claim(n->s[0], 3) == 0);                              // the same moment
    nt_run(n, 0.5);
    CHECK(netsync_site_claim(n->s[0], 3) == 1);
    nt_run(n, 1.0);
    CHECK(netsync_site(n->s[0], NULL) == 3);
    nt_free(n);
}

TEST(site_console_ignores_a_table_with_a_player_twice_or_a_stranger) {
    NtSim *n = nt_newk(2, 20, 5, 0, 11);
    uint8_t t[NET_BERTHS];
    uint8_t before[NET_BERTHS];
    uint32_t bad;
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    memcpy(before, n->s[0]->site, NET_BERTHS);
    bad = n->s[0]->bad;
    memcpy(t, "\x01\x01\x00\x00\x00", NET_BERTHS);  ns_sites_rx(n->s[0], t, NET_BERTHS);
    memcpy(t, "\x09\x00\x00\x00\x00", NET_BERTHS);  ns_sites_rx(n->s[0], t, NET_BERTHS);
    ns_sites_rx(n->s[0], t, NET_BERTHS - 1);
    CHECK(memcmp(before, n->s[0]->site, NET_BERTHS) == 0 && n->s[0]->bad == bad + 3u);
    ns_site_denied_rx(n->s[0], (const uint8_t *)"\x01", 1);
    ns_site_denied_rx(n->s[0], (const uint8_t *)"\x01\x09", 2);
    CHECK(netsync_site_denied(n->s[0], NULL, NULL) == 0 && n->s[0]->bad == bad + 5u);
    nt_free(n);
}

// RELEASE shares the claim's rate limit (four at once, then one a second): the fifth change inside a moment is dropped.
TEST(site_release_shares_the_rate_limit) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    kit_run(k, 5000);                                      // a full bucket
    claim(a, 4); claim(a, 1); claim(a, 4); claim(a, 1);    // four changes: Ann ends on site 1 again
    release(a);                                            // the fifth: too soon
    kit_run(k, 300);
    CHECK(is(b, 1, 2, 3, 0, 0));
    kit_run(k, 5000);
    release(a);                                            // after a rest it goes through
    kit_run(k, 300);
    CHECK(is(b, 0, 2, 3, 0, 0));
    kit_free(k);
}

// A table that did not fit in a player's queue is sent again when there is room, as the table it is by then.
TEST(site_table_that_did_not_fit_is_sent_again) {
    KitClient *a, *b, *c;
    Kit *k = three(&a, &b, &c);
    NetRelay *r = k->relay;
    uint8_t junk[2] = { 0, 0 };
    int i;
    kit_run(k, 5000);
    for (i = 0; i < 4000 && rl_put(r, 2, NM_SAY, junk, sizeof junk, 1) == 0; i++) {}
    CHECK(i < 4000);                                       // Bob's queue is full
    rl_site_leave(r, 3);                                   // Cat's place is free: the table does not fit for Bob
    CHECK(r->slot[2].lateSites == 1);
    kit_run(k, 8000);
    CHECK(r->slot[2].lateSites == 0);
    CHECK(is(b, 1, 2, 0, 0, 0));
    kit_free(k);
}

// An older relay never sends a table: the console keeps working on its pad number.
TEST(site_console_without_a_table_uses_its_pad_number) {
    NtSim *n = nt_newk(2, 20, 5, 0, 12);
    int k, slot = -1;
    CHECK(nt_join(n));
    nt_run(n, 1.0);
    for (k = 0; k < 2; k++) {
        n->s[k]->siteSeen = 0;                             // as if no table had come
        memset(n->s[k]->site, 0, sizeof n->s[k]->site);
        CHECK(netsync_site_berth(n->s[k]) == n->s[k]->pad);
        CHECK(netsync_site(n->s[k], &slot) == n->s[k]->pad + 1 && slot == 0);
    }
    CHECK(netsync_site_holder(n->s[0], 1, 0) == 0);        // and nobody is named
    nt_free(n);
}

// Claiming the site you already hold is "yours, nothing changes" for every berth - the first one (site 1, berth 0)
// included - never a denial with yourself as the holder. (sabotage: rl_site_of answering 0 for berth 0 sent Ann a DENIED)
TEST(site_claiming_my_own_site_is_never_denied_for_any_berth) {
    Kit *k = kit_new("", 5);
    KitClient *p[4];
    int i, site = 0, who = 0;
    for (i = 0; i < 4; i++) {
        static const char *nm[4] = { "Ann", "Bob", "Cat", "Dan" };
        p[i] = rt_join(k, (uint64_t)(100 + i), nm[i], (uint32_t)(11 + i));
    }
    kit_run(k, 300);
    CHECK(is(p[0], 1, 2, 3, 4, 0));
    for (i = 0; i < 4; i++) {
        claim(p[i], i + 1);
        kit_run(k, 300);
        CHECK_MSG(!denied(p[i], &site, &who), "player %d was denied the site he holds", i + 1);
        CHECK_MSG(p[i]->cnt[NM_SITE_DENIED] == 0, "player %d heard a denial", i + 1);
        CHECK_MSG(is(p[i], 1, 2, 3, 4, 0), "player %d: the table changed", i + 1);
    }
    kit_free(k);
}
