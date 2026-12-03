// test_net_relay_util.h - fake-client helpers shared by the relay tests.
#ifndef SKY_TEST_NET_RELAY_UTIL_H
#define SKY_TEST_NET_RELAY_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_relay_int.h"
#include "../server/net_kit.h"

uint32_t rt_rnd(void);                    // one shared random stream: flood test, then load fuzz
extern uint8_t rt_dg[1400];               // last datagram built by rt_mk_hello
extern size_t rt_dn;
// One datagram carrying a HELLO from a link with token 0 (left in rt_dg).
size_t rt_mk_hello(uint16_t ver, const char *name, const char *code, uint32_t cid);
KitClient *rt_join(Kit *k, uint64_t addr, const char *name, uint32_t cid);
void rt_send_craft(KitClient *c, uint32_t uid, uint32_t ver, size_t total);
void rt_send_u32_u8(KitClient *c, uint8_t type, uint32_t uid, uint8_t v);
void rt_leave(Kit *k, KitClient *c);

#endif
