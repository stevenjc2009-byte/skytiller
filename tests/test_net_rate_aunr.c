// test_net_rate_aunr.c - per-slot, per-class rate limits in the relay for the messages that had none of their own:
// HIT, DOCK_REQ / DOCK_OK (one bucket), UNDOCK, OWN, WARP, EVENT, PING (net_relay_rate.c rl_allow_class, RL_*_PER_S
// and RL_*_BURST in net_relay_int.h). One malicious or buggy player must not fill another player's reliable queue
// (NL_SQ = 36 fragments) with them, and an honest console must never meet the limit.
//   instant : 500 messages in one millisecond from one slot -> exactly RL_x_BURST get through (and the other slot's bucket is untouched)
//   sustained: ~4000 a second for 2 s, the victim acking -> at most burst + 2 s of the rate, and not far under it
//   legit   : the most an honest console sends (HONEST below, from net_sync*.c / netplay*.c; the limits are 4x that)
//             arrives untouched: a burst, then the steady rate for 5 s
//   wire    : HIT flood through the real link at a victim who stopped acking: his relay queue keeps room for others
// Sabotage arms (private copies of net_relay_rate.c under build/, see build/aunr_arms.sh): limit removed -> instant and
// sustained go red; limit tightened below the honest rate -> legit goes red.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_link_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

#define UA 1000001u             // the flooder's craft (player 1)
#define UB 2000001u             // the victim's craft (player 2)

typedef struct {
    const char *name;
    int cls, perSec, burst;     // the limit in force
    int honestPerSec, honestBurst;   // the most an honest console sends (the limit is 4x the rate)
    int unrel;                  // unreliable: not counted in the victim's queue but in the unreliable one
} Cls;

static const Cls CL[RLC_N] = {
    { "HIT",    RLC_HIT,    RL_HIT_PER_S,    RL_HIT_BURST,    4, 8,  0 },
    { "DOCK",   RLC_DOCK,   RL_DOCK_PER_S,   RL_DOCK_BURST,   3, 6,  0 },
    { "UNDOCK", RLC_UNDOCK, RL_UNDOCK_PER_S, RL_UNDOCK_BURST, 2, 4,  0 },
    { "OWN",    RLC_OWN,    RL_OWN_PER_S,    RL_OWN_BURST,    3, 6,  0 },
    { "WARP",   RLC_WARP,   RL_WARP_PER_S,   RL_WARP_BURST,   6, 8,  0 },
    { "EVENT",  RLC_EVENT,  RL_EVENT_PER_S,  RL_EVENT_BURST,  30, 12, 1 },   // 12 = the unreliable queue (NL_UQ): a console sends 2 a frame
    { "PING",   RLC_PING,   RL_PING_PER_S,   RL_PING_BURST,   5, 4,  1 },
};

static Kit *setup(void) {
    Kit *k = kit_new("", 7);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    rt_send_craft(a, UA, 1, 100);
    rt_send_craft(b, UB, 1, 100);
    kit_run(k, 300);
    return k;
}

// One message of the class, from player 1, as the relay's dispatcher gets it (the 200 datagrams/s slot bucket is not in the way).
static void send_one(Kit *k, int cls, int i) {
    NetRelay *r = k->relay;
    uint8_t m[64];
    NetW w;
    int j;
    nw_init(&w, m, sizeof m);
    switch (cls) {
    case RLC_HIT:
        nw_u32(&w, UA); nw_u32(&w, UB); nw_u16(&w, 0); nw_u16(&w, 0);
        for (j = 0; j < 7; j++) nw_f32(&w, 1.0f);
        nw_f64(&w, 0.0);
        rl_dispatch(r, 1, NM_HIT, m, w.n, k->now);
        break;
    case RLC_DOCK:
        if (i % 2 == 0) {
            nw_u32(&w, UA); nw_u16(&w, 0); nw_u32(&w, UB); nw_u16(&w, 0);
            rl_dispatch(r, 1, NM_DOCK_REQ, m, w.n, k->now);
        } else {
            nw_u32(&w, UB); nw_u16(&w, 0); nw_u32(&w, UA); nw_u16(&w, 0); nw_u32(&w, 1);
            rl_dispatch(r, 1, NM_DOCK_OK, m, w.n, k->now);
        }
        break;
    case RLC_UNDOCK:
        nw_u32(&w, UB); nw_u16(&w, 0xFFFF);
        rl_dispatch(r, 1, NM_UNDOCK, m, w.n, k->now);
        break;
    case RLC_OWN: {
        RlCraft *c = rl_find_craft(r, UA);
        if (c) c->owner = 1;                         // an accomplice hands it back: the hand over itself is limited by ownership
        nw_u32(&w, UA); nw_u8(&w, 2);
        rl_dispatch(r, 1, NM_OWN, m, w.n, k->now);
        break;
    }
    case RLC_WARP:
        nw_u8(&w, 0); nw_u8(&w, 255); nw_f64(&w, 1e300);
        nw_u8(&w, r->slot[1].scene == NET_SCENE_FLY ? NET_SCENE_BUILD : NET_SCENE_FLY);   // always a new scene = PLAYERS to all
        (void)i;
        rl_dispatch(r, 1, NM_WARP, m, w.n, k->now);
        break;
    case RLC_EVENT:
        nw_u8(&w, 0); nw_u32(&w, UA); nw_f64(&w, 0.0); nw_f64(&w, 0.0); nw_f32(&w, 1.0f); nw_u16(&w, 0);
        rl_dispatch(r, 1, NM_EVENT, m, w.n, k->now);
        break;
    case RLC_PING:
        nw_u32(&w, (uint32_t)i);
        rl_dispatch(r, 1, NM_PING, m, w.n, k->now);  // the PONG goes back to the sender
        break;
    }
}

// How many of the class the victim (the sender for PING: his PONG) has had delivered so far.
static int got(const Kit *k, int cls) {
    const KitClient *a = &k->c[0], *v = &k->c[1];
    switch (cls) {
    case RLC_HIT: return v->cnt[NM_HIT];
    case RLC_DOCK: return v->cnt[NM_DOCK_REQ] + v->cnt[NM_DOCK_OK];
    case RLC_UNDOCK: return v->cnt[NM_UNDOCK];
    case RLC_OWN: return v->cnt[NM_OWN];
    case RLC_WARP: return v->cnt[NM_PLAYERS];
    case RLC_EVENT: return v->cnt[NM_EVENT];
    default: return a->cnt[NM_PONG];
    }
}

// 500 at one instant, nothing acked: how many reached the queue they are for?
static int instant(Kit *k, int cls, int n) {
    NetLink *l = k->relay->slot[cls == RLC_PING ? 1 : 2].link;
    int i, adm = 0;
    for (i = 0; i < n; i++) {
        uint16_t before = l->snext;
        send_one(k, cls, i);
        if (CL[cls].unrel) { adm += l->ucount > 0; l->ucount = 0; l->uhead = 0; }   // drained by hand: only "did it get in" counts
        else adm += (uint16_t)(l->snext - before) != 0;
    }
    return adm;
}

TEST(net_rate_aunr_instant_flood_is_cut_at_the_burst) {
    int c;
    for (c = 0; c < RLC_N; c++) {
        Kit *k = setup();
        int adm = instant(k, c, 500);
        CHECK_MSG(adm == CL[c].burst, "%s: %d of 500 got through at one instant, expected the burst %d", CL[c].name, adm, CL[c].burst);
        if (!CL[c].unrel) CHECK_MSG(netlink_pending(k->relay->slot[2].link) <= CL[c].burst, "%s: victim queue %d", CL[c].name, netlink_pending(k->relay->slot[2].link));
        CHECK_MSG(!rl_allow_class(&k->relay->slot[1], c, k->now), "%s: the flooder still has tokens", CL[c].name);
        CHECK_MSG(rl_allow_class(&k->relay->slot[2], c, k->now), "%s: the flood used up the OTHER player's bucket", CL[c].name);
        kit_free(k);
    }
}

TEST(net_rate_aunr_sustained_flood_stays_at_the_rate) {
    int c;
    for (c = 0; c < RLC_N; c++) {
        Kit *k = setup();
        int s, j, n = 0, g0 = got(k, c), d, hi = CL[c].burst + CL[c].perSec * 2 + 2, lo = CL[c].perSec * 2 * 7 / 10;
        for (s = 0; s < 200; s++) {                  // 4000 a second for 2 s, the victim answers every 10 ms
            for (j = 0; j < 40; j++) send_one(k, c, n++);
            kit_run(k, 10);
        }
        kit_run(k, 500);
        d = got(k, c) - g0;
        CHECK_MSG(d <= hi, "%s: %d delivered in 2 s of flood, limit %d", CL[c].name, d, hi);
        CHECK_MSG(d >= lo, "%s: only %d delivered in 2 s of flood, the limit is too tight (%d expected)", CL[c].name, d, lo);
        kit_free(k);
    }
}

TEST(net_rate_aunr_honest_rate_passes_untouched) {
    int c;
    for (c = 0; c < RLC_N; c++) {
        Kit *k = setup();
        int s, i, sent = 0, g0 = got(k, c), acc = 0;
        for (i = 0; i < CL[c].honestBurst; i++) send_one(k, c, sent++);      // the burst, in one millisecond
        for (s = 0; s < 500; s++) {                                          // then the steady rate for 5 s
            acc += CL[c].honestPerSec * 10;
            while (acc >= 1000) { send_one(k, c, sent++); acc -= 1000; }
            kit_run(k, 10);
        }
        kit_run(k, 500);
        CHECK_MSG(got(k, c) - g0 == sent, "%s: %d of the honest %d arrived", CL[c].name, got(k, c) - g0, sent);
        kit_free(k);
    }
}

// Through the real link: a flood of HIT at a victim whose console stopped answering for 0.5 s. His relay queue must keep room.
TEST(net_rate_aunr_wire_flood_leaves_room_in_the_victims_queue) {
    Kit *k = setup();
    KitClient *a = &k->c[0], *b = &k->c[1];
    NetLink *vl = k->relay->slot[2].link;
    uint8_t m[48];
    NetW w;
    int s, j, base = netlink_pending(vl), put;
    nw_init(&w, m, sizeof m);
    nw_u32(&w, UA); nw_u32(&w, UB); nw_u16(&w, 0); nw_u16(&w, 0);
    for (j = 0; j < 7; j++) nw_f32(&w, 1.0f);
    nw_f64(&w, 0.0);
    b->active = 0;                                   // frozen for 0.5 s (the relay drops him after 30 s): the limit is a RATE, a longer freeze fills the queue at it
    for (s = 0; s < 50; s++) {
        for (j = 0; j < 8; j++) kc_send(a, NM_HIT, m, w.n, 1);
        kit_run(k, 10);
    }
    CHECK_MSG(netlink_pending(vl) - base <= RL_HIT_BURST + RL_HIT_PER_S / 2 + 2, "victim queue grew by %d in 0.5 s", netlink_pending(vl) - base);
    CHECK_MSG(NL_SQ - netlink_pending(vl) >= 10, "only %d free of %d (base %d)", NL_SQ - netlink_pending(vl), NL_SQ, base);
    put = netlink_put(vl, NM_HIT, m, w.n, 1);        // somebody else's honest message still gets in
    CHECK(put == 0);
    kit_free(k);
}
