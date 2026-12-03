// test_net_link_util.c - message and datagram builders shared by the NetLink tests.
#include <string.h>
#include "test_net_link_util.h"

// message i: size mix up to 12288, content from the index
size_t nlt_msg_size(uint32_t i, int salt) {
    uint32_t h = i * 2654435761u + (uint32_t)salt * 97u;
    h ^= h >> 15;
    if (i % 10 == 3) return 1200 + h % (NET_MSG_MAX - 1200 + 1);
    if (i % 4 == 1) return 300 + h % 900;
    return 4 + h % 300;
}
uint8_t nlt_msg_type(uint32_t i) { return (uint8_t)(1 + i % (NM_BYE - 1)); }   // never NM_BYE: that is the unreliable stream
void nlt_msg_fill(uint8_t *b, uint32_t i, size_t n) {
    size_t j;
    for (j = 0; j < n; j++) b[j] = (uint8_t)(i * 131 + j * 7);
    memcpy(b, &i, 4);
}
int nlt_msg_ok(const uint8_t *b, size_t n, uint32_t i, int salt, uint8_t type) {
    size_t j;
    if (n != nlt_msg_size(i, salt) || type != nlt_msg_type(i) || memcmp(b, &i, 4)) return 0;
    for (j = 4; j < n; j++) if (b[j] != (uint8_t)(i * 131 + j * 7)) return 0;
    return 1;
}

// ---- hand-made datagrams ----
size_t nlt_mk(uint8_t *b, uint32_t token, uint16_t seq, uint16_t ack, uint32_t bits) {
    NetW w;
    nw_init(&w, b, NET_MTU);
    nw_u16(&w, NET_MAGIC); nw_u8(&w, NET_PROTO_VER); nw_u8(&w, 0);
    nw_u32(&w, token); nw_u16(&w, seq); nw_u16(&w, ack); nw_u32(&w, bits);
    return w.n;
}
size_t nlt_add_u(uint8_t *b, size_t n, uint8_t type, const char *s) {
    size_t len = strlen(s);
    b[n++] = type; b[n++] = (uint8_t)len; b[n++] = (uint8_t)(len >> 8);
    memcpy(b + n, s, len);
    return n + len;
}
size_t nlt_add_r(uint8_t *b, size_t n, uint8_t type, uint16_t rseq, uint8_t frag, uint8_t nfrag, const char *s) {
    size_t len = strlen(s);
    b[n++] = (uint8_t)(type | 0x80); b[n++] = (uint8_t)(len + 4); b[n++] = (uint8_t)((len + 4) >> 8);
    b[n++] = (uint8_t)rseq; b[n++] = (uint8_t)(rseq >> 8); b[n++] = frag; b[n++] = nfrag;
    memcpy(b + n, s, len);
    return n + len;
}
