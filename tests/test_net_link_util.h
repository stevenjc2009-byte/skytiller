// test_net_link_util.h - message and datagram builders shared by the NetLink tests.
#ifndef SKY_TEST_NET_LINK_UTIL_H
#define SKY_TEST_NET_LINK_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_buf.h"
#include "net/net_link_int.h"

// message i: size mix up to 12288, content from the index
size_t nlt_msg_size(uint32_t i, int salt);
uint8_t nlt_msg_type(uint32_t i);
void nlt_msg_fill(uint8_t *b, uint32_t i, size_t n);
int nlt_msg_ok(const uint8_t *b, size_t n, uint32_t i, int salt, uint8_t type);
// hand-made datagrams
size_t nlt_mk(uint8_t *b, uint32_t token, uint16_t seq, uint16_t ack, uint32_t bits);
size_t nlt_add_u(uint8_t *b, size_t n, uint8_t type, const char *s);
size_t nlt_add_r(uint8_t *b, size_t n, uint8_t type, uint16_t rseq, uint8_t frag, uint8_t nfrag, const char *s);

#endif
