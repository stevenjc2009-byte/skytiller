// test_net_craft_util.h - helpers shared by test_net_craft.c and test_net_craft_bad.c
#ifndef SKY_TEST_NET_CRAFT_UTIL_H
#define SKY_TEST_NET_CRAFT_UTIL_H
#include <string.h>
#include "t.h"
#include "net/net_craft.h"
#include "net/net_proto.h"
#include "../source/game/demo.h"
#include "sim/blueprint.h"

#define MSG_CAP NET_MSG_MAX
enum { OFF_NP = 17, OFF_SOI = 18, OFF_FLAGS = 19 };   // with the 2-letter name "AB"

static inline int bytes_of(const Craft *c, double t, uint8_t *buf, size_t *n) {
    NetW w;
    nw_init(&w, buf, MSG_CAP);
    if (net_craft_write(&w, c, t) != 0) return -1;
    *n = w.n;
    return 0;
}

static inline int read_back(const uint8_t *buf, size_t n, Craft *out, double *t) {
    NetR r;
    nr_init(&r, buf, n);
    return net_craft_read(&r, out, t);
}

static inline int same_rec(const FlightRec *a, const FlightRec *b) {
    return a->flown == b->flown && a->flying == b->flying && a->body == b->body && a->ang == b->ang && a->t0 == b->t0 &&
           a->topAlt == b->topAlt && a->topSpeed == b->topSpeed && a->longest == b->longest && a->farLand == b->farLand && a->by == b->by;
}

static inline FlightRec rec_like(int by, int body) {
    FlightRec r = { 1, 0, body, 1.25 + by, 12.5 + by, 3000.0 + by, 450.0 + by, 99.0 + by, 1234.0 + by, by };
    return r;
}

static inline void big(Craft *bp, int n) {
    CHECK(demo_big_rocket(bp, n) == n);
    blueprint_autostage(bp);
}

#endif
