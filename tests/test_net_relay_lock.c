// test_net_relay_lock.c - relay: lockout after wrong join codes, and the NM_WARP range check.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

#define CODE "SECRET12"

// One HELLO datagram from `addr` with `code`. 1 = the relay answered (a REFUSE or a WELCOME), 0 = silence.
static int hello(Kit *k, uint64_t addr, const char *name, const char *code, uint32_t cid) {
    uint32_t before = k->sentCount;
    size_t n = rt_mk_hello(NET_PROTO_VER, name, code, cid);
    relay_take(k->relay, addr, rt_dg, n, k->now);
    return k->sentCount != before;
}

static int bad(Kit *k, uint64_t addr) { return hello(k, addr, "Eve", "WRONG123", 77); }

TEST(relay_lock_five_wrong_codes_then_silence) {
    Kit *k = kit_new(CODE, 3);
    int i;
    for (i = 0; i < 4; i++) { CHECK(bad(k, 50)); kit_run(k, 300); }   // refused, as always
    CHECK(bad(k, 50));                                    // the fifth is still answered ...
    kit_run(k, 300);
    CHECK(!bad(k, 50));                                   // ... and then it is ignored
    kit_run(k, 300);
    CHECK(!hello(k, 50, "Ann", CODE, 11));                // even with the right code, while locked
    CHECK(relay_players(k->relay) == 0);
    CHECK(hello(k, 51, "Bob", CODE, 22));                 // another address is not affected
    CHECK(relay_players(k->relay) == 1);
    kit_run(k, 29000);                                    // 30 s in all (a little more than 30 since the fifth)
    CHECK(!hello(k, 50, "Ann", CODE, 11));
    kit_run(k, 2000);
    CHECK(hello(k, 50, "Ann", CODE, 11));                 // over: she can join
    CHECK(relay_players(k->relay) >= 1);                  // (Bob never answered and has timed out by now)
    CHECK((k->relay->slot[1].connected && strcmp(k->relay->slot[1].name, "Ann") == 0) ||
          (k->relay->slot[2].connected && strcmp(k->relay->slot[2].name, "Ann") == 0));
    kit_free(k);
}

TEST(relay_lock_repeat_offender_waits_longer) {
    Kit *k = kit_new(CODE, 3);
    int i;
    for (i = 0; i < 5; i++) { bad(k, 60); kit_run(k, 300); }
    kit_run(k, 31000);
    CHECK(bad(k, 60));                                    // 30 s passed: heard again
    for (i = 0; i < 4; i++) { bad(k, 60); kit_run(k, 300); }   // five more wrong ones: second lockout, 60 s
    kit_run(k, 31000);
    CHECK(!bad(k, 60));                                   // still locked after 31 s
    kit_run(k, 30000);
    CHECK(bad(k, 60));                                    // free after 60 s
    kit_free(k);
}

TEST(relay_lock_right_code_and_old_attempts_do_not_count) {
    Kit *k = kit_new(CODE, 3);
    int i, answered = 0;
    for (i = 0; i < 4; i++) { bad(k, 70); kit_run(k, 300); }
    CHECK(hello(k, 70, "Eve", CODE, 77));                 // the right code wipes the four
    kit_run(k, 300);
    for (i = 0; i < 4; i++) { answered += bad(k, 70); kit_run(k, 300); }
    CHECK(answered == 4);                                 // four more are not yet a lockout
    kit_free(k);
    k = kit_new(CODE, 3);
    for (i = 0; i < 4; i++) { bad(k, 71); kit_run(k, 300); }
    kit_run(k, 61000);                                    // the window is 60 s: those four are old
    answered = 0;
    for (i = 0; i < 4; i++) { answered += bad(k, 71); kit_run(k, 300); }
    CHECK(answered == 4);
    kit_free(k);
}

TEST(relay_lock_table_is_fixed_and_a_flood_does_not_free_a_locked_address) {
    Kit *k = kit_new(CODE, 3);
    uint64_t a;
    int i;
    for (i = 0; i < 5; i++) { bad(k, 80); kit_run(k, 300); }
    CHECK(!bad(k, 80));
    for (a = 1000; a < 1000 + 4 * RL_LOCK_N; a++) { bad(k, a); kit_run(k, 20); }   // many addresses, one wrong code each
    CHECK(!bad(k, 80));                                   // still locked: quiet entries were thrown out first
    CHECK(sizeof k->relay->lock == RL_LOCK_N * sizeof(RlLock));
    kit_free(k);
}

#define IPPORT(a, b, c, d, port) ((((uint64_t)(a) << 24 | (b) << 16 | (c) << 8 | (d)) << 16) | (port))

TEST(relay_lock_by_ip_not_port_except_loopback) {
    Kit *k = kit_new(CODE, 3);
    int i;
    for (i = 0; i < 5; i++) { bad(k, IPPORT(203, 0, 113, 9, 1000 + i)); kit_run(k, 300); }   // new port every time
    CHECK(!bad(k, IPPORT(203, 0, 113, 9, 4000)));         // the address is locked, whatever the port
    CHECK(hello(k, IPPORT(203, 0, 113, 10, 1000), "Bob", CODE, 22));   // a neighbour is not
    for (i = 0; i < 5; i++) { bad(k, IPPORT(127, 0, 0, 1, 5000)); kit_run(k, 300); }   // behind a local tunnel agent:
    CHECK(!bad(k, IPPORT(127, 0, 0, 1, 5000)));           // that player's port is locked ...
    CHECK(bad(k, IPPORT(127, 0, 0, 1, 5001)));            // ... and another player's is not
    kit_free(k);
}

TEST(relay_lock_open_server_never_locks) {
    Kit *k = kit_new("", 3);
    int i, answered = 0;
    for (i = 0; i < 10; i++) { answered += hello(k, 90, "Eve", "WRONG123", 77); kit_run(k, 300); }
    CHECK(answered >= 1 && relay_players(k->relay) == 1); // no code set: nothing to guess, nothing to lock
    kit_free(k);
}

static void run_secs(Kit *k, int s) { kit_run(k, (uint32_t)s * 1000u); }

TEST(relay_warp_absurd_stop_does_not_pin_the_world) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    double bads[6];
    int i;
    bads[0] = NAN; bads[1] = -INFINITY;                   // not finite: the reader drops the whole message
    bads[2] = 1e305; bads[3] = -1e305; bads[4] = 0.0; bads[5] = 1.0;   // finite, absurd or long gone by now
    run_secs(k, 30);
    CHECK(relay_time(k->relay) > 20.0);
    kc_warp(a, 5, 255, 1e300, NET_SCENE_FLY);
    for (i = 0; i < 6; i++) {
        kc_warp(b, 7, 255, bads[i], NET_SCENE_FLY);       // Bob says "stop at <nonsense>"
        kit_run(k, 200);
        CHECK_MSG(relay_warp_now(k->relay) == 5, "case %d: level %d", i, relay_warp_now(k->relay));
        CHECK(k->relay->slot[2].stopAt == 1e300);
    }
    kc_warp(b, 7, 255, relay_time(k->relay) - 1.0, NET_SCENE_FLY);   // one second past: a late client, kept
    kit_run(k, 200);
    CHECK(relay_warp_now(k->relay) == 0);                 // the real stop rule still holds the world
    kc_warp(b, 7, 255, relay_time(k->relay) + 1e6, NET_SCENE_FLY);
    kit_run(k, 200);
    CHECK(relay_warp_now(k->relay) == 5);                 // a sane stop in the future is untouched
    CHECK(k->relay->slot[2].stopAt < 1e300);
    kc_warp(a, 5, 200, 1e300, NET_SCENE_FLY);             // can = 200: not a level, cut to the table by the rule
    kit_run(k, 200);
    CHECK(relay_warp_now(k->relay) == 5);
    kit_free(k);
}
