// net_link.c - NetLink send side: queues, resend timers, datagram building, keep-alive.
// Receive side is in net_link_rx.c; memory budget is documented in net_link_int.h.
#include <stdlib.h>
#include <string.h>
#include "net/net_buf.h"
#include "net/net_link_int.h"

#define RTO_MIN 100
#define RTO_MAX 1000
#define RTO_BACKOFF_MAX 2500

static uint32_t rto_for(const NetLink *l, int tries) {
    uint32_t rto = l->srtt ? l->srtt + 4 * l->rttvar + 20 : 400;
    int sh = tries > 1 ? tries - 1 : 0;
    if (rto < RTO_MIN) rto = RTO_MIN;
    if (rto > RTO_MAX) rto = RTO_MAX;
    if (sh > 3) sh = 3;
    rto <<= sh;
    return rto > RTO_BACKOFF_MAX ? RTO_BACKOFF_MAX : rto;
}

NetLink *netlink_new(void) {
    NetLink *l = (NetLink *)malloc(sizeof *l);
    if (l) netlink_reset(l, 0, 0);
    return l;
}

void netlink_free(NetLink *l) { free(l); }

void netlink_reset(NetLink *l, uint32_t token, uint32_t nowMs) {
    memset(l, 0, sizeof *l);
    l->token = token;
    l->seq = 1;                          // 0 is never sent: an ack of 0 means "nothing received yet"
    l->lastSend = nowMs;
    l->lastRecv = nowMs;
}

void netlink_set_token(NetLink *l, uint32_t token) { l->token = token; }
uint32_t netlink_token(const NetLink *l) { return l->token; }
uint32_t netlink_rtt(const NetLink *l) { return l->srtt; }
int netlink_pending(const NetLink *l) { return l->scount; }
int netlink_dead(const NetLink *l, uint32_t nowMs) { return nowMs - l->lastRecv >= NET_TIMEOUT_MS; }
void netlink_touch(NetLink *l, uint32_t nowMs) { l->lastRecv = nowMs; }

int netlink_peek(const void *data, size_t n, uint32_t *token) {
    NetR r;
    nr_init(&r, data, n);
    if (n < NL_HDR || nr_u16(&r) != NET_MAGIC || nr_u8(&r) != NET_WIRE_VER) return -1;
    nr_u8(&r);
    *token = nr_u32(&r);
    return 0;
}

int netlink_peek_type(const void *data, size_t n) {
    return n > NL_HDR ? ((const uint8_t *)data)[NL_HDR] & 0x7f : 0;
}

int netlink_put(NetLink *l, uint8_t type, const void *data, size_t n, int reliable) {
    const uint8_t *src = (const uint8_t *)data;
    if (type == 0 || type >= NM_COUNT) return -1;
    if (!reliable) {
        NlUnrel *u;
        if (n > NL_UMAX) return -1;
        if (l->ucount == NL_UQ) { l->uhead = (l->uhead + 1) % NL_UQ; l->ucount--; }
        u = &l->uq[(l->uhead + l->ucount++) % NL_UQ];
        u->type = type;
        u->len = (uint16_t)n;
        if (n) memcpy(u->data, src, n);
        return 0;
    } else {
        size_t nfrag = n ? (n + NL_FRAG - 1) / NL_FRAG : 1, i;
        if (n > NET_MSG_MAX || l->scount + (int)nfrag > NL_SQ) return -1;
        for (i = 0; i < nfrag; i++) {
            NlOut *e = &l->q[(l->shead + l->scount++) % NL_SQ];
            size_t off = i * NL_FRAG, part = n - off > NL_FRAG ? NL_FRAG : n - off;
            memset(e, 0, offsetof(NlOut, data));
            e->type = type;
            e->frag = (uint8_t)i;
            e->nfrag = (uint8_t)nfrag;
            e->len = (uint16_t)part;
            if (part) memcpy(e->data, src + off, part);
            l->snext++;
        }
        return 0;
    }
}

void netlink_kick(NetLink *l, uint32_t nowMs) {
    int i;
    for (i = 0; i < l->scount && i < NL_WIN; i++) {
        NlOut *e = &l->q[(l->shead + i) % NL_SQ];
        if (!e->acked && e->tries) e->nextAt = nowMs;
    }
}

// Build one datagram into buf; returns its size, 0 when there is nothing to say.
static size_t build(NetLink *l, uint8_t *buf, uint32_t now) {
    NetW w;
    NlLog *lg = &l->log[l->seq & (NL_LOG - 1)];
    NlLog tmp;
    int i, nrs = 0, hadMsg = 0;
    memset(&tmp, 0, sizeof tmp);
    nw_init(&w, buf, NET_MTU);
    nw_u16(&w, NET_MAGIC);
    nw_u8(&w, NET_WIRE_VER);
    nw_u8(&w, 0);
    nw_u32(&w, l->token);
    nw_u16(&w, l->seq);
    nw_u16(&w, l->recvHi);
    nw_u32(&w, l->recvBits);
    for (i = 0; i < l->scount && i < NL_WIN && nrs < NL_LOGRS; i++) {
        NlOut *e = &l->q[(l->shead + i) % NL_SQ];
        if (e->acked) continue;
        if (e->tries && (int32_t)(now - e->nextAt) < 0) continue;
        if (w.n + 3 + 4 + e->len > NET_MTU) continue;
        nw_u8(&w, (uint8_t)(e->type | 0x80));
        nw_u16(&w, (uint16_t)(4 + e->len));
        nw_u16(&w, (uint16_t)(l->sbase + i));
        nw_u8(&w, e->frag);
        nw_u8(&w, e->nfrag);
        nw_bytes(&w, e->data, e->len);
        if (e->tries < 255) e->tries++;
        e->nextAt = now + rto_for(l, e->tries);
        tmp.rs[nrs++] = (uint16_t)(l->sbase + i);
        hadMsg = 1;
    }
    while (l->ucount) {
        NlUnrel *u = &l->uq[l->uhead];
        if (w.n + 3 + u->len > NET_MTU) break;
        nw_u8(&w, u->type);
        nw_u16(&w, u->len);
        nw_bytes(&w, u->data, u->len);
        l->uhead = (l->uhead + 1) % NL_UQ;
        l->ucount--;
        hadMsg = 1;
    }
    if (w.err) return 0;                 // cannot happen: every add is checked against NET_MTU
    if (!hadMsg && !l->needAck && now - l->lastSend < NET_KEEPALIVE_MS) return 0;
    tmp.seq = l->seq;
    tmp.valid = 1;
    tmp.nrs = (uint8_t)nrs;
    tmp.rel = nrs > 0;
    tmp.t = now;
    *lg = tmp;
    l->seq++;
    if (!l->seq) l->seq = 1;
    l->lastSend = now;
    l->needAck = 0;
    return w.n;
}

void netlink_flush(NetLink *l, uint32_t nowMs, int maxDatagrams, NetSend send, void *user) {
    uint8_t buf[NET_MTU];
    int d;
    for (d = 0; d < maxDatagrams; d++) {
        size_t n = build(l, buf, nowMs);
        if (!n) break;
        send(user, buf, n);
    }
}

int netlink_next(NetLink *l, uint8_t *type, const uint8_t **data, size_t *n) {
    size_t len;
    if (l->ihead == l->itail) {
        l->ihead = l->itail = 0;
        nl_deliver(l);                   // a message held back by a full inbox may fit now
        if (l->ihead == l->itail) return 0;
    }
    *type = l->inbox[l->ihead];
    len = (size_t)l->inbox[l->ihead + 1] | ((size_t)l->inbox[l->ihead + 2] << 8);
    *data = l->inbox + l->ihead + 3;
    *n = len;
    l->ihead += 3 + len;
    return 1;
}
