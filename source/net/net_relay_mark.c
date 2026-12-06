// net_relay_mark.c - a spot on the map a player points at: passed on to the others, nothing kept.
#include <string.h>
#include "net/net_relay_int.h"
#include "net/net_mark.h"

// One a second, three at once, like the quick messages.
void rl_on_mark(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    uint8_t b[1 + NET_MARK_BYTES];
    NetMark m;
    NetR in;
    int p;
    nr_init(&in, d, n);
    if (n != NET_MARK_BYTES || !net_mark_read(&in, &m) || !rl_bucket(&s->markMilli, &s->markLast, now, 1, 3)) return;
    b[0] = (uint8_t)from;
    memcpy(b + 1, d, NET_MARK_BYTES);
    for (p = 1; p <= NET_PLAYERS; p++)               // a full queue: it is lost, it is gone in seconds anyway
        if (p != from) rl_put(r, p, NM_MARK, b, sizeof b, 1);
}
