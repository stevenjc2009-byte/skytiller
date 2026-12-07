// net_relay_rate.c - per-address rate limits and join tokens.
// A player (right token): 200 datagrams/s, burst 300, counted in their own slot, so nobody else can use
// it up. Everything with token 0: 4/s, burst 8 per address, and 200/s in all; one address's flood stops at
// its own limit and does not use up the shared one. Over the limit = dropped, no answer.
#include <string.h>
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

static const struct { uint32_t perSec, burst; } class_limit[RLC_N] = {
    { RL_HIT_PER_S, RL_HIT_BURST },
    { RL_DOCK_PER_S, RL_DOCK_BURST },
    { RL_UNDOCK_PER_S, RL_UNDOCK_BURST },
    { RL_OWN_PER_S, RL_OWN_BURST },
    { RL_WARP_PER_S, RL_WARP_BURST },
    { RL_EVENT_PER_S, RL_EVENT_BURST },
    { RL_PING_PER_S, RL_PING_BURST },
};

int rl_allow_class(RlSlot *s, int cls, uint32_t now) {
    if (cls < 0 || cls >= RLC_N) return 0;
    return rl_bucket(&s->cls[cls].milli, &s->cls[cls].last, now, class_limit[cls].perSec, class_limit[cls].burst);
}

void rl_class_reset(RlSlot *s, uint32_t now) {
    int i;
    for (i = 0; i < RLC_N; i++) {
        s->cls[i].milli = class_limit[i].burst * MILLI;
        s->cls[i].last = now;
    }
}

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

// --- lockout for guessing the join code (kept in this file so every relay build that lists net_relay_rate.c has it)
// RL_LOCK_BAD wrong codes from one address within RL_LOCK_WINDOW_MS and the relay ignores that address
// (no answer at all) for RL_LOCK_BASE_MS; each time it comes back and does it again the time doubles,
// up to RL_LOCK_MAX_MS. A right code clears the address. The table is RL_LOCK_N entries, fixed: a flood
// from many addresses throws out the oldest entries that are not locked first (then the lock nearest to its
// end), so it cannot grow and cannot unlock one address cheaply. It sits on top of the 4/s per-address limit
// (net_relay_rate.c); a join code is 8+ characters, so this is about noise and log spam as much as guessing.
// The key is the IP (changing the source port of a UDP socket costs nothing), except for 127.x (a tunnel
// agent on this machine, where every player has the same IP and only the port tells them apart) and for
// addresses with no IP part (local play): there it is ip:port. Behind such an agent the lockout is therefore
// weak against port changes; the join code length is the defence there (the 200/s shared limit makes 8
// characters of A-Z2-9 take years to guess).

static uint64_t lock_key(uint64_t addr) {
    uint32_t ip = (uint32_t)(addr >> 16);
    return ip == 0 || (ip >> 24) == 127 ? addr : addr & ~(uint64_t)0xFFFF;
}

static RlLock *find(NetRelay *r, uint64_t addr) {
    int i;
    addr = lock_key(addr);
    for (i = 0; i < RL_LOCK_N; i++)
        if (r->lock[i].used && r->lock[i].addr == addr) return &r->lock[i];
    return NULL;
}

int rl_lock_check(NetRelay *r, uint64_t addr, uint32_t now) {
    RlLock *e = find(r, addr);
    if (!e || !e->locked) return 0;
    if ((int32_t)(e->until - now) > 0) return 1;
    e->locked = 0;                                  // over: the strikes stay, so the next lockout is longer
    e->bad = 0;
    e->last = e->until;
    return 0;
}

static RlLock *take_entry(NetRelay *r, uint32_t now) {
    RlLock *v = NULL;
    int i;
    for (i = 0; i < RL_LOCK_N; i++) {
        RlLock *c = &r->lock[i];
        if (!c->used) return c;
        if ((!c->locked || (int32_t)(c->until - now) <= 0) && (!v || (int32_t)(v->last - c->last) > 0)) v = c;   // oldest quiet one
    }
    if (v) return v;
    for (i = 0; i < RL_LOCK_N; i++) {               // all locked: the one that ends first
        RlLock *c = &r->lock[i];
        if (!v || (int32_t)(v->until - c->until) > 0) v = c;
    }
    return v;
}

void rl_lock_bad(NetRelay *r, uint64_t addr, uint32_t now) {
    RlLock *e = find(r, addr);
    uint32_t dur;
    if (!e) {
        e = take_entry(r, now);
        memset(e, 0, sizeof *e);
        e->used = 1;
        e->addr = lock_key(addr);
        e->windowAt = now;
    }
    if (!e->locked && e->strikes && (int32_t)(now - e->last) > (int32_t)RL_LOCK_FORGET_MS) e->strikes = 0;
    if (e->bad && now - e->windowAt > RL_LOCK_WINDOW_MS) e->bad = 0;
    if (!e->bad) e->windowAt = now;
    e->last = now;
    if (++e->bad < RL_LOCK_BAD) return;
    if (e->strikes < 20) e->strikes++;
    dur = RL_LOCK_BASE_MS << (e->strikes > 8 ? 7 : e->strikes - 1);
    if (dur > RL_LOCK_MAX_MS) dur = RL_LOCK_MAX_MS;
    e->locked = 1;
    e->bad = 0;
    e->until = now + dur;
    rl_log(r, "lockout: %d wrong join codes from one address, ignoring it for %u s (strike %u)",
           RL_LOCK_BAD, (unsigned)(dur / 1000u), (unsigned)e->strikes);
}

void rl_lock_good(NetRelay *r, uint64_t addr) {
    RlLock *e = find(r, addr);
    if (e) e->used = 0;
}
