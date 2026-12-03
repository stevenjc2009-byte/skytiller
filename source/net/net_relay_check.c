// net_relay_check.c - is a crash or docking message believable? The relay runs no physics, so it checks
// what it can: the exact length, that the numbers are sane, and whose crafts they are.
#include <math.h>
#include "net/net_relay_int.h"

#define HIT_LEN 48
#define HIT_MAX 1.0e7f          // m/s and m: far above anything the game makes ...
#define HIT_IMPULSE_MAX 1.0e12f // ... and the impulse of a very heavy ship

int rl_owner_of(NetRelay *r, uint32_t uid) {
    const RlCraft *c = rl_find_craft(r, uid);
    return c ? c->owner : 0;
}

// The hitter is the sender's, or it is stored no more: it broke up in this very crash.
int rl_hit_ok(NetRelay *r, int from, const uint8_t *d, size_t n) {
    NetR rd;
    uint32_t a, b;
    int i, oa, ob;
    if (n != HIT_LEN) return 0;
    nr_init(&rd, d, n);
    a = nr_u32(&rd);
    b = nr_u32(&rd);
    nr_u32(&rd);                                     // the two part indexes: the game checks them
    for (i = 0; i < 7; i++) {                        // NaN and infinity set err
        float v = nr_f32(&rd);
        if (!(fabsf(v) <= (i == 6 ? HIT_IMPULSE_MAX : HIT_MAX))) return 0;
    }
    nr_f64(&rd);                                     // the time of the contact
    if (rd.err || a == b) return 0;
    oa = rl_owner_of(r, a);
    ob = rl_owner_of(r, b);
    if (oa && oa != from) return 0;
    if (!oa && (a / NET_UID_STRIDE < 1 || a / NET_UID_STRIDE > NET_PLAYERS)) return 0;
    return ob != 0 && ob != from;
}

// DOCK_REQ: the sender owns A and the other B. DOCK_OK: the other way round (sent before OWN).
// UNDOCK: a passenger asks, so the craft is another's.
int rl_dock_ok(NetRelay *r, int from, uint8_t type, const uint8_t *d, size_t n) {
    NetR rd;
    uint32_t a, b;
    int oa, ob;
    if (n != (type == NM_DOCK_REQ ? 12u : type == NM_DOCK_OK ? 16u : 6u)) return 0;
    nr_init(&rd, d, n);
    a = nr_u32(&rd);
    oa = rl_owner_of(r, a);
    if (type == NM_UNDOCK) return oa != 0 && oa != from;
    nr_u16(&rd);
    b = nr_u32(&rd);
    ob = rl_owner_of(r, b);
    if (a == b || !oa || !ob || oa == ob) return 0;
    return (type == NM_DOCK_REQ ? oa : ob) == from;
}
