// net_link.h - one peer over datagrams that may be lost, doubled or out of order.
// Header: u16 NET_MAGIC, u8 NET_WIRE_VER, u8 flags, u32 token, u16 seq, u16 ack, u32 ackBits.
// Then messages: u8 type, u16 len, bytes. Reliable ones (type | 0x80) carry u16 rseq, u8 frag,
// u8 nfrag before the bytes, are resent until acked and come out once, in order.
// No sockets and no clock of its own: the caller passes milliseconds. Host-compilable.
#ifndef SKY_NET_LINK_H
#define SKY_NET_LINK_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_proto.h"

typedef void (*NetSend)(void *user, const void *data, size_t n);
typedef struct NetLink NetLink;          // heap object, about 100 KB at most

NetLink *netlink_new(void);              // NULL when out of memory
void netlink_free(NetLink *l);
void netlink_reset(NetLink *l, uint32_t token, uint32_t nowMs);
void netlink_set_token(NetLink *l, uint32_t token);
uint32_t netlink_token(const NetLink *l);
// Queue a message. 0 ok, -1 refused (too big or the queue is full; unreliable ones drop the oldest).
int netlink_put(NetLink *l, uint8_t type, const void *data, size_t n, int reliable);
// Build and hand out datagrams (each <= NET_MTU). Call every frame. Sends a keep-alive by itself.
// At most maxDatagrams are sent per call (resends included).
void netlink_flush(NetLink *l, uint32_t nowMs, int maxDatagrams, NetSend send, void *user);
// A link whose token is 0 takes any token (client before WELCOME); the caller sets it from WELCOME.
// Take one datagram. 0 ok, -1 dropped (bad magic / version / token / malformed).
int netlink_take(NetLink *l, const void *data, size_t n, uint32_t nowMs);
// Next finished message, oldest first. 1 = got one (valid until the next netlink call), 0 = none.
int netlink_next(NetLink *l, uint8_t *type, const uint8_t **data, size_t *n);
int netlink_dead(const NetLink *l, uint32_t nowMs);   // silent for NET_TIMEOUT_MS
// The silence so far was the caller's own (it was stopped): netlink_dead counts from nowMs again.
void netlink_touch(NetLink *l, uint32_t nowMs);
uint32_t netlink_rtt(const NetLink *l);               // smoothed round trip, ms (0 = unknown)
int netlink_pending(const NetLink *l);                // reliable messages not acked yet
// Resend every unacked fragment on the next flush (a repeated HELLO means the WELCOME was lost).
void netlink_kick(NetLink *l, uint32_t nowMs);
// Peek the token of a datagram without a link. 0 ok, -1 not ours.
int netlink_peek(const void *data, size_t n, uint32_t *token);
// Type of the first message in a datagram, 0 = none.
int netlink_peek_type(const void *data, size_t n);

#endif
