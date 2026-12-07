// test_net_soak_relay_ausoak.c - two relay rules the soak's random traffic reaches too rarely to catch alone (sabotage arms dead_list, no_players).
// A fake-client relay (server/net_kit.h), no loss: the rule itself, not the link.
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

// A craft that was docked away (GONE) must not come back when a late copy of its CRAFT reaches the relay.
TEST(ausoak_gone_craft_is_not_resurrected) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int before;
    rt_send_craft(a, 1000001, 1, 100);
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 1);
    rt_send_u32_u8(a, NM_GONE, 1000001, NET_GONE_MERGED);
    kit_run(k, 200);
    CHECK(relay_crafts(k->relay) == 0);
    before = b->cnt[NM_CRAFT];
    rt_send_craft(a, 1000001, 2, 100);                  // the copy that was still on the wire
    kit_run(k, 200);
    CHECK_MSG(relay_crafts(k->relay) == 0, "a docked-away craft came back: %d stored", relay_crafts(k->relay));
    CHECK_MSG(b->cnt[NM_CRAFT] == before, "Bob was sent the dead craft again (%d new)", b->cnt[NM_CRAFT] - before);
    kit_free(k);
}

// When a player leaves, everybody who stays is told who is still there.
TEST(ausoak_leave_tells_the_others) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    int before = a->cnt[NM_PLAYERS];
    CHECK(relay_players(k->relay) == 2);
    rt_leave(k, b);
    CHECK(relay_players(k->relay) == 1);
    CHECK_MSG(a->cnt[NM_PLAYERS] > before, "Ann heard nothing when Bob left (%d players messages)", a->cnt[NM_PLAYERS]);
    kit_free(k);
}
