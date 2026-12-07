// net_relay.c - the relay: routing of datagrams to player slots, step loop, accessors.
// Joining is in net_relay_join.c, message handling in net_relay_msg.c, clock / warp in
// net_relay_warp.c, rate limits in net_relay_rate.c, save / load in net_relay_save.c.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net/net_relay_int.h"

void rl_log(NetRelay *r, const char *fmt, ...) {
    char line[160];
    va_list ap;
    if (!r->log) return;
    // 20 lines a second, 60 at once: nobody may fill the disk through the log
    if (!rl_bucket(&r->logMilli, &r->logLast, r->now, 20, 60)) { r->logDropped++; return; }
    if (r->logDropped) {
        snprintf(line, sizeof line, "(%u log lines left out)", (unsigned)r->logDropped);
        r->logDropped = 0;
        r->log(r->user, line);
    }
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    r->log(r->user, line);
}

NetRelay *relay_new(const char *joinCode, uint32_t seed, RelaySend send, RelayLog log, void *user) {
    NetRelay *r = (NetRelay *)calloc(1, sizeof *r);
    int i;
    if (!r) return NULL;
    r->scratch = netlink_new();
    for (i = 1; i <= NET_PLAYERS; i++) r->slot[i].link = netlink_new();
    for (i = 1; i <= NET_PLAYERS && r->slot[i].link; i++) {}
    if (!r->scratch || i <= NET_PLAYERS) { relay_free(r); return NULL; }
    if (joinCode) {
        strncpy(r->code, joinCode, NET_CODE_LEN - 1);
        r->code[NET_CODE_LEN - 1] = 0;
    }
    r->seed = seed;
    r->logMilli = 60000;
    r->unknownMilli = 200000;
    r->send = send;
    r->log = log;
    r->user = user;
    for (i = 1; i <= NET_PLAYERS; i++) { r->slot[i].can = 255; r->slot[i].stopAt = 1e300; }
    return r;
}

void relay_set_random(NetRelay *r, uint32_t (*rnd)(void *), void *user) {
    r->rnd = rnd;
    r->rndUser = user;
}

void relay_free(NetRelay *r) {
    int i;
    if (!r) return;
    for (i = 0; i < RL_CRAFTS; i++) free(r->craft[i].data);
    for (i = 1; i <= NET_PLAYERS; i++) netlink_free(r->slot[i].link);
    netlink_free(r->scratch);
    free(r);
}

int relay_players(const NetRelay *r) {
    int i, n = 0;
    for (i = 1; i <= NET_PLAYERS; i++) n += r->slot[i].connected;
    return n;
}
double relay_time(const NetRelay *r) { return r->time; }
int relay_crafts(const NetRelay *r) {
    int i, n = 0;
    for (i = 0; i < RL_CRAFTS; i++) n += r->craft[i].data != NULL;
    return n;
}
int relay_dirty(const NetRelay *r) { return r->dirty; }
void relay_clean(NetRelay *r) { r->dirty = 0; }

typedef struct { NetRelay *r; uint64_t addr; } Out;
static void out_send(void *user, const void *d, size_t n) {
    Out *o = (Out *)user;
    o->r->send(o->r->user, o->addr, d, n);
}

void rl_flush(NetRelay *r, RlSlot *s, uint32_t now) {
    Out o;
    o.r = r;
    o.addr = s->addr;
    netlink_flush(s->link, now, RL_FLUSH_MAX, out_send, &o);
}

int rl_put(NetRelay *r, int player, uint8_t type, const void *d, size_t n, int reliable) {
    RlSlot *s;
    if (player < 1 || player > NET_PLAYERS) return -1;
    s = &r->slot[player];
    if (!s->connected || !s->established) return -1;
    return netlink_put(s->link, type, d, n, reliable);
}

static RlSlot *slot_by_addr(NetRelay *r, uint64_t addr) {
    int i;
    for (i = 1; i <= NET_PLAYERS; i++)
        if (r->slot[i].connected && r->slot[i].addr == addr) return &r->slot[i];
    return NULL;
}

void relay_take(NetRelay *r, uint64_t addr, const void *data, size_t n, uint32_t nowMs) {
    uint32_t token;
    RlSlot *s;
    uint8_t type;
    const uint8_t *d;
    size_t len;
    r->now = nowMs;
    if (n > NET_MTU || netlink_peek(data, n, &token)) return;       // garbage: no cost, no answer
    s = slot_by_addr(r, addr);
    if (token != 0) {
        int id;
        if (!s || token != s->token || !rl_allow_slot(s, nowMs)) return;   // a wrong token costs nobody anything
        id = (int)(s - r->slot);
        if (netlink_take(s->link, data, n, nowMs) < 0) return;
        s->lastRx = nowMs;
        if (!s->established) { s->established = 1; s->burstOn = 1; s->burstPos = 0; }
        while (s->connected && netlink_next(s->link, &type, &d, &len))
            rl_dispatch(r, id, type, d, len, nowMs);
        return;
    }
    if (rl_lock_check(r, addr, nowMs)) return;                      // locked out for wrong join codes: silence
    if (!rl_allow(r, addr, nowMs)) return;
    // token 0: only a HELLO means anything, one per datagram; the scratch link just parses it
    netlink_reset(r->scratch, 0, nowMs);
    if (netlink_take(r->scratch, data, n, nowMs) < 0) return;
    while (netlink_next(r->scratch, &type, &d, &len))
        if (type == NM_HELLO) { rl_hello(r, addr, d, len, nowMs); break; }
}

void relay_step(NetRelay *r, uint32_t nowMs) {
    int i;
    r->now = nowMs;
    rl_clock_advance(r, nowMs);
    rl_race_step(r, nowMs);
    for (i = 1; i <= NET_PLAYERS; i++) {
        RlSlot *s = &r->slot[i];
        if (!s->connected) continue;
        if (nowMs - s->lastRx >= (s->established && s->scene < NET_SCENE_FLY ? RL_IDLE_MS : RL_LIVE_MS)) { rl_disconnect(r, i, "timeout", nowMs); continue; }
        if (s->established) {
            if (s->burstOn) rl_pump_burst(r, s);
            else rl_pump_late(r, i, nowMs);
            if (!s->connected) continue;
            if (nowMs - s->clockAt >= RL_CLOCK_MS) {
                uint8_t b[16 + NET_PLAYERS];
                netlink_put(s->link, NM_CLOCK, b, (size_t)rl_clock_bytes(r, nowMs, b, sizeof b), 0);
                s->clockAt = nowMs;
            }
        }
        rl_flush(r, s, nowMs);
    }
}
