// net_relay_rate.c - per-address rate limits and join tokens.
// A player (right token): 200 datagrams/s, burst 300, counted in their own slot, so nobody else can use
// it up. Everything with token 0: 4/s, burst 8 per address, and 200/s in all; one address's flood stops at
// its own limit and does not use up the shared one. Over the limit = dropped, no answer.
#include "net/net_relay_int.h"

#define MILLI 1000u

int rl_bucket(uint32_t *milli, uint32_t *last, uint32_t now, uint32_t perSec, uint32_t cap) {
    uint32_t dt = now - *last;
    uint64_t add;
    *last = now;
    if (dt > 60000) dt = 60000;
    add = (uint64_t)dt * perSec;                    // milli-tokens: perSec tokens/s = perSec milli per ms
    if (*milli + add > (uint64_t)cap * MILLI) *milli = cap * MILLI; else *milli += (uint32_t)add;
    if (*milli < MILLI) return 0;
    *milli -= MILLI;
    return 1;
}

int rl_allow_slot(RlSlot *s, uint32_t now) { return rl_bucket(&s->rxMilli, &s->rxLast, now, 200, 300); }

int rl_allow(NetRelay *r, uint64_t addr, uint32_t now) {
    RlRate *e = NULL, *old = &r->rate[0];
    int i;
    for (i = 0; i < RL_RATE_N; i++) {
        RlRate *c = &r->rate[i];
        if (c->used && c->addr == addr) { e = c; break; }
        if (!c->used) old = c;
        else if (old->used && (int32_t)(old->last - c->last) > 0) old = c;
    }
    if (!e) {                                       // new address: take the oldest entry
        e = old;
        e->used = 1;
        e->addr = addr;
        e->last = now;
        e->milli = 8u * MILLI;
    }
    return rl_bucket(&e->milli, &e->last, now, 4, 8) && rl_bucket(&r->unknownMilli, &r->unknownLast, now, 200, 200);
}

// A session token: seed, counter and time through a mixer, and the caller's random numbers when given
// (without them it can be guessed by trying seeds); never 0 and never the token of the other player.
uint32_t rl_new_token(NetRelay *r, uint32_t now) {
    for (;;) {
        uint32_t x = r->seed + (++r->counter) * 0x9E3779B9u + now * 0x85EBCA6Bu;
        int i, clash = 0;
        x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
        if (r->rnd) x ^= r->rnd(r->rndUser);
        for (i = 1; i <= NET_PLAYERS; i++) clash |= r->slot[i].connected && r->slot[i].token == x;
        if (x != 0 && !clash) return x;
    }
}
