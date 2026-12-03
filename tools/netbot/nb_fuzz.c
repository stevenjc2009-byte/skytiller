// nb_fuzz.c - hostile traffic made by the bot: alter or cut a real datagram, send random junk.
#include <string.h>
#include "netbot.h"
#include "net/net_proto.h"

static unsigned rnd(Bot *b) {
    b->rng = b->rng * 1664525u + 1013904223u;
    return b->rng >> 8;
}

// Returns the new length; 0 = the datagram is dropped.
size_t nb_mutate(Bot *b, uint8_t *d, size_t n, size_t cap) {
    unsigned k;
    size_t i, a, len;
    if (n == 0) return 0;
    k = rnd(b) % 8;
    switch (k) {
    case 0: return 0;                                              // lost
    case 1: return 1 + rnd(b) % (unsigned)n;                       // cut short
    case 2: for (i = 0, a = 1 + rnd(b) % 6; i < a; i++) d[rnd(b) % n] ^= (uint8_t)(1u << (rnd(b) % 8)); break;   // bit flips
    case 3: for (i = 0, a = 1 + rnd(b) % 4; i < a; i++) d[rnd(b) % n] = (uint8_t)rnd(b); break;                 // random bytes
    case 4: if (n > 12) { a = 12 + rnd(b) % (n - 12); d[a] = (uint8_t)rnd(b); d[(a + 1) % n] = 0xFF; } break;     // inside a message
    case 5:                                                         // header fields
        a = rnd(b) % 12;
        if (a < n) d[a] = (uint8_t)rnd(b);
        break;
    case 6: len = n + rnd(b) % 40; if (len > cap) len = cap; for (i = n; i < len; i++) d[i] = (uint8_t)rnd(b); return len;   // grown
    default: if (n > 20) { a = 8 + rnd(b) % (n - 16); memmove(d + a, d + a + 4, n - a - 4); return n - 4; } break;      // piece cut out
    }
    return n;
}

void nb_junk(Bot *b) {
    uint8_t d[NET_MTU + 100];
    size_t i, n = 1 + rnd(b) % (NET_MTU + 60);
    for (i = 0; i < n; i++) d[i] = (uint8_t)rnd(b);
    if (rnd(b) % 2 && n > 4) { d[0] = NET_MAGIC & 0xFF; d[1] = NET_MAGIC >> 8; d[2] = NET_WIRE_VER; }   // looks like ours
    nb_send_raw(b, d, n);
}
