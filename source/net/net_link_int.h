// net_link_int.h - NetLink internals shared by net_link.c (send side) and net_link_rx.c (receive).
//
// Wire format (see net_link.h): header 16 bytes, then messages `u8 type, u16 len, bytes[len]`.
// For a reliable message (type | 0x80) the len counts everything after the len field, which is
// `u16 rseq, u8 frag, u8 nfrag` followed by the fragment bytes.
//
// MEMORY (all inside the one NetLink object, no other allocation; sizeof is below 100 KB):
//   send queue     NL_SQ  fragments x NL_FRAG bytes  (40 KB)  reliable messages waiting / in flight
//   receive window NL_WIN fragments x NL_FRAG bytes  (18 KB)  out-of-order reliable fragments
//   assembly       NET_MSG_MAX bytes                 (12 KB)  the message being put together
//   inbox          NL_INBOX bytes                    (14 KB)  finished messages not yet taken
//   unreliable queue NL_UQ x NL_UMAX bytes           (5 KB)   oldest dropped when full
//   sent-datagram log NL_LOG entries                 (3 KB)   which reliable fragments rode where
// A message larger than NET_MSG_MAX, or a reliable put that does not fit the queue, is refused.
#ifndef SKY_NET_LINK_INT_H
#define SKY_NET_LINK_INT_H

#include "net/net_link.h"

#define NL_HDR 16
#define NL_FRAG 1100            // reliable bytes per fragment: header + 3 + 4 + 1100 < NET_MTU
#define NL_MAXFRAG 12           // ceil(NET_MSG_MAX / NL_FRAG)
#define NL_SQ 36
#define NL_WIN 16               // fragments in flight, and the receive window (same number)
#define NL_INBOX 14336
#define NL_UQ 12
#define NL_UMAX 400
#define NL_LOG 64               // power of two: seq & (NL_LOG - 1) indexes it, 65536 divides evenly
#define NL_LOGRS 16             // reliable fragments per datagram
#define NL_FWD_MAX 2048         // a datagram this far ahead of the newest seen is refused

typedef struct {
    uint8_t type, frag, nfrag, acked, tries;
    uint16_t len;
    uint32_t nextAt;
    uint8_t data[NL_FRAG];
} NlOut;

typedef struct {
    uint8_t used, type, frag, nfrag;
    uint16_t len;
    uint8_t data[NL_FRAG];
} NlIn;

typedef struct { uint8_t type; uint16_t len; uint8_t data[NL_UMAX]; } NlUnrel;

typedef struct {
    uint16_t seq;
    uint8_t valid, acked, nrs, rel;
    uint32_t t;
    uint16_t rs[NL_LOGRS];
} NlLog;

struct NetLink {
    uint32_t token;
    // send side
    uint16_t seq;                  // next datagram number
    uint16_t sbase, snext;         // oldest unacked rseq / next rseq to assign
    int shead, scount;
    int uhead, ucount;
    int needAck;
    uint32_t lastSend, lastRecv;
    uint32_t srtt, rttvar;         // ms, 0 = no sample yet
    NlOut q[NL_SQ];
    NlUnrel uq[NL_UQ];
    NlLog log[NL_LOG];
    // receive side
    int haveRecv;
    uint16_t recvHi;               // newest datagram seq seen
    uint32_t recvBits;             // bit i set: recvHi - 1 - i seen
    uint16_t rnext;                // next reliable fragment to deliver
    int rhead;
    NlIn rs[NL_WIN];
    uint8_t asmType, asmN, asmNext, asmDone;   // message being assembled from in-order fragments
    size_t asmLen;
    uint8_t asmBuf[NET_MSG_MAX];
    size_t ihead, itail;
    uint8_t inbox[NL_INBOX];
};

// net_link_rx.c
void nl_deliver(NetLink *l);       // move complete in-order reliable messages into the inbox

#endif
