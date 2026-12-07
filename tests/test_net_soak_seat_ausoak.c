// test_net_soak_seat_ausoak.c - regression for soak seed 55: a stranger who takes the seat a player just left must not inherit the
// ships that were handed over while that player was away. They come back to the one who left (by name), not to the seat number.
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_buf.h"
#include "net/net_proto.h"

static void nop_send(void *u, uint64_t addr, const void *d, size_t n) { (void)u; (void)addr; (void)d; (void)n; }

static void hello(NetRelay *r, uint64_t addr, const char *name, uint32_t cid, uint32_t now) {
    uint8_t b[64];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u16(&w, NET_PROTO_VER);
    nw_str(&w, name, NET_NAME_LEN - 1);
    nw_str(&w, "", NET_CODE_LEN - 1);
    nw_u32(&w, cid);
    nw_u8(&w, 0);
    rl_hello(r, addr, b, w.n, now);
}

TEST(ausoak_stranger_does_not_inherit_ships) {
    NetRelay *r = relay_new("", 5u, nop_send, NULL, NULL);
    RlCraft *c;
    uint32_t now = 1000;
    hello(r, 1, "ANN", 11, now);
    hello(r, 2, "BOB", 12, now);
    hello(r, 3, "CY", 13, now);
    hello(r, 4, "DEE", 14, now);
    CHECK(relay_players(r) == 4);
    c = &r->craft[0];                                   // a ship of BOB's (seat 2)
    c->uid = 2000001u;
    c->owner = 2;
    c->first = 0;
    c->len = 4;
    c->data = (uint8_t *)calloc(1, 8);
    memcpy(c->data, &c->uid, 4);
    rl_disconnect(r, 2, "timeout", now + 100);           // BOB drops: his ship goes to the one with most room
    CHECK(c->owner != 2 && c->first == 2);
    hello(r, 9, "EVE", 99, now + 200);                   // a stranger: the only free seat is BOB's
    CHECK_MSG(r->slot[2].connected && strcmp(r->slot[2].name, "EVE") == 0, "the stranger sits in seat %d", r->slot[2].connected ? 2 : 0);
    CHECK_MSG(c->owner != 2, "the stranger in BOB's seat owns BOB's ship (owner %d)", c->owner);
    relay_free(r);
}
