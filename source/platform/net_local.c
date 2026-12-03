// net_local.c - see net_local.h
#include "net_local.h"

#include <stdlib.h>
#include <string.h>

#include "net/net_proto.h"

typedef struct {
    uint16_t len[NETLOCAL_SLOTS];
    uint8_t data[NETLOCAL_SLOTS][NET_MTU];
    int head, count;            // oldest slot, number held
} Ring;

struct NetLocal {
    Ring to[2];                 // to[s] = datagrams waiting for side s
    uint32_t dropped;
};

NetLocal *netlocal_new(void) { return (NetLocal *)calloc(1, sizeof(NetLocal)); }

void netlocal_free(NetLocal *q) { free(q); }

int netlocal_send(NetLocal *q, int side, const void *data, size_t n)
{
    Ring *r;
    int slot;
    if ((side != 0 && side != 1) || n == 0 || n > NET_MTU) return -1;
    r = &q->to[1 - side];
    if (r->count >= NETLOCAL_SLOTS) { q->dropped++; return -1; }
    slot = (r->head + r->count) % NETLOCAL_SLOTS;
    memcpy(r->data[slot], data, n);
    r->len[slot] = (uint16_t)n;
    r->count++;
    return 0;
}

int netlocal_recv(NetLocal *q, int side, void *buf, size_t cap)
{
    Ring *r;
    size_t n;
    if (side != 0 && side != 1) return 0;
    r = &q->to[side];
    if (r->count == 0) return 0;
    n = r->len[r->head];
    if (n > cap) n = cap;
    memcpy(buf, r->data[r->head], n);
    r->head = (r->head + 1) % NETLOCAL_SLOTS;
    r->count--;
    return (int)n;
}

int netlocal_waiting(const NetLocal *q, int side) { return (side == 0 || side == 1) ? q->to[side].count : 0; }

uint32_t netlocal_dropped(const NetLocal *q) { return q->dropped; }

void netlocal_clear(NetLocal *q)
{
    q->to[0].head = q->to[0].count = 0;
    q->to[1].head = q->to[1].count = 0;
}
