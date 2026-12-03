// test_net_race.c - the relay's race: open, join, countdown, finish, leaving, lost connections.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

static void four(Kit *k, KitClient **c, int n) {
    static const char *const name[4] = { "Ann", "Bob", "Cy", "Dee" };
    int i;
    for (i = 0; i < n; i++) {
        c[i] = rt_join(k, 100u + (uint64_t)i, name[i], 11u + (uint32_t)i);
        rt_send_craft(c[i], (uint32_t)(i + 1) * 1000000u + 1, 1, 60);
        kit_run(k, 60);
    }
}

static void op(Kit *k, KitClient *c, int what, int kind, uint32_t uid) {
    uint8_t b[6] = { (uint8_t)what, (uint8_t)kind, (uint8_t)uid, (uint8_t)(uid >> 8), (uint8_t)(uid >> 16), (uint8_t)(uid >> 24) };
    kc_send(c, NM_RACE, b, 6, 1);
    kit_run(k, 600);                                           // inside the rate limit
}
#define OPEN(c, kind) op(k, c, NET_RACE_OP_OPEN, kind, 0)
#define JOIN(c) op(k, c, NET_RACE_OP_JOIN, 0, 0)
#define START(c) op(k, c, NET_RACE_OP_START, 0, 0)
#define QUIT(c) op(k, c, NET_RACE_OP_LEAVE, 0, 0)
#define DONE(c) op(k, c, NET_RACE_OP_FINISH, 0, (uint32_t)(c)->player * 1000000u + 1)

TEST(net_race_start_and_win) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const NetRace *q = &k->relay->race;
    const KitMsg *m;
    double t;
    int i;
    four(k, c, 3);
    OPEN(c[1], NET_RACE_MOON_LAND);
    CHECK(q->state == NET_RACE_OPEN && q->kind == NET_RACE_MOON_LAND && q->host == 2 && q->joined == 2);
    for (i = 0; i < 3; i++) CHECK(c[i]->cnt[NM_RACE] == 1);    // all are told, the host too
    m = kc_last(c[0], NM_RACE);
    CHECK(m && m->len == 14 + 8 * NET_PLAYERS && m->d[0] == NET_RACE_OPEN && m->d[2] == 2);
    OPEN(c[0], NET_RACE_ORBIT);                                // one race at a time
    CHECK(q->host == 2 && q->kind == NET_RACE_MOON_LAND);
    START(c[1]);                                               // alone: no race
    CHECK(q->state == NET_RACE_OPEN);
    JOIN(c[0]);
    CHECK(q->state == NET_RACE_OPEN && q->joined == 3);
    START(c[0]);                                               // not the host
    CHECK(q->state == NET_RACE_OPEN);
    t = relay_time(k->relay);
    START(c[1]);
    CHECK(q->state == NET_RACE_RUN);
    CHECK_NEAR(q->start, t + NET_RACE_COUNTDOWN, 0.3);
    JOIN(c[2]);                                                // too late
    CHECK(q->joined == 3);
    DONE(c[0]);                                                // before the start: does not count
    CHECK(q->finish[1] == 0.0);
    kit_run(k, 6000);
    op(k, c[0], NET_RACE_OP_FINISH, 0, 2000001);               // with another one's craft
    op(k, c[0], NET_RACE_OP_FINISH, 0, 1000099);               // with none
    DONE(c[2]);                                                // not in the race
    CHECK(q->winner == 0 && q->state == NET_RACE_RUN);
    t = relay_time(k->relay);
    DONE(c[1]);
    CHECK(q->winner == 2 && q->state == NET_RACE_DONE);        // Ann alone is left: over
    CHECK_NEAR(q->finish[2], t, 0.3);
    t = q->finish[2];
    DONE(c[1]);
    DONE(c[0]);
    CHECK(q->winner == 2 && q->finish[2] == t);
    OPEN(c[2], NET_RACE_ORBIT);                                // the next one
    CHECK(q->state == NET_RACE_OPEN && q->winner == 0 && q->finish[2] == 0.0 && q->joined == 4 && q->left == 0);
    kit_free(k);
}

TEST(net_race_all_say_yes) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const NetRace *q = &k->relay->race;
    double t;
    four(k, c, 4);
    OPEN(c[0], NET_RACE_ORBIT);
    JOIN(c[1]);
    JOIN(c[2]);
    CHECK(q->state == NET_RACE_OPEN);
    JOIN(c[3]);
    CHECK(q->state == NET_RACE_RUN && q->joined == 15);        // nobody is missing: it starts
    // warp waits for the countdown
    kc_warp(c[0], 5, 255, 1e300, NET_SCENE_FLY);
    kit_run(k, 200);
    CHECK(relay_warp_now(k->relay) == 0);
    kit_run(k, 5500);
    CHECK(relay_warp_now(k->relay) == 5);
    kc_warp(c[0], 0, 255, 1e300, NET_SCENE_FLY);
    kit_run(k, 200);
    DONE(c[3]);
    CHECK(q->winner == 4 && q->state == NET_RACE_RUN);         // three still at it
    t = q->finish[4];
    DONE(c[0]);
    CHECK(q->winner == 4 && q->finish[1] > t && q->state == NET_RACE_RUN);
    QUIT(c[0]);                                                // he has finished: nothing to leave
    CHECK(!(q->left & 1));
    QUIT(c[1]);
    CHECK(q->state == NET_RACE_DONE && q->winner == 4 && q->left == 2);
    kit_free(k);
}

// Leaving: in the waiting room, in the race, by going away for good, by losing the connection.
TEST(net_race_leaving) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const NetRace *q = &k->relay->race;
    four(k, c, 4);
    OPEN(c[2], NET_RACE_ORBIT);
    JOIN(c[0]);
    QUIT(c[2]);                                                // the host goes: the next one has it
    CHECK(q->state == NET_RACE_OPEN && q->host == 1 && q->joined == 1);
    QUIT(c[0]);
    CHECK(q->state == NET_RACE_NONE && q->joined == 0);        // nobody left: called off
    OPEN(c[0], NET_RACE_ORBIT);
    JOIN(c[1]);
    rt_leave(k, c[0]);                                         // the host leaves the game
    kit_run(k, 200);
    CHECK(q->state == NET_RACE_OPEN && q->host == 2);
    JOIN(c[2]);
    JOIN(c[3]);
    CHECK(q->state == NET_RACE_RUN && q->joined == 14);
    kit_run(k, 5500);
    rt_leave(k, c[3]);                                         // BYE in the race: he is out at once
    kit_run(k, 100);
    CHECK(q->left == 8 && q->state == NET_RACE_RUN && q->winner == 0);
    c[3] = rt_join(k, 103, "Dee", 14);                         // back: but not in the race
    kit_run(k, 300);
    CHECK(q->left == 8);
    CHECK(kc_last(c[3], NM_RACE) && kc_last(c[3], NM_RACE)->d[0] == NET_RACE_RUN);      // he sees it
    op(k, c[3], NET_RACE_OP_FINISH, 0, 4000001);
    CHECK(q->winner == 0);
    QUIT(c[2]);                                                // only Bob is left: he has won
    CHECK(q->state == NET_RACE_DONE && q->winner == 2 && q->finish[2] == 0.0);
    kit_free(k);
}

TEST(net_race_lost_connection_has_a_minute) {
    int back;
    for (back = 0; back < 2; back++) {
        Kit *k = kit_new("", 3);
        KitClient *c[4];
        const NetRace *q = &k->relay->race;
        four(k, c, 2);
        OPEN(c[0], NET_RACE_ORBIT);
        JOIN(c[1]);
        CHECK(q->state == NET_RACE_RUN);
        kit_run(k, 5500);
        c[1]->active = 0;                                      // his console is silent
        kc_warp(c[0], 0, 255, 1e300, NET_SCENE_FLY);
        for (int i = 0; i < 100 && relay_players(k->relay) == 2; i++) kit_run(k, 1000);
        CHECK(relay_players(k->relay) == 1 && q->state == NET_RACE_RUN && q->left == 0);
        kit_run(k, 50000);
        CHECK(q->state == NET_RACE_RUN && q->left == 0);       // still waited for
        if (back) {
            c[1] = rt_join(k, 101, "Bob", 12);
            kit_run(k, 20000);
            CHECK(q->state == NET_RACE_RUN && q->left == 0);
            DONE(c[1]);
            CHECK(q->winner == 2);                             // and he can still win
        } else {
            kit_run(k, 11000);
            CHECK(q->state == NET_RACE_DONE && q->winner == 1 && q->left == 2);
        }
        kit_free(k);
    }
}

// Another person takes the seat of one who lost the connection: the race is not his.
TEST(net_race_seat_taken_over) {
    Kit *k = kit_new("", 3);
    KitClient *c[4], *e;
    const NetRace *q = &k->relay->race;
    four(k, c, 4);
    OPEN(c[0], NET_RACE_ORBIT);
    JOIN(c[1]);
    JOIN(c[2]);
    JOIN(c[3]);
    kit_run(k, 5500);
    c[3]->active = 0;
    for (int i = 0; i < 100 && relay_players(k->relay) == 4; i++) kit_run(k, 1000);
    e = rt_join(k, 110, "Eve", 99);
    CHECK(e->player == 4 && q->state == NET_RACE_RUN && q->left == 8);
    rt_send_craft(e, 4000055, 1, 60);
    kit_run(k, 100);
    op(k, e, NET_RACE_OP_FINISH, 0, 4000055);
    CHECK(q->winner == 0 && q->finish[4] == 0.0);
    kit_free(k);
}

TEST(net_race_bad_messages) {
    Kit *k = kit_new("", 3);
    KitClient *c[4];
    const NetRace *q = &k->relay->race;
    uint8_t b[8] = { NET_RACE_OP_OPEN, 0 };
    int i, n;
    four(k, c, 2);
    for (n = 0; n < 8; n++) if (n != 6) { kc_send(c[0], NM_RACE, b, (size_t)n, 1); kit_run(k, 600); }
    OPEN(c[0], NET_RACE_KINDS);
    OPEN(c[0], 255);
    op(k, c[0], 0, 0, 0);
    op(k, c[0], 6, 0, 0);
    op(k, c[0], 255, 0, 0);
    JOIN(c[0]);
    START(c[0]);
    QUIT(c[0]);
    DONE(c[0]);
    CHECK(q->state == NET_RACE_NONE && c[1]->cnt[NM_RACE] == 0);
    for (i = 0; i < 200; i++) {                                // open, leave, open, leave ... is held to 2 a second
        b[0] = i & 1 ? NET_RACE_OP_LEAVE : NET_RACE_OP_OPEN;
        kc_send(c[0], NM_RACE, b, 6, 1);
        kit_run(k, 50);
    }
    CHECK_MSG(c[1]->cnt[NM_RACE] <= 28 && c[1]->cnt[NM_RACE] >= 5, "%d", c[1]->cnt[NM_RACE]);
    kit_free(k);
}
