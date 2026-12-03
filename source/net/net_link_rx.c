// net_link_rx.c - NetLink receive side: validation, datagram window, acks, reliable reassembly.
// A datagram is checked completely before anything changes; anything malformed is dropped whole.
#include <string.h>
#include "net/net_buf.h"
#include "net/net_link_int.h"

#define INBOX_URES (NET_MSG_MAX + 3)     // inbox space kept free for one biggest reliable message

static void inbox_room(NetLink *l, size_t need) {
    if (l->itail + need > NL_INBOX && l->ihead > 0) {
        memmove(l->inbox, l->inbox + l->ihead, l->itail - l->ihead);
        l->itail -= l->ihead;
        l->ihead = 0;
    }
}

// Unreliable messages only: they may use the inbox up to NL_INBOX - INBOX_URES bytes.
static int inbox_push(NetLink *l, uint8_t type, const void *a, size_t na) {
    size_t need = 3 + na;
    if (l->ihead == l->itail) l->ihead = l->itail = 0;
    inbox_room(l, need);
    if (l->itail - l->ihead + need > NL_INBOX - INBOX_URES || l->itail + need > NL_INBOX) return -1;
    l->inbox[l->itail] = type;
    l->inbox[l->itail + 1] = (uint8_t)na;
    l->inbox[l->itail + 2] = (uint8_t)(na >> 8);
    if (na) memcpy(l->inbox + l->itail + 3, a, na);
    l->itail += need;
    return 0;
}

// Put the finished message in the assembly buffer into the inbox. 0 = done, -1 = no room yet.
static int asm_flush(NetLink *l) {
    size_t need = 3 + l->asmLen;
    if (l->ihead == l->itail) l->ihead = l->itail = 0;
    inbox_room(l, need);
    if (l->itail + need > NL_INBOX) return -1;
    l->inbox[l->itail] = l->asmType;
    l->inbox[l->itail + 1] = (uint8_t)l->asmLen;
    l->inbox[l->itail + 2] = (uint8_t)(l->asmLen >> 8);
    memcpy(l->inbox + l->itail + 3, l->asmBuf, l->asmLen);
    l->itail += need;
    l->asmDone = 0;
    l->asmNext = 0;
    return 0;
}

// In-order fragments from the receive window into messages, finished ones into the inbox.
// Fragments are consumed as they arrive in order (so rnext keeps up with the sender's window);
// only a finished message that does not fit the inbox is held, and then the sender just waits.
void nl_deliver(NetLink *l) {
    if (l->asmDone && asm_flush(l)) return;
    for (;;) {
        NlIn *s = &l->rs[l->rhead];
        int ok = 1;
        if (!s->used) return;
        if (s->frag == 0) {                              // a new message starts (drops any partial)
            l->asmType = s->type;
            l->asmN = s->nfrag;
            l->asmNext = 0;
            l->asmLen = 0;
        } else if (l->asmNext == 0 || s->frag != l->asmNext || s->type != l->asmType || s->nfrag != l->asmN) {
            ok = 0;                                      // stray / inconsistent fragment: skip it
            l->asmNext = 0;
        }
        if (ok && l->asmLen + s->len > NET_MSG_MAX) { ok = 0; l->asmNext = 0; }
        if (ok) {
            memcpy(l->asmBuf + l->asmLen, s->data, s->len);
            l->asmLen += s->len;
            l->asmNext++;
        }
        s->used = 0;
        l->rhead = (l->rhead + 1) % NL_WIN;
        l->rnext++;
        if (ok && l->asmNext == l->asmN) {
            l->asmDone = 1;
            if (asm_flush(l)) return;
        }
    }
}

static void ack_one(NetLink *l, uint16_t seq, uint32_t now) {
    NlLog *lg = &l->log[seq & (NL_LOG - 1)];
    int i;
    if (!lg->valid || lg->seq != seq || lg->acked) return;
    lg->acked = 1;
    for (i = 0; i < lg->nrs; i++) {
        uint16_t off = (uint16_t)(lg->rs[i] - l->sbase);
        NlOut *e;
        if (off >= l->scount) continue;
        e = &l->q[(l->shead + off) % NL_SQ];
        e->acked = 1;
    }
    if (lg->rel) {
        uint32_t s = now - lg->t;
        if (s == 0) s = 1;
        if (!l->srtt) { l->srtt = s; l->rttvar = s / 2; }
        else {
            uint32_t d = s > l->srtt ? s - l->srtt : l->srtt - s;
            l->rttvar = (3 * l->rttvar + d) / 4;
            l->srtt = (7 * l->srtt + s) / 8;
        }
    }
}

static void do_acks(NetLink *l, uint16_t ack, uint32_t bits, uint32_t now) {
    int i;
    if (ack == 0) return;                               // peer has received nothing yet
    ack_one(l, ack, now);
    for (i = 0; i < 32; i++)
        if (bits & (1u << i)) ack_one(l, (uint16_t)(ack - 1 - i), now);
    while (l->scount && l->q[l->shead].acked) {
        l->shead = (l->shead + 1) % NL_SQ;
        l->scount--;
        l->sbase++;
    }
}

typedef struct { uint8_t type, rel, frag, nfrag; uint16_t rseq, len; const uint8_t *p; } Msg;

// Next message of a datagram body. 1 = got one, 0 = end, -1 = malformed.
static int next_msg(NetR *r, Msg *m) {
    uint8_t t;
    uint16_t len;
    if (nr_left(r) == 0) return 0;
    t = nr_u8(r);
    len = nr_u16(r);
    if (r->err || len > nr_left(r)) return -1;
    m->type = t & 0x7f;
    m->rel = (t & 0x80) != 0;
    if (m->type == 0 || m->type >= NM_COUNT) return -1;
    if (m->rel) {
        if (len < 4) return -1;
        m->rseq = nr_u16(r);
        m->frag = nr_u8(r);
        m->nfrag = nr_u8(r);
        len = (uint16_t)(len - 4);
        if (m->nfrag < 1 || m->nfrag > NL_MAXFRAG || m->frag >= m->nfrag || len > NL_FRAG) return -1;
    }
    m->len = len;
    m->p = r->p + r->n;
    r->n += len;
    return 1;
}

int netlink_take(NetLink *l, const void *data, size_t n, uint32_t nowMs) {
    NetR r;
    Msg m;
    uint32_t token, bits;
    uint16_t seq, ack;
    int rc, diff, rel = 0;
    if (n < NL_HDR || n > NET_MTU) return -1;
    nr_init(&r, data, n);
    if (nr_u16(&r) != NET_MAGIC || nr_u8(&r) != NET_PROTO_VER || nr_u8(&r) != 0) return -1;
    token = nr_u32(&r);
    if (l->token && token != l->token) return -1;
    seq = nr_u16(&r);
    ack = nr_u16(&r);
    bits = nr_u32(&r);
    if (seq == 0) return -1;
    // pass 1: structure and window, no state change
    while ((rc = next_msg(&r, &m)) > 0) {
        if (m.rel) {
            uint16_t d = (uint16_t)(m.rseq - l->rnext);
            if (d < 0x8000 && d >= NL_WIN) return -1;   // too far ahead: unacked, so it is resent
            rel = 1;
        }
    }
    if (rc < 0) return -1;
    l->lastRecv = nowMs;
    if (l->haveRecv) {
        diff = (int16_t)(uint16_t)(seq - l->recvHi);
        if (diff > NL_FWD_MAX) return -1;
        if (diff <= 0) {
            int age = -diff;
            if (age == 0 || age > 32 || (l->recvBits & (1u << (age - 1)))) return -1;   // dup / old
            l->recvBits |= 1u << (age - 1);
        } else {
            if (diff > 32) l->recvBits = 0;
            else if (diff == 32) l->recvBits = 1u << 31;
            else l->recvBits = (l->recvBits << diff) | (1u << (diff - 1));
            l->recvHi = seq;
        }
    } else {
        l->haveRecv = 1;
        l->recvHi = seq;
        l->recvBits = 0;
    }
    if (rel) l->needAck = 1;
    do_acks(l, ack, bits, nowMs);
    // pass 2: apply
    nr_init(&r, data, n);
    r.n = NL_HDR;
    while (next_msg(&r, &m) > 0) {
        if (!m.rel) {
            inbox_push(l, m.type, m.p, m.len);
        } else {
            uint16_t d = (uint16_t)(m.rseq - l->rnext);
            if (d < NL_WIN) {
                NlIn *s = &l->rs[(l->rhead + d) % NL_WIN];
                if (!s->used) {
                    s->used = 1;
                    s->type = m.type;
                    s->frag = m.frag;
                    s->nfrag = m.nfrag;
                    s->len = m.len;
                    if (m.len) memcpy(s->data, m.p, m.len);
                }
            }
        }
    }
    nl_deliver(l);
    return 0;
}
