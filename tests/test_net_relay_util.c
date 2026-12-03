// test_net_relay_util.c - fake-client helpers shared by the relay tests (server/net_kit.h).
#include <string.h>
#include "test_net_relay_util.h"

static uint32_t rt_rng = 12345;
uint32_t rt_rnd(void) { rt_rng ^= rt_rng << 13; rt_rng ^= rt_rng >> 17; rt_rng ^= rt_rng << 5; return rt_rng; }

uint8_t rt_dg[1400];
size_t rt_dn;
static void grab(void *u, const void *d, size_t n) { (void)u; memcpy(rt_dg, d, n); rt_dn = n; }

// One datagram carrying a HELLO from a link with token 0.
size_t rt_mk_hello(uint16_t ver, const char *name, const char *code, uint32_t cid) {
    static NetLink *l;
    uint8_t b[64];
    NetW w;
    if (!l) l = netlink_new();
    netlink_reset(l, 0, 1);
    nw_init(&w, b, sizeof b);
    nw_u16(&w, ver); nw_str(&w, name, NET_NAME_LEN - 1); nw_str(&w, code, NET_CODE_LEN - 1);
    nw_u32(&w, cid); nw_u8(&w, 0);
    netlink_put(l, NM_HELLO, b, w.n, 1);
    rt_dn = 0;
    netlink_flush(l, 2, 1, grab, NULL);
    return rt_dn;
}

KitClient *rt_join(Kit *k, uint64_t addr, const char *name, uint32_t cid) {
    KitClient *c = kit_client(k, addr, name, cid);
    kc_hello(c, "");
    kit_run(k, 400);
    return c;
}

void rt_send_craft(KitClient *c, uint32_t uid, uint32_t ver, size_t total) {
    static uint8_t b[NET_MSG_MAX];
    kit_craft(b, uid, ver, total);
    kc_send(c, NM_CRAFT, b, total, 1);
}

void rt_send_u32_u8(KitClient *c, uint8_t type, uint32_t uid, uint8_t v) {
    uint8_t b[5];
    b[0] = (uint8_t)uid; b[1] = (uint8_t)(uid >> 8); b[2] = (uint8_t)(uid >> 16); b[3] = (uint8_t)(uid >> 24); b[4] = v;
    kc_send(c, type, b, 5, 1);
}

void rt_leave(Kit *k, KitClient *c) {
    kc_send(c, NM_BYE, NULL, 0, 0);
    kit_run(k, 100);
    c->active = 0;
}
