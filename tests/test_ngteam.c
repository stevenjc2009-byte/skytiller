// test_ngteam.c - the TEAM words: quick messages, races, the WARP TOGETHER question.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/ngteam.h"

static const char *const k_names[NET_PLAYERS + 1] = { "", "WWWWWWWWWWW", "BOB", "CY", "DEE" };

TEST(ngteam_words_fit) {
    int i;
    for (i = 0; i < NET_SAY_COUNT; i++) CHECK(strlen(ng_say_words(i)) >= 2 && strlen(ng_say_words(i)) <= 11);
    for (i = 0; i < NET_RACE_KINDS; i++) CHECK(strlen(ng_race_goal(i)) >= 4 && strlen(ng_race_goal(i)) < NG_RACE_ROW);
    CHECK(strcmp(ng_say_words(-1), "?") == 0 && strcmp(ng_say_words(NET_SAY_COUNT), "?") == 0);
    CHECK(strcmp(ng_race_goal(-1), "?") == 0 && strcmp(ng_race_goal(NET_RACE_KINDS), "?") == 0);
    CHECK(strcmp(ng_say_words(NET_SAY_WAIT), "WAIT") == 0 && strcmp(ng_say_words(NET_SAY_LAUNCHING), "LAUNCHING") == 0);
    CHECK(strcmp(ng_race_goal(NET_RACE_MOON_LAND), "LAND ON THE MOON") == 0);
}

TEST(ngteam_clock) {
    static const struct { double s; const char *t; } k[] = {
        { 0.0, "0:00" }, { 59.9, "0:59" }, { 60.0, "1:00" }, { 754.0, "12:34" }, { 3599.0, "59:59" }, { 3600.0, "1:00:00" },
        { 3723.5, "1:02:03" }, { -5.0, "0:00" }, { 1e30, "999:59:59" },
    };
    char t[16];
    size_t i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        ng_race_clock(t, sizeof t, k[i].s);
        CHECK_MSG(strcmp(t, k[i].t) == 0, "%.1f s reads %s", k[i].s, t);
    }
    ng_race_clock(t, sizeof t, (double)NAN);
    CHECK(strcmp(t, "0:00") == 0);
}

static NetRace race(int state) {
    NetRace q;
    memset(&q, 0, sizeof q);
    q.state = (uint8_t)state;
    q.kind = NET_RACE_MOON_LAND;
    q.host = 1;
    q.joined = 3;
    q.start = 100.0;
    return q;
}

TEST(ngteam_race_rows) {
    char a[NG_RACE_ROW], b[NG_RACE_ROW];
    NetRace q = race(NET_RACE_NONE);
    CHECK(ng_race_rows(&q, 1, 50.0, k_names, a, b) == 0);
    q = race(NET_RACE_DONE);
    CHECK(ng_race_rows(&q, 1, 50.0, k_names, a, b) == 0);
    q = race(NET_RACE_OPEN);
    CHECK(ng_race_rows(&q, 2, 50.0, k_names, a, b) == 1);
    CHECK(strcmp(a, "LAND ON THE MOON") == 0 && strcmp(b, "RACE: WAITING") == 0);
    CHECK(ng_race_rows(&q, 3, 50.0, k_names, a, b) == 1 && strcmp(b, "RACE: JOIN IN TEAM") == 0);
    q = race(NET_RACE_RUN);
    CHECK(ng_race_rows(&q, 2, 95.5, k_names, a, b) == 1 && strcmp(b, "RACE STARTS IN 5") == 0);
    CHECK(ng_race_rows(&q, 2, -1e9, k_names, a, b) == 1 && strcmp(b, "RACE STARTS IN 99") == 0);
    CHECK(ng_race_rows(&q, 2, 854.0, k_names, a, b) == 1 && strcmp(b, "RACE 12:34") == 0);
    q.winner = 1;
    q.finish[1] = 100.0 + 3600000.0;
    CHECK(ng_race_rows(&q, 2, 9e9, k_names, a, b) == 1 && strlen(b) < NG_RACE_ROW && strstr(b, "999:59:59"));
    CHECK(ng_race_rows(&q, 1, 9e9, k_names, a, b) == 1 && strncmp(b, "YOU WON", 7) == 0);
}

static const char *news(const NetRace *was, const NetRace *is, int me, int *who) {
    static char out[64];
    return ng_race_news(was, is, me, k_names, out, sizeof out, who) ? out : "";
}

TEST(ngteam_race_news) {
    NetRace none = race(NET_RACE_NONE), open = race(NET_RACE_OPEN), run = race(NET_RACE_RUN), q, z;
    int who;
    CHECK(strcmp(news(&none, &open, 2, &who), "WWWWWWWWWWW ASKS FOR A RACE") == 0 && who == 1);
    CHECK(news(&none, &open, 1, &who)[0] == 0);                 // I asked
    CHECK(news(&open, &open, 2, &who)[0] == 0);
    CHECK(strcmp(news(&open, &none, 2, &who), "THE RACE WAS CALLED OFF") == 0);
    CHECK(news(&open, &none, 3, &who)[0] == 0);                 // not in it
    CHECK(strcmp(news(&open, &run, 2, &who), "RACE: LAND ON THE MOON - GET READY") == 0 && who == 0);
    CHECK(news(&run, &run, 2, &who)[0] == 0);
    q = run;
    q.winner = 2;
    q.finish[2] = 854.0;
    CHECK(strcmp(news(&run, &q, 1, &who), "BOB WON THE RACE 12:34") == 0 && who == 2);
    CHECK(strcmp(news(&run, &q, 2, &who), "YOU WON THE RACE 12:34") == 0);
    z = q;
    z.state = NET_RACE_DONE;
    z.finish[1] = 900.0;
    CHECK(strcmp(news(&q, &z, 1, &who), "YOU FINISHED 13:20") == 0);
    q = run;
    q.left = 1;
    CHECK(strcmp(news(&run, &q, 2, &who), "WWWWWWWWWWW LEFT THE RACE") == 0 && who == 1);
    q.state = NET_RACE_DONE;
    q.winner = 2;                                               // the last one left has won, and has no time
    CHECK(strcmp(news(&run, &q, 2, &who), "YOU WON THE RACE") == 0);
    q.winner = 0;
    CHECK(strcmp(news(&run, &q, 2, &who), "RACE OVER - NOBODY WON") == 0);
    z = race(NET_RACE_DONE);
    z.winner = 2;
    CHECK(news(&none, &z, 3, &who)[0] == 0);                    // joined after it: old news
}

TEST(ngteam_ask) {
    NgAsk a;
    memset(&a, 0, sizeof a);
    CHECK(ng_ask_step(&a, 0, 0) == 0);
    CHECK(ng_ask_step(&a, 5, 2) == 1 && ng_ask_step(&a, 5, 2) == 1);
    ng_ask_hide(&a);
    CHECK(ng_ask_step(&a, 5, 2) == 0 && ng_ask_step(&a, 5, 2) == 0);      // NO: quiet ...
    CHECK(ng_ask_step(&a, 6, 2) == 1);                                    // ... until something else is asked
    ng_ask_hide(&a);
    CHECK(ng_ask_step(&a, 6, 3) == 1);
    ng_ask_hide(&a);
    CHECK(ng_ask_step(&a, 0, 0) == 0);
    CHECK(ng_ask_step(&a, 6, 3) == 1);                                    // asked again
}
