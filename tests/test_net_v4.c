// test_net_v4.c - the NET_PROTO_VER 4 messages (2026-12-07): typed team messages (NM_SAYTEXT), marks that stay
// until their owner clears them or leaves (NM_MARK + NM_MARKCLR), KEEP asked of another console (NM_KEEP), and
// the keepalive around the blocking keyboard.
#include <math.h>
#include <string.h>
#include "t.h"
#include "net/net_craft.h"
#include "net/net_relay_int.h"
#include "net/net_sync_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "test_net_meet_util.h"
#include "sim/bodies.h"
#include "sim/debris_class.h"
#include "sim/remote.h"

static size_t saytext(uint8_t *b, const char *t, int len) {
    b[0] = (uint8_t)len;
    memcpy(b + 1, t, (size_t)len);
    return 1 + (size_t)len;
}

static int all_said(NtSim *n, int k, int from, const char *want) {
    char got[NET_SAYTEXT_LEN + 1];
    int f, hit = 0;
    while (netsync_said_text(n->s[k], &f, got)) hit |= f == from && strcmp(got, want) == 0;
    return hit;
}

// ---- NM_SAYTEXT ----------------------------------------------------------------------------------------

TEST(net4_saytext_reaches_the_team_cleaned) {
    NtSim *n = nt_newk(3, 40, 10, 0, 901);
    char got[NET_SAYTEXT_LEN + 1];
    int from;
    CHECK(netsync_say_text(n->s[0], "hello") == 0);                       // not joined yet
    CHECK(nt_join(n));
    CHECK(netsync_say_text(n->s[0], "   ") == 0);                         // nothing left to send
    CHECK(netsync_say_text(n->s[0], "  meet  at the moon please, thank you all") == 1);
    nt_run(n, 1.0);
    CHECK(netsync_said_text(n->s[0], &from, got) == 0);                    // not back to the sender
    CHECK(all_said(n, 1, 1, "MEET AT THE MOON PLEASE,"));                // capitals, one space, 24 letters
    CHECK(all_said(n, 2, 1, "MEET AT THE MOON PLEASE,"));
    CHECK(netsync_say_text(n->s[0], "again") == 0);                       // the 2 s rest of the quick messages
    CHECK(netsync_say(n->s[0], NET_SAY_YES) == 0);                        // ... shared with them
    nt_run(n, 1.5);
    CHECK(netsync_say_text(n->s[1], "ok") == 1);
    nt_run(n, 1.0);
    CHECK(all_said(n, 0, 2, "OK") && all_said(n, 2, 2, "OK"));
    nt_free(n);
}

// What the relay passes on: 1..24 printable letters, exactly; one a second, three at once, the same bucket as SAY.
TEST(net4_saytext_relay_checks_and_rate) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    uint8_t m[64];
    const KitMsg *got;
    int i, before;
    CHECK(a->player == 1 && b->player == 2);
    kc_send(a, NM_SAYTEXT, m, saytext(m, "HI BOB", 6), 1);
    kit_run(k, 300);
    got = kc_last(b, NM_SAYTEXT);
    CHECK(got && got->len == 8 && got->d[0] == 1 && got->d[1] == 6 && memcmp(got->d + 2, "HI BOB", 6) == 0);
    CHECK(a->cnt[NM_SAYTEXT] == 0);
    kit_run(k, 4000);
    before = b->cnt[NM_SAYTEXT];
    kc_send(a, NM_SAYTEXT, m, saytext(m, "", 0), 1);                                   // empty
    kc_send(a, NM_SAYTEXT, m, saytext(m, "ABCDEFGHIJKLMNOPQRSTUVWXY", 25), 1);         // 25 letters
    kc_send(a, NM_SAYTEXT, m, saytext(m, "HI", 2) - 1, 1);                             // short
    kc_send(a, NM_SAYTEXT, m, saytext(m, "HI", 2) + 1, 1);                             // long
    kc_send(a, NM_SAYTEXT, m, saytext(m, "H\x07I", 3), 1);                             // not printable
    kc_send(a, NM_SAYTEXT, m, saytext(m, "H\x7fI", 3), 1);
    kc_send(a, NM_SAYTEXT, m, saytext(m, "H\xc3I", 3), 1);
    kit_run(k, 500);
    CHECK_MSG(b->cnt[NM_SAYTEXT] == before, "%d bad ones came through", b->cnt[NM_SAYTEXT] - before);
    kit_run(k, 4000);
    before = b->cnt[NM_SAYTEXT];
    for (i = 0; i < 100; i++) { kc_send(a, NM_SAYTEXT, m, saytext(m, "SPAM", 4), 1); kit_run(k, 100); }   // 10 s
    CHECK_MSG(b->cnt[NM_SAYTEXT] - before >= 9 && b->cnt[NM_SAYTEXT] - before <= 14, "%d came through", b->cnt[NM_SAYTEXT] - before);
    kit_run(k, 4000);                                                                  // the bucket is full again
    before = b->cnt[NM_SAYTEXT];
    m[0] = NET_SAY_YES;
    for (i = 0; i < 3; i++) kc_send(a, NM_SAY, m, 1, 1);                               // three quick messages ...
    kc_send(a, NM_SAYTEXT, m, saytext(m, "MORE", 4), 1);                               // ... empty the same bucket
    kit_run(k, 500);
    CHECK_MSG(b->cnt[NM_SAYTEXT] == before && b->cnt[NM_SAY] >= 3, "text %d say %d", b->cnt[NM_SAYTEXT] - before, b->cnt[NM_SAY]);
    kit_free(k);
}

// What a console takes from the relay (or anyone pretending to be it) is cleaned again before it is shown.
TEST(net4_saytext_hostile_bytes_are_cleaned_on_receipt) {
    NtSim *n = nt_newk(2, 20, 0, 0, 902);
    uint8_t b[64];
    char got[NET_SAYTEXT_LEN + 1];
    int from;
    uint32_t bad;
    CHECK(nt_join(n));
    b[0] = 2; b[1] = 11; memcpy(b + 2, "hi\x01  \xffthere", 11);
    ns_dispatch(n->s[0], NM_SAYTEXT, b, 13);
    CHECK(netsync_said_text(n->s[0], &from, got) && from == 2 && strcmp(got, "HI THERE") == 0);
    bad = n->s[0]->bad;
    b[0] = 2; b[1] = 3; memcpy(b + 2, "   ", 3);  ns_dispatch(n->s[0], NM_SAYTEXT, b, 5);   // nothing left
    b[0] = 0; b[1] = 2; memcpy(b + 2, "HI", 2);   ns_dispatch(n->s[0], NM_SAYTEXT, b, 4);   // from nobody
    b[0] = 5;                                     ns_dispatch(n->s[0], NM_SAYTEXT, b, 4);
    b[0] = 2; b[1] = 3;                           ns_dispatch(n->s[0], NM_SAYTEXT, b, 4);   // length lies
    b[0] = 2; b[1] = 25; memset(b + 2, 'A', 25);  ns_dispatch(n->s[0], NM_SAYTEXT, b, 27);  // too long
    CHECK(netsync_said_text(n->s[0], &from, got) == 0);
    CHECK_MSG(n->s[0]->bad == bad + 5, "bad %u", (unsigned)(n->s[0]->bad - bad));
    netsync_attach(n->s[0], NULL);                                         // in the menus: still shown, no resync
    n->s[0]->needSync = 0;
    b[0] = 2; b[1] = 2; memcpy(b + 2, "GO", 2);   ns_dispatch(n->s[0], NM_SAYTEXT, b, 4);
    CHECK(netsync_said_text(n->s[0], &from, got) && strcmp(got, "GO") == 0 && !n->s[0]->needSync);
    nt_free(n);
}

// ---- marks that stay -----------------------------------------------------------------------------------

static int shows(NtSim *n, int k, int player) { NetMark m; return netsync_mark_get(n->s[k], player, &m, NULL); }

TEST(net4_mark_stays_until_its_owner_clears_it) {
    NtSim *n = nt_newk(3, 40, 10, 3, 903);
    NetMark a = { BODY_EARTH, 0, 7.0e6, 0.0 };
    int k;
    CHECK(nt_join(n));
    CHECK(netsync_mark_clear(n->s[0]) == 0);                                 // nothing to clear
    CHECK(netsync_mark(n->s[0], &a));
    nt_run(n, 20.0);                                                         // long past the old 6 s
    for (k = 0; k < 3; k++) CHECK_MSG(shows(n, k, 1), "console %d lost it", k);
    CHECK(netsync_mark_clear(n->s[1]) == 0);                                 // not his to clear
    CHECK(netsync_mark_clear(n->s[0]) == 1);
    CHECK(!shows(n, 0, 1));
    nt_run(n, 1.5);
    for (k = 0; k < 3; k++) CHECK_MSG(!shows(n, k, 1), "console %d still shows it", k);
    CHECK(netsync_mark_clear(n->s[0]) == 0);
    CHECK(netsync_mark(n->s[0], &a));                                        // and a new one is shown again
    nt_run(n, 1.0);
    CHECK(shows(n, 1, 1) && shows(n, 2, 1));
    nt_free(n);
}

TEST(net4_mark_goes_when_its_owner_leaves) {
    NtSim *n = nt_newk(3, 40, 10, 0, 904);
    NetMark a = { BODY_MOON, 0, 2.0e6, 1.0e5 };
    NetStatus st;
    CHECK(nt_join(n));
    CHECK(netsync_mark(n->s[1], &a));
    nt_run(n, 1.0);
    CHECK(shows(n, 0, 2) && shows(n, 2, 2));
    n->frozen[1] = 1;                                                        // gone without a word (no BYE)
    nt_run(n, RL_IDLE_MS / 1000.0 + 3.0);                                   // nothing flown: the lobby patience
    netsync_status(n->s[0], &st);
    CHECK(!st.who[2].connected);
    CHECK_MSG(!shows(n, 0, 2) && !shows(n, 2, 2), "shown %d %d", shows(n, 0, 2), shows(n, 2, 2));
    nt_free(n);
}

static int third_ready(NtSim *n) { return netsync_ready(n->s[2]); }

// Somebody who joins later is shown the marks there are (and the relay never had a cleared one to give).
TEST(net4_mark_is_given_to_a_late_joiner) {
    NtSim *n = nt_newk(3, 40, 10, 3, 905);
    NetMark a = { BODY_EARTH, 0, 7.0e6, 0.0 }, b = { BODY_MOON, 0, 2.0e6, 0.0 }, got;
    n->frozen[2] = 1;                                                        // console 2 is not switched on yet
    n->nk = 2;
    CHECK(nt_join(n));
    CHECK(netsync_mark(n->s[0], &a));
    CHECK(netsync_mark(n->s[1], &b));
    nt_run(n, 1.2);
    CHECK(netsync_mark_clear(n->s[1]));
    nt_run(n, 1.0);
    n->nk = 3;
    n->frozen[2] = 0;
    CHECK(nt_until(n, 30.0, third_ready));
    nt_run(n, 2.0);
    CHECK_MSG(netsync_mark_get(n->s[2], 1, &got, NULL) && got.body == a.body && got.x == a.x,
              "the joiner does not see Ann's mark");
    CHECK(!shows(n, 2, 2));
    nt_free(n);
}

// The relay passes on a clear only for a mark it holds: no flood of clears.
TEST(net4_markclr_relay_checks) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    uint8_t m[64];
    NetMark mk = { BODY_EARTH, 0, 7.0e6, 1.0 };
    NetW w;
    const KitMsg *got;
    int i;
    kc_send(a, NM_MARKCLR, m, 0, 1);
    kit_run(k, 300);
    CHECK(b->cnt[NM_MARKCLR] == 0);                                          // nothing to clear
    nw_init(&w, m, sizeof m);
    net_mark_write(&w, &mk);
    kc_send(a, NM_MARK, m, w.n, 1);
    kit_run(k, 300);
    CHECK(b->cnt[NM_MARK] == 1);
    kc_send(a, NM_MARKCLR, m, 1, 1);                                         // wrong length
    kit_run(k, 300);
    CHECK(b->cnt[NM_MARKCLR] == 0);
    for (i = 0; i < 5; i++) kc_send(a, NM_MARKCLR, m, 0, 1);
    kit_run(k, 300);
    got = kc_last(b, NM_MARKCLR);
    CHECK_MSG(b->cnt[NM_MARKCLR] == 1 && got && got->len == 1 && got->d[0] == 1, "%d clears", b->cnt[NM_MARKCLR]);
    CHECK(a->cnt[NM_MARKCLR] == 0);
    kit_free(k);
}

// ---- KEEP on another console's craft -------------------------------------------------------------------

static int kept_on(NtSim *n, int k, int uid) {
    int i = world_find_uid(n->w[k], uid);
    return i >= 0 && craft_kept(&n->w[k]->crafts[i]);
}

TEST(net4_keep_asked_of_the_owner) {
    static Craft bp;
    NtSim *n = nt_newk(3, 40, 10, 3, 906);
    int u0, u1, k;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    u0 = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    u1 = n->w[1]->crafts[nt_orbit(n, 1, &bp, BODY_EARTH, 1.4, 4e5)].uid;
    nt_orbit(n, 2, &bp, BODY_EARTH, 2.4, 5e5);                               // Cy flies too (nt_know waits for that)
    CHECK(nt_know(n, 3));
    CHECK(netsync_keep(n->s[1], (uint32_t)u0, 1) == 1);                      // Bob asks Ann's console
    nt_run(n, 3.0);
    for (k = 0; k < 3; k++) CHECK_MSG(kept_on(n, k, u0), "console %d: not kept", k);
    CHECK(!kept_on(n, 0, u1));
    CHECK(netsync_keep(n->s[2], (uint32_t)u0, 0) == 1);                      // Cy takes it off again
    nt_run(n, 3.0);
    for (k = 0; k < 3; k++) CHECK_MSG(!kept_on(n, k, u0), "console %d: still kept", k);
    CHECK(netsync_keep(n->s[1], (uint32_t)u1, 1) == 1);                      // his own: at once, the others follow
    CHECK(kept_on(n, 1, u1));
    nt_run(n, 3.0);
    for (k = 0; k < 3; k++) CHECK_MSG(kept_on(n, k, u1), "console %d: own keep not shown", k);
    CHECK(netsync_keep(n->s[1], 4242424u, 1) == 0);                          // no such craft
    CHECK(nt_agree(n) == NULL);
    nt_free(n);
}

TEST(net4_keep_survives_a_hand_over) {
    static Craft bp;
    NtSim *n = nt_newk(2, 40, 10, 0, 907);
    int u0;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    u0 = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    nt_orbit(n, 1, &bp, BODY_EARTH, 1.4, 4e5);
    CHECK(nt_know(n, 2));
    CHECK(netsync_keep(n->s[0], (uint32_t)u0, 1));
    nt_run(n, 3.0);
    CHECK(kept_on(n, 1, u0));
    n->frozen[0] = 1;                                                        // Ann's console is gone
    nt_run(n, NT_DROP_S + 5.0);
    {
        int i = world_find_uid(n->w[1], u0);
        CHECK_MSG(i >= 0 && !n->w[1]->crafts[i].remote, "Ann's ship was not handed to Bob");
    }
    CHECK(kept_on(n, 1, u0));
    nt_free(n);
}

TEST(net4_keep_relay_checks) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12), *c = rt_join(k, 102, "Cy", 13);
    const KitMsg *got;
    uint8_t m[8];
    rt_send_craft(a, 1000001u, 9u, 200);
    kit_run(k, 400);
    rt_send_u32_u8(b, NM_KEEP, 1000001u, 1);
    kit_run(k, 300);
    got = kc_last(a, NM_KEEP);
    CHECK(got && got->len == 6 && kit_u32(got->d) == 1000001u && got->d[4] == 1 && got->d[5] == 2);
    CHECK(b->cnt[NM_KEEP] == 0 && c->cnt[NM_KEEP] == 0);                     // to the owner only
    rt_send_u32_u8(a, NM_KEEP, 1000001u, 0);                                 // his own: he needs nobody
    rt_send_u32_u8(b, NM_KEEP, 2000077u, 1);                                 // nobody has that one
    rt_send_u32_u8(b, NM_KEEP, 1000001u, 2);                                 // not 0 / 1
    memset(m, 0, sizeof m);
    kc_send(b, NM_KEEP, m, 4, 1);                                            // short
    kc_send(b, NM_KEEP, m, 6, 1);                                            // long
    kit_run(k, 300);
    CHECK_MSG(a->cnt[NM_KEEP] == 1 && b->cnt[NM_KEEP] == 0 && c->cnt[NM_KEEP] == 0, "%d %d %d",
              a->cnt[NM_KEEP], b->cnt[NM_KEEP], c->cnt[NM_KEEP]);
    kit_free(k);
}

// ---- the keyboard stops the console ---------------------------------------------------------------------

static NtSim *s_kb;
static void kb_send(void *u, const void *d, size_t len) {
    (void)u;
    relay_take(s_kb->relay, (uint64_t)(2 + 16 * s_kb->bump[1]), d, len, nt_now(s_kb));
}

// 29.5 s on the keyboard in flight (the main loop does not run): the player stays in, nothing is handed over, and
// his own console does not count the silence as a lost connection.
TEST(net4_keyboard_block_keeps_the_session) {
    static Craft bp;
    NtSim *n = nt_newk(2, 40, 10, 0, 908);
    NetStatus st;
    int i, lost = 0, gone = 0, u1;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    u1 = n->w[1]->crafts[nt_orbit(n, 1, &bp, BODY_EARTH, 1.4, 4e5)].uid;
    CHECK(nt_know(n, 2));
    nt_run(n, 0.9);                                                          // the last PING is a while back
    s_kb = n;
    netsync_before_block(n->s[1], nt_now(n), kb_send, NULL);
    n->frozen[1] = 1;
    for (i = 0; i < 29 * 60 + 30; i++) {                                    // 29.5 s: the relay waits 30
        nt_frame(n);
        netsync_status(n->s[0], &st);
        gone |= !st.who[2].connected;
    }
    n->frozen[1] = 0;
    netsync_after_block(n->s[1], nt_now(n));
    for (i = 0; i < 5 * 60; i++) {
        nt_frame(n);
        netsync_status(n->s[1], &st);
        lost |= st.state != NS_ON;
        netsync_status(n->s[0], &st);
        gone |= !st.who[2].connected;
    }
    CHECK_MSG(!lost, "his console dropped the session after the keyboard");
    CHECK_MSG(!gone, "the other player saw him leave");
    i = world_find_uid(n->w[1], u1);
    CHECK(i >= 0 && !n->w[1]->crafts[i].remote);                              // still his
    nt_free(n);
}

// KEEP rides in the CRAFT flags (CF_KEEP = 64): set and not set both arrive, an unknown flag bit is refused.
TEST(net4_craft_carries_keep) {
    static Craft bp, got;
    static uint8_t a[NET_MSG_MAX], b[NET_MSG_MAX];
    NtSim *n = nt_newk(1, 0, 0, 0, 909);
    NetW w;
    NetR r;
    Craft *c;
    double t;
    size_t na, nb, i;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    c = &n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)];
    craft_set_kept(c, 1);
    nw_init(&w, a, sizeof a);
    CHECK(net_craft_write(&w, c, n->w[0]->time) == 0);
    na = w.n;
    nr_init(&r, a, na);
    CHECK(net_craft_read(&r, &got, &t) == 0 && craft_kept(&got));
    craft_set_kept(c, 0);
    nw_init(&w, b, sizeof b);
    CHECK(net_craft_write(&w, c, n->w[0]->time) == 0);
    nb = w.n;
    nr_init(&r, b, nb);
    CHECK(net_craft_read(&r, &got, &t) == 0 && !craft_kept(&got) && got.keepUid == 0);
    CHECK(na == nb);
    for (i = 0; i < na && a[i] == b[i]; i++) {}
    CHECK_MSG(i < na && (a[i] ^ b[i]) == 64, "flag byte %u: %02x vs %02x", (unsigned)i, a[i], b[i]);
    if (i < na) {
        a[i] |= 128;
        nr_init(&r, a, na);
        CHECK(net_craft_read(&r, &got, &t) == -1);
    }
    nt_free(n);
}

// A typed line goes to every OTHER player, the last seat included - not only to a two-player table.
// (sabotage: the relay's fan-out loop stopping one player short left player 4 without the text)
TEST(net4_saytext_reaches_every_other_player_including_the_last_seat) {
    Kit *k = kit_new("", 4);
    static const char *nm[4] = { "Ann", "Bob", "Cat", "Dan" };
    KitClient *p[4];
    uint8_t m[64];
    int i, from, j;
    for (i = 0; i < 4; i++) p[i] = rt_join(k, (uint64_t)(100 + i), nm[i], (uint32_t)(11 + i));
    kit_run(k, 300);
    for (from = 0; from < 4; from++) {
        int before[4];
        for (j = 0; j < 4; j++) before[j] = p[j]->cnt[NM_SAYTEXT];
        kit_run(k, 4000);                                                     // the sender's bucket is full again
        kc_send(p[from], NM_SAYTEXT, m, saytext(m, "HELLO", 5), 1);
        kit_run(k, 300);
        for (j = 0; j < 4; j++) {
            const KitMsg *got = kc_last(p[j], NM_SAYTEXT);
            if (j == from) { CHECK_MSG(p[j]->cnt[NM_SAYTEXT] == before[j], "player %d heard himself", j + 1); continue; }
            CHECK_MSG(p[j]->cnt[NM_SAYTEXT] == before[j] + 1, "player %d did not hear player %d", j + 1, from + 1);
            CHECK_MSG(got && got->len == 7 && got->d[0] == p[from]->player && memcmp(got->d + 2, "HELLO", 5) == 0, "player %d got the wrong text from %d", j + 1, from + 1);
        }
    }
    kit_free(k);
}
