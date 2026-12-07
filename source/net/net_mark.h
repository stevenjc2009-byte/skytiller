// net_mark.h - "look here": one spot on the map a player points at, shown to the others for a few
// seconds (NM_MARK). The spot is given from a body, so every console draws it in the same place;
// on a craft it rides along with that craft. Host-compilable: the server reads it too.
#ifndef SKY_NET_MARK_H
#define SKY_NET_MARK_H

#include <math.h>
#include "net/net_buf.h"

#define NET_MARK_BYTES 21        // u8 body, u32 uid, f64 x, f64 y; from the relay a u8 player comes first
#define NET_MARK_MS 6000         // how long a new mark flashes (real time); since 4 it stays until cleared
#define NET_MARK_REST_MS 1000    // between two marks of one player
#define NET_MARK_FAR 1e13        // m: nothing in the system is further out
#define NET_MARK_BODIES 18       // BODY_COUNT (sim/bodies.h, not in the server); a test compares them

typedef struct {
    uint8_t body;       // x, y are measured from this body's centre
    uint32_t uid;       // the craft pointed at, 0 = a fixed spot
    double x, y;        // m
} NetMark;

static inline void net_mark_write(NetW *w, const NetMark *m) {
    nw_u8(w, m->body);
    nw_u32(w, m->uid);
    nw_f64(w, m->x);
    nw_f64(w, m->y);
}

// 1 = a mark that makes sense.
static inline int net_mark_read(NetR *r, NetMark *m) {
    m->body = nr_u8(r);
    m->uid = nr_u32(r);
    m->x = nr_f64(r);
    m->y = nr_f64(r);
    return !r->err && m->body < NET_MARK_BODIES && fabs(m->x) <= NET_MARK_FAR && fabs(m->y) <= NET_MARK_FAR;
}

#endif
