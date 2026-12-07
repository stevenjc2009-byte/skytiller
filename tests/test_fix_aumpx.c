// test_fix_aumpx.c - game-side multiplayer fixes (agent -aumpx), the pure parts in net/ngteam.c:
// cheats switched on before a race, a session told apart by a serial (not its address), a stale WARP TOGETHER ask.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/ngteam.h"
#include "net/net_sync.h"

#define CHEAT_BITS 3   // CHEAT_FUEL | CHEAT_HEAT (sim/craft.h)

static NetRace race_of(int state, int joined, int left) {
    NetRace q;
    memset(&q, 0, sizeof q);
    q.state = (uint8_t)state;
    q.kind = NET_RACE_ORBIT;
    q.host = 1;
    q.joined = (uint8_t)joined;
    q.left = (uint8_t)left;
    q.start = 100.0;
    return q;
}

TEST(aumpx_race_mine_matches_the_debug_menus_rule) {
    NetRace q = race_of(NET_RACE_RUN, 3, 0);
    CHECK(ng_race_mine(&q, 1) && ng_race_mine(&q, 2));
    CHECK(!ng_race_mine(&q, 3));                      // never joined
    CHECK(!ng_race_mine(&q, 0) && !ng_race_mine(&q, NET_PLAYERS + 1));
    q.left = 2;
    CHECK(ng_race_mine(&q, 1) && !ng_race_mine(&q, 2));   // leaving is final
    q.finish[1] = 130.0;
    CHECK(!ng_race_mine(&q, 1));                      // over for me
    q = race_of(NET_RACE_OPEN, 3, 0);
    CHECK(!ng_race_mine(&q, 1));                      // not started
    q = race_of(NET_RACE_DONE, 3, 0);
    CHECK(!ng_race_mine(&q, 1));
}

// FUEL / HEAT switched on BEFORE the race: dbg_refusal only stops switching them on during it, so they must end
// when my race begins.
TEST(aumpx_cheats_end_when_my_race_runs) {
    NetRace run = race_of(NET_RACE_RUN, 3, 0), open = race_of(NET_RACE_OPEN, 3, 0), done = race_of(NET_RACE_DONE, 3, 0);
    CHECK_MSG(ng_race_cheats(CHEAT_BITS, &run, 1) == 0, "cheats stay on in my running race");
    CHECK(ng_race_cheats(1, &run, 2) == 0 && ng_race_cheats(2, &run, 2) == 0);
    CHECK(ng_race_cheats(CHEAT_BITS, &open, 1) == CHEAT_BITS);      // still only asked for
    CHECK(ng_race_cheats(CHEAT_BITS, &done, 1) == CHEAT_BITS);
    CHECK(ng_race_cheats(CHEAT_BITS, &run, 3) == CHEAT_BITS);       // somebody else's race
    CHECK(ng_race_cheats(0, &run, 1) == 0);
    run.finish[1] = 150.0;
    CHECK(ng_race_cheats(CHEAT_BITS, &run, 1) == CHEAT_BITS);       // over for me: free again
}

TEST(aumpx_session_serial_not_address) {
    uint32_t seen = 0;
    CHECK(ng_session_is_new(&seen, 1));       // first sight
    CHECK(!ng_session_is_new(&seen, 1));      // same session, next frame
    CHECK(!ng_session_is_new(&seen, 1));
    CHECK_MSG(ng_session_is_new(&seen, 2), "a new session with the old one's address is not noticed");
    CHECK(!ng_session_is_new(&seen, 2));
    seen = 0;                                 // the session ended (no sync): forgotten
    CHECK(ng_session_is_new(&seen, 2));
}

TEST(aumpx_ask_cleared_when_not_joined) {
    NgAsk a;
    memset(&a, 0, sizeof a);
    CHECK(ng_ask_frame(&a, 1, 5, 2) == 1 && a.level == 5 && a.player == 2);
    CHECK(ng_ask_frame(&a, 1, 5, 2) == 1);
    CHECK_MSG(ng_ask_frame(&a, 0, 5, 2) == 0 && a.level == 0, "ask kept while not joined (level %d)", a.level);
    CHECK(ng_ask_frame(&a, 0, 0, 0) == 0);
    // back joined with the same question: it is asked again (a NO before the drop does not stick)
    ng_ask_hide(&a);
    CHECK(ng_ask_frame(&a, 0, 0, 0) == 0);
    CHECK(ng_ask_frame(&a, 1, 5, 2) == 1);
}
