// net_local.h - a pair of bounded in-memory datagram queues, one each way. In local play the host
// 3DS runs the relay and its own game client in the same program; they talk through this instead of
// the radio. Plain C99, no 3DS headers, host-compilable. One thread only.
#ifndef SKY_NET_LOCAL_H
#define SKY_NET_LOCAL_H

#include <stddef.h>
#include <stdint.h>

#define NETLOCAL_SLOTS 24       // datagrams per direction (24 * NET_MTU = about 29 KB each way)

enum { NETLOCAL_RELAY = 0, NETLOCAL_CLIENT = 1 };    // the two ends

typedef struct NetLocal NetLocal;

NetLocal *netlocal_new(void);                         // NULL = out of memory; heap, about 58 KB
void netlocal_free(NetLocal *q);
// Send from `side` to the other end. 0 ok, -1 queue full (datagram dropped, like a lost packet)
// or n == 0 or n > NET_MTU.
int netlocal_send(NetLocal *q, int side, const void *data, size_t n);
// Take the oldest datagram waiting for `side`. Bytes copied (cut to cap), 0 = none waiting.
int netlocal_recv(NetLocal *q, int side, void *buf, size_t cap);
int netlocal_waiting(const NetLocal *q, int side);    // datagrams waiting for `side`
uint32_t netlocal_dropped(const NetLocal *q);         // total dropped because a queue was full
void netlocal_clear(NetLocal *q);                     // drop everything waiting both ways

#endif
